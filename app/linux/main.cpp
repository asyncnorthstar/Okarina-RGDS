// okarina-linux (D63): the app's portable core (app/jni/app.cpp, app_core.h) on
// Linux - the RG DS under BananaOS. The two 3DS screens go to two DRM connectors by KMS,
// using direct Vulkan scan-out. Page flips are paced and
// measured on their events (kms.h, platform_linux.cpp); the log goes to stderr by a thread of its
// own (log_ring.h); the run is the core's, started from the command line (cli.h) and ended by its
// own end, SIGINT, SIGTERM or the home key. The sound goes to an ALSA PCM (audio_alsa.cpp); the
// input comes from evdev (evdev.h; its reader thread is the input thread of app/jni/input.h); the
// gyro and accelerometer come from IIO (motion_iio.cpp).
//
// This loop is okarina-linux's UI thread (app_core.h: the core's entry points): it ends the run on
// the home key held for 1.5 s and pauses it while the lid is closed.
//   Lid: a design decision as Android's lifecycle does it - the shell closed turns the RG DS's
//   screen off, Main.java's onPause tells the game SLEEP and pauses the run (core::pause: the
//   surfaces released, the guest waits on its full frame queue), onResume resumes it. Here the
//   reader tells the game SLEEP and releases the buttons as the lid closes (evdev.cpp), and this
//   loop pauses the run then and resumes it (core::resume, linux_platform::attach) when the lid
//   opens. A run started with the lid closed is paused at once.
//   Home: a design decision - Android's HOME and BACK move the task to the back with the run
//   paused (Main.java), and the launcher shows; okarina-linux has no task to keep in the
//   background, so the home key, held, ends the run as SIGTERM does and the program exits, back to
//   whatever started it (BananaOS's menu, slice 6). What the game has not saved is lost, as when
//   Android ends a task left in the background.
//   Volume: not read - bananad holds gpio-keys-volume (BananaOS 0.5.0, /proc/<pid>/fd on the
//   RG DS Plus, 2026-12-11) and sets the volume itself; okarina-linux does not fight it.
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <mutex>

#include "app_core.h"
#include "resume.h"
#include "progress_menu.h"
#include "app_log.h"
#include "audio_linux.h"
#include "cli.h"
#include "drm_ops.h"
#include "evdev.h"
#include "input.h"
#include "kms.h"
#include "log_ring.h"
#include "menu.h"
#include "message.h"
#include "pcm.h"
#include "platform_linux.h"

namespace {
kms::Device* g_device = nullptr;
kms::Panel panels[2];

// Only the render thread uses this board, between the old and new Vulkan
// scan-out rings. The regular reader still handles Anbernic and held Home.
bool quick_prompt(const char* reason) {
  static message::Board prompt;
  if (!reason) {
    message::board_close(g_device, &prompt);
    return true;
  }
  char error[256];
  if (!message::board_open(g_device, panels, &prompt, error, sizeof error)) {
    LOG("FAIL showing Quick recovery: %s", error);
    return false;
  }
  message::board_draw(&prompt, panels, reason,
                      "Press Anbernic to load Quick.\nHold Home for 1.5 seconds to exit.");
  return true;
}

std::atomic<int> g_signal{0};
void on_signal(int s) { g_signal.store(s); }
}  // namespace

#ifdef PLAY_PREPARE
// The UI tick animates both panels even while the render thread is
// reading materials. Serialize it with progress updates and buffer release.
static std::mutex boot_mutex;
static message::Board board;
static kms::Panel boot_panels[2];
extern "C" void play_progress(unsigned done, unsigned total, int stages) {
  std::lock_guard lock(boot_mutex);
  const auto stage = !total ? text::Stage::Materials :
                     stages ? text::Stage::Shaders : text::Stage::Pipelines;
  const text::Progress progress{stage, done, total};
  if (!board.open) {
    char error[256];
    if (!done && !message::board_open_graphics(g_device, boot_panels, &board, progress, error, sizeof error))
      LOG("Vulkan: cannot display pipeline progress: %s", error);
    return;
  }
  board.progress = progress;
  if (!stages && total && done == total) {
    message::board_finish(&board, boot_panels);
    message::board_close(g_device, &board);
  }
}
#endif


int main(int argc, char** argv) {
  if (!log_ring::start(2)) LOG("log: no thread for it: each line is written by its caller");
  cli::Options o;
  char err[512];
  const int p = cli::parse(argc, argv, &o, err, sizeof err);
  if (p == 1) {
    fputs(cli::usage(), stdout);
    return 0;
  }
  if (p != 0) {
    LOG("%s", err);
    log_ring::flush();  // the line before the usage
    fputs(cli::usage(), stderr);
    return 2;
  }
  // The confirmation needs only a stable pair of files. Leave the ROM,
  // the guest and the display devices alone until the player accepts.
  if (o.files && o.check_state && !strcmp(o.check_state, "preview")) {
    const auto root = std::string(o.files) + "/states";
    const auto token = resume_state::latest(root.c_str(), "", [](const auto&) { return true; });
    if (token.empty()) return 1;
    puts(token.c_str());
    return 0;
  }
  // Before the first Vulkan call: Mesa reads PAN_MESA_DEBUG and MESA_SHADER_CACHE_DIR when the
  // driver loads.
  if (strcmp(o.pan_debug, "-") != 0) {
    setenv("PAN_MESA_DEBUG", o.pan_debug, 1);
    LOG("okarina-linux: PAN_MESA_DEBUG=%s (--pan-debug)", o.pan_debug);
  }
  if (o.files != nullptr && !o.check_state && !o.progress) {
    char cache[1100], note[1300];
    const int m = cli::mesa_cache(o.files, getenv("MESA_SHADER_CACHE_DIR"), cache, sizeof cache,
                                  note, sizeof note);
    if (m == 1) setenv("MESA_SHADER_CACHE_DIR", cache, 1);
    if (m == 2) LOG("%s", note);
  }
  g_device = kms::device_open(o.card, err, sizeof err);
  if (g_device == nullptr) {
    LOG("FAIL %s", err);
    return 1;
  }
  int nconn = 0, ncrtc = 0;
  const kms::Connector* conn = kms::connectors(g_device, &nconn);
  const uint32_t* crtc = kms::crtcs(g_device, &ncrtc);
  const char* const names[2] = {o.top, o.bottom};
  if (!kms::choose(conn, nconn, crtc, ncrtc, names, panels, err, sizeof err)) {
    LOG("FAIL %s", err);
    kms::device_close(g_device);
    return 1;
  }
  if (o.message != nullptr) {
    // No game (message.h): the text, the answer on stdout, the panels left off for the menu.
    uint32_t mask = 0, key = 0;
    message::parse_keys(o.message_keys, &mask);  // checked by cli::parse
    char keys[160];
    message::keys_text(mask, keys, sizeof keys);
    const int r = message::show(g_device, panels, o.message,
                                o.message_bottom != nullptr ? o.message_bottom : keys, mask,
                                o.message_timeout, "/dev/input", &key, err, sizeof err);
    kms::device_close(g_device);
    if (r < 0) {
      LOG("FAIL %s", err);
      return 1;
    }
    printf("key=%s\n", message::key_name(key));
    return r == 1 ? 0 : 3;
  }
  char source[1024];
  // The in-game menu's settings (menu.h, <files>/settings.txt): the top screen's size unless the
  // command line gives one (--native or --render), and the counter when the file has it on. The core reads the rest (the stick's dead zone) itself.
  menu::Settings chosen;
  char settings[1200];
  snprintf(settings, sizeof settings, "%s/settings.txt", o.files);
  const bool have_settings = menu::load(settings, &chosen);
  if (have_settings) {
    if (o.native < 0 && o.render[0] == 0) {
      const menu::Render& r = menu::kRenderList[chosen.render];
      o.native = r.native;
      for (int i = 0; i < 4; ++i) o.render[i] = r.render[i];
    }
    LOG("okarina-linux: %s: top screen %s, counter %d, dead zone %d %%, language %s", settings,
        menu::kRenderList[chosen.render].name, chosen.counter,
        chosen.dead_zone, menu::language_name(chosen.language));
  }
  core::Start a = cli::start(o, source, sizeof source);
  a.vulkan = 1;
  if (a.native_res < 0) a.native_res = 2;
  if (have_settings && chosen.counter != 0) a.counter_on = 1;
  const uint32_t panel_w[2] = {panels[0].width, panels[1].width},
                 panel_h[2] = {panels[0].height, panels[1].height};
  cli::screens(&a, o, panel_w, panel_h);
  if (o.progress || o.check_state) {
    kms::device_close(g_device);
    // Let the shelf take DRM master only after this process releases it.
    // A transfer confirmation has two colons. Menu previews need no spinner.
    if (o.check_state || std::count(o.progress, o.progress + strlen(o.progress), ':') == 2)
      fputs("launcher: panels released\n", stderr);
  }
  if (o.progress) {
    const char* region = getenv("OKARINA_REGION");
    if (!region || (strcmp(region, "USA") && strcmp(region, "EUR") && strcmp(region, "JPN"))) return 2;
    const std::string files(o.files);
    auto compatible = [&](const std::string& slot) {
#ifdef PLUS_VULKAN
      char guest[1200];
      guest_pick::pick(o.libs, guest, sizeof guest);
      return o.romfs[0] && resume_state::compatible(guest, (files + "/" + o.image).c_str(),
          o.romfs, (files + "/save").c_str(), slot, a.native_res, a.screen_w, a.screen_h);
#else
      (void)slot;
      return false;
#endif
    };
    progress::Transfer job{{files, "save"}, {}, !strcmp(region, "USA") ? "USA Rev 1" : region,
                           compatible, [&] { return progress::directory(files); }};
    const progress::Menu menu{job, a.menu_language, false, true, ""};
    puts(menu.page(o.progress).c_str());
    return 0;
  }
  if (o.check_state) {
#ifdef PLUS_VULKAN
    const std::string files(o.files);
    const auto token = resume_state::select(files + "/states", o.libs, files + "/" + o.image,
        o.romfs[0] == '/' ? o.romfs : files + "/" + o.romfs, files + "/" + o.save,
        a.native_res, a.screen_w, a.screen_h, strcmp(o.check_state, "latest") ? o.check_state : "");
    if (token.empty()) return 1;
    puts(token.c_str());
    return 0;
#else
    LOG("FAIL --check-state requires the Vulkan player");
    return 1;
#endif
  }
  struct sigaction sa = {};
  sa.sa_handler = on_signal;
  sigaction(SIGINT, &sa, nullptr);
  sigaction(SIGTERM, &sa, nullptr);
  // The input, on the bottom panel's mode (the touch's surface).
  evdev::Reader reader;
  reader.open_all("/dev/input", o.touch, int(panels[1].width), int(panels[1].height));
  reader.set_verbose(o.input_log != 0 || o.input_check > 0);
  if (o.input_check > 0) {
    // The self-check: no game. The bottom screen counts as drawn over the whole panel, so a touch
    // logs the 3DS pixel it would give at 1:1 (the ship layout scales it to the same place).
    kms::device_close(g_device);
    input_place(0, 0, int(panels[1].width), int(panels[1].height), int(boundary::kTouchWidth));
    LOG("okarina-linux: input check for %d s: %d devices; press, touch, close the lid", o.input_check,
        reader.count());
    reader.start();
    const struct timespec t = {0, 50000000};
    bool home = false;
    int lid = reader.lid();
    for (int i = 0; i < o.input_check * 20 && g_signal.load() == 0; ++i) {
      nanosleep(&t, nullptr);
      const bool held = reader.home_held(evdev::Reader::monotonic_ns());
      if (held && !home) LOG("okarina-linux: home key held: would end the run");
      home = held;
      if (reader.lid() != lid) {
        lid = reader.lid();
        LOG("okarina-linux: lid %s: would %s the run", lid == 1 ? "closed" : "open",
            lid == 1 ? "pause" : "resume");
      }
    }
    reader.stop();
    LOG("okarina-linux: input check ended");
    return 0;
  }
  if (g_signal.load() != 0) {
    LOG("okarina-linux: signal %d before the run: nothing started", g_signal.load());
    kms::device_close(g_device);
    return 0;
  }
#ifdef PLAY_PREPARE
#ifdef LIVE_CATALOG
  setenv("OKARINA_ROMFS", o.romfs, 1);
#endif
  boot_panels[0] = panels[0];
  boot_panels[1] = panels[1];
#endif
  linux_platform::open(kms::ops(g_device), panels, o.flip);
  audio::configure(pcm::alsa(), o.audio_device,
                   (unsigned long)o.audio_buffer_ms * audio::kRate / 1000);
  const char* launcher = getenv("OKARINA_HAS_LAUNCHER");
  a.has_launcher = o.interactive() && launcher && !strcmp(launcher, "1");
  if (o.interactive() && reader.quick_controls()) a.quick_prompt = quick_prompt;
  const uint64_t id = core::start(a);
  if (id == 0) {
    kms::device_close(g_device);
    return 1;
  }
  const bool reading = reader.start();
  const struct timespec tick = {0, 50000000};
  bool paused = false, by_home = false;
  while (g_signal.load() == 0) {
    const auto state = core::result(id);
    if (state == core::RunResult::Quick) {
      if (!reading || !reader.quick_controls()) {
        LOG("FAIL Quick recovery needs both Anbernic and Home");
        break;
      }
    } else if (state != core::RunResult::Running) {
      break;
    }
    // A key held for evdev::kHomeHoldNs ends the run; no event comes while it is held, so each
    // poll asks the clock (the reader's timestamp is CLOCK_MONOTONIC). Not while the lid is
    // closed: the run is paused and the reader cleared the hold.
    if (!paused && reader.home_held(evdev::Reader::monotonic_ns())) {
      by_home = true;
      break;
    }
    const bool closed = reader.lid() == 1;
    if (closed && !paused) {
      LOG("okarina-linux: lid closed: the run is paused");
      core::pause(id);
      paused = true;
    } else if (!closed && paused) {
      LOG("okarina-linux: lid open: the run is resumed");
      core::resume(id, linux_platform::attach, nullptr);
      paused = false;
    }
#ifdef PLAY_PREPARE
    if (!paused) {
      std::unique_lock lock(boot_mutex, std::try_to_lock);
      if (lock) message::board_animate(&board, boot_panels);
    }
#endif
    nanosleep(&tick, nullptr);
  }
  reader.stop();
  if (by_home) LOG("okarina-linux: home key held %d ms: the run is ended", int(evdev::kHomeHoldNs / 1000000));
  if (g_signal.load() != 0) LOG("okarina-linux: signal %d: the run is ended", g_signal.load());
  const char* end = core::ended(id);
  char line[800];
  snprintf(line, sizeof line, "%s", end != nullptr ? end : "");
  const bool reopen = a.has_launcher && core::return_to_launcher(id);
  core::RunResult result;
  const char* warning = core::stop(id, &result);
#ifdef PLAY_PREPARE
  // Cancellation can skip the final progress notification.
  message::board_close(g_device, &board);
#endif
  const bool failed = result == core::RunResult::Failure;
  const char* diagnostic = warning;
  if (!diagnostic && failed && !by_home && !g_signal.load()) diagnostic = line;
  if (o.interactive() && diagnostic && *diagnostic) {
    uint32_t mask = 0, key = 0;
    message::parse_keys("any", &mask);
    if (message::show(g_device, panels, diagnostic, "Press any button", mask, 10,
                      "/dev/input", &key, err, sizeof err) < 0)
      LOG("FAIL showing end message: %s", err);
  }
  log_ring::flush();  // room for the closing line, whatever the run left in the ring
  if (line[0] != '\0') LOG("okarina-linux: %s", line);
  kms::device_close(g_device);
  // Only Okarina.sh handles this status, after the player releases both panels.
  const int status = cli::exit_code(result, warning);
  if (reopen && status == 0 && !by_home && !g_signal.load()) return 42;
  return status;
}
