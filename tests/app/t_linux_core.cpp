// The app's core (app/jni/app.cpp) on okarina-linux's platform (app/linux/platform_linux.cpp,
// kms.cpp) over a fake DRM device whose panels refresh at 60 Hz on the real CLOCK_MONOTONIC and
// whose page flips complete at the first vblank after their submit, with that vblank's time in
// the event. Vulkan composition and replay use stand-ins, motion is disabled and
// the guest is tests/app/fake_guest.cpp ("paced": a frame
// every refresh, a new picture every second one, the skip rule 4) - t_app's present-queue-run on
// Android's fake display, here on the panels' flips. A measured run (profile 1): the core's
// MEASURE and WINDOW lines come from the flip events - every new picture's present time known
// (none never shown, at most the mode set's one lost per screen), on the refresh grid, the queued
// ones at their refresh and none earlier, nine in ten or more two refreshes apart and on time
// against the guest's VBlanks, the GPU completion and compositor times named as missing.
// With `native flip phase frame_ms` (the RG DS Plus at 12 fps in p5-scene2): the
// core at --native `native` (2: the 11 ms queue margin), okarina-linux's held flips as --flip
// `flip`, the bottom panel's vblanks `phase` ns after the top's (two CRTCs not in step), each
// replayed frame `frame_ms` ms of work; the same checks hold. At 2 1 3900000 6 they hold with the
// flips held together; with each held in its own present (--flip 0) the bottom's refresh comes a
// refresh after the top's hold and the pictures fall to three or more refreshes apart.
// Every run queues as okarina-linux does (core::Start::pace 1, cli.cpp; t_linux_cli pins it).
// With a seventh argument `every` 3, the game draws a new picture every third
// guest VBlank and nothing for 20 frames once (a load pause): with pace 1 nine in ten intervals are
// three refreshes, on time, none early but after a picture that missed its flip; the fixed spacing
// (pace 0) shows a fifth of them early.
// Usage: t_linux_core <scratch dir> <fake guest> [native flip phase frame_ms [every]]; prints
// "PASS linux_core" last.
#include <android/log.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "app_core.h"
#include "app_log.h"
#include "cli.h"
#include "fake.h"
#include "kms.h"
#include "ledger.h"
#include "input.h"
#include "platform_linux.h"

void app_log(const char* fmt, ...) {
  char line[4096];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof line, fmt, a);
  va_end(a);
  __android_log_print(ANDROID_LOG_INFO, "OOT3D", "%s", line);
}

#include <atomic>
#include <thread>

#include "game.h"
#include "menu.h"
#include "vulkan_kms.h"
PanelSizes panel_sizes{};

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    ++g_fail;
  }
}

// --- the device: vblanks end at kBase + k * P on CLOCK_MONOTONIC --------------------------------
constexpr int64_t P = 16666666, VB = 1428571;  // the mode below: 800 x 525 at 25200 kHz
int64_t g_base = 0;
int64_t g_phase = 0;  // the bottom's vblanks this much after the top's
constexpr uint32_t kBottomCrtc = 51;  // panels(): the bottom (DSI-1) keeps CRTC 0, id 51
struct Flip {
  void* data;
  int64_t at;
};
std::vector<Flip> g_pending;  // the render thread's alone (the core's present lock)
int g_bo = 1;
std::atomic<int> releases{0}, menus{0}, lower_only{0};
int removed = 0, grabs = 0, counters = 0;

int64_t mono() {
  timespec t = {};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
void sleep_to(int64_t ns) {
  const timespec t = {time_t(ns / 1000000000), long(ns % 1000000000)};
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) != 0) {
  }
}
// The end of the first vblank that starts after `t`.
int64_t vblank_after(int64_t t) {
  int64_t k = (t + VB - g_base) / P + 1;
  if (g_base + (k - 1) * P - VB > t) --k;
  return g_base + k * P;
}
int import(void*, const kms::Panel&, int, uint32_t, uint32_t, bool, uint32_t* fb) {
  *fb = g_bo++;
  return 0;
}
int remove_fb(void*, uint32_t) {
  ++removed;
  return 0;
}
int f_set_crtc(void*, const kms::Panel&, uint32_t) { return 0; }
int f_page_flip(void*, uint32_t crtc, uint32_t, void* data) {
  const int64_t ph = crtc == kBottomCrtc ? g_phase : 0;
  g_pending.push_back(Flip{data, vblank_after(mono() - ph) + ph});
  return 0;
}
int f_wait_event(void*, int) {
  if (g_pending.empty()) return 0;
  const Flip f = g_pending.front();
  g_pending.erase(g_pending.begin());
  sleep_to(f.at);
  kms::Screens::flipped(f.data, uint32_t(f.at / 1000000000), uint32_t(f.at % 1000000000 / 1000), 0);
  return 1;
}
int f_monotonic(void*) { return 1; }
int64_t f_now(void*) { return mono(); }
void f_sleep_until(void*, int64_t t) { sleep_to(t); }
const kms::Ops kOps = {nullptr,
                       f_set_crtc, f_page_flip, f_wait_event, f_monotonic,
                       f_now, f_sleep_until, import, remove_fb};

void panels(kms::Panel p[2]) {
  kms::Connector c[2] = {};
  for (int k = 0; k < 2; ++k) {
    c[k].id = 70u + uint32_t(k);
    snprintf(c[k].name, sizeof c[k].name, "DSI-%d", k + 1);
    c[k].connected = true;
    c[k].modes = 1;
    c[k].mode[0] = kms::Mode{640, 480, 60, true, 25200, 800, 525};
    c[k].possible_crtcs = 0x3;
    c[k].current_crtc = k;
  }
  const uint32_t crtcs[2] = {51, 52};
  const char* const names[2] = {"DSI-2", "DSI-1"};
  char err[256];
  check(kms::choose(c, 2, crtcs, 2, names, p, err, sizeof err), "the panels chosen");
}
}  // namespace

namespace boss {
static bool registered[2];
static int acquired[2];
static uint64_t sequence[2];
static std::thread::id owner;
static bool hold_boot;
void with_game(void (*run)(void*), void* arg) {
  owner = std::this_thread::get_id();
  if (hold_boot) {
    LOG("test: preparing shaders");
    for (int i = 0; i < 500 && !play_cancelled(); ++i) usleep(10000);
  }
  if (!play_cancelled()) run(arg);
}
bool live_lists() { return false; }  // The fake guest takes --boundary.
void reset_game() {}
static bool compare;
static uint32_t frame;
static unsigned lower, changed, shots;
void compare_lower(bool enable) { compare = enable; }
uint64_t lower_content() { return compare ? (frame < 32 ? 1 : 2) : 0; }
void wait_game() {}
int game_frame(Session* session, const uint8_t* record, uint32_t size, uint32_t k) {
  frame = k;
  return session_frame(session, record, size, k, nullptr);
}
uint32_t game_texture(int i, uint32_t* rows, uint32_t* w, uint32_t* h) {
  *rows = i ? 320 : 400;
  *w = PanelWidth(i);
  *h = PanelHeight(i);
  check(*w == 480 && *h == *rows * 2, "default render sizes");
  return 1;
}
bool compose(int i, const Composition& c) {
  if (compare && i && !c.overlay && !c.overlay_fade && !c.grab) {
    ++lower;
    if (lower_content() == 2) ++changed;
    if (c.shot) {
      check(frame == 19, "both serials unchanged on requested capture");
      ++shots;
    }
  }
  check(c.w == 640 && c.h == (i ? 480 : 384) && c.x == 0 && c.y == (i ? 0 : 48),
        "2x screen placed on the panel");
  check(c.filter == (i ? 0 : 1), "only the upper screen is reduced");
  if (c.overlay_fade && !c.overlay)
    check(sequence[i] && c.overlay_sequence == sequence[i], "resume reuses the uploaded menu");
  if (c.overlay) {
    static uint8_t fade[2];
    const bool repaint = c.overlay_sequence > sequence[i];
    check(repaint || (c.overlay_sequence == sequence[i] && c.overlay_fade < fade[i]),
          "only a fade-in can reuse the previous upload");
    fade[i] = c.overlay_fade;
    sequence[i] = c.overlay_sequence;
    check(c.overlay_w == 640 && c.overlay_h == 480, "native menu canvas size");
    if (i) {
      // A minute change redraws both panels. Only the selection moves on its own.
      static uint64_t last_top = 0;
      if (repaint && sequence[0] == last_top) ++lower_only;
      last_top = sequence[0];
      ++menus;
    }
  }
  if (c.grab) {
    check(!c.overlay && !c.overlay_fade, "menu screenshot excludes the menu");
    memset(c.grab, 42, 640 * 480 * 4);
    ++grabs;
  }
  if (c.shot) {
    memset(c.shot, 13, 640 * 480 * 4);
    c.shot[479 * 640 * 4] = c.overlay ? 73 : 91;
  }
  if (c.rect_count) {
    check(!i && c.rects && c.rect_count <= 21, "upper panel counter");
    ++counters;
  }
  if (!registered[i]) {
    for (int j = 0; j < 4; ++j)
      if (!vulkan_kms_register(i, j, j, 640 * 4, 0, true)) return false;
    registered[i] = true;
  }
  acquired[i] = vulkan_kms_acquire(i);
  return acquired[i] >= 0;
}
bool flip(int i) { return vulkan_kms_present(i, acquired[i], -1); }
void release_display() {
  check(owner == std::this_thread::get_id(), "display released on the render thread");
  for (int i = 0; i < 2; ++i) {
    check(vulkan_kms_clock(i) != nullptr, "release before detach");
    vulkan_kms_release(i);
    registered[i] = false;
  }
  ++releases;
}
}  // namespace boss

int main(int argc, char** argv) {
  if (argc != 3 && argc != 7 && argc != 8) {
    printf("usage: t_linux_core <scratch dir> <fake guest> [native flip phase frame_ms "
           "[every]]\n");
    return 2;
  }
  const bool timed = argc >= 7;
  const int native = timed ? atoi(argv[3]) : 2;
  const int flip = timed ? atoi(argv[4]) : kms::Screens::kFlipPaired;
  g_phase = timed ? atoll(argv[5]) : 0;
  if (timed) fake::frame_ms(atoi(argv[6]));
  const int every = argc == 8 ? atoi(argv[7]) : 2;
  if (every != 2 && every != 3) {
    printf("FAIL linux_core: every is 2 or 3\n");
    return 2;
  }
  char dir[1024], files[1200], libs[1200], link[1300], guest[4096];
  snprintf(dir, sizeof dir, "%s/linux-core", argv[1]);
  snprintf(files, sizeof files, "%s/files", dir);
  snprintf(libs, sizeof libs, "%s/libs", dir);
  mkdir(dir, 0700), mkdir(files, 0700), mkdir(libs, 0700);
  snprintf(link, sizeof link, "%s/libguest.so", libs);
  unlink(link);
  if (realpath(argv[2], guest) == nullptr || symlink(guest, link) != 0) {
    printf("FAIL linux_core: cannot link the fake guest\n");
    return 1;
  }
  g_base = mono() + 3000000;
  kms::Panel p[2];
  panels(p);
  check(p[1].crtc_id == kBottomCrtc, "the bottom on CRTC 51");
  linux_platform::open(kOps, p, flip);
  fake::screen_change_every(every);  // a new picture every second guest frame, as the game draws
  if (every == 3) fake::screen_pause(150, 20);  // in the measure window: one load pause

  core::Start a = {};
  a.top_display = 0, a.bottom_display = 1;
  a.files = files, a.libs = libs;
  a.frames = 400, a.interval = 1, a.warmup_s = 1, a.measure_s = 3, a.wait_ms = 100;
  a.profile = 1, a.audio = 0, a.audio_hw = 8;
  a.image = "paced", a.romfs = "", a.save = "save", a.input = "", a.fault = "";
  a.quiet_ms = 5000, a.skip = 4, a.place = 0, a.lever = 0, a.native_res = native, a.state = "";
  a.gyro = 0, a.gyro_sens = 100, a.apk_romfs = "", a.source_dir = "", a.shared_save = "";
  a.game_romfs = "", a.language = "";
  a.profile_off = cli::Options().profile_off;
  a.pace = 1;  // okarina-linux's (cli.cpp start; t_linux_cli checks it)
  a.slow_files = 1;  // the same
  char old_boundary[1300];
  snprintf(old_boundary, sizeof old_boundary, "%s/boundary.bin", files);
  if (FILE* f = fopen(old_boundary, "w")) fclose(f);  // an earlier build's
  a.shot = a.counter_on = a.vulkan = 1;
  const uint64_t id = core::start(a);
  check(id != 0, "the run started");
  const char* end = fake::log_wait("END ", 20000);
  check(end != nullptr && strncmp(end, "END ok", 6) == 0, "the run ended ok");
  core::RunResult final;
  check(!core::stop(id, &final) && final == core::RunResult::Success, "measurement succeeded");

  // slow_files: no boundary file, an earlier build's removed; the guest's log and recording came
  // through the app and are whole.
  check(access(old_boundary, F_OK) != 0, "no boundary file in the files directory");
  const std::string all = std::string(files) + "/recordings/";
  std::string newest;
  if (DIR* d = opendir(all.c_str())) {
    while (const dirent* e = readdir(d))
      if (e->d_name[0] != '.' && newest < e->d_name) newest = e->d_name;
    closedir(d);
  }
  auto has = [&](const char* name, const char* want) {
    char line[300];
    bool found = false;
    if (FILE* f = fopen((all + newest + "/" + name).c_str(), "r")) {
      while (fgets(line, sizeof line, f)) found |= strcmp(line, want) == 0;
      fclose(f);
    }
    return found;
  };
  const bool recorded = has("play.input", "# fake guest record\n");
  const bool logged = has("guest.log", "fake guest: record fd:3\n");
  check(recorded && logged, "the guest's recording and log reached their files through the app");

  check(fake::log_lines("display clock: Linux KMS page-flip events (DRM_CAP_TIMESTAMP_MONOTONIC 1)") == 1,
        "the run names its display clock");
  check(fake::log_lines("present: new pictures queued two refreshes apart on the display's clock") == 1,
        "the core queues its pictures on the panels' clock");
  check(fake::log_lines("display clock: the top screen's present times collected") >= 1 &&
            fake::log_lines("display clock: the bottom screen's present times collected") >= 1,
        "both screens' present times collected");
  static const char* const kScreens[] = {"top", "bottom"};
  for (const char* screen : kScreens) {
    char prefix[80];
    snprintf(prefix, sizeof prefix, "MEASURE pictures on the display, %s: ", screen);
    const char* d = fake::log_wait(prefix, 0);
    unsigned n = 0, c[5] = {}, same = 9, never = 9, lost = 9, at = 0, later = 9, earlier = 9;
    unsigned on = 0, late = 0, late2 = 0, early = 0, pauses = 0;
    double off = 9;
    check(d != nullptr &&
              sscanf(d + strlen(prefix),
                     "%u intervals between new pictures shown; in refreshes: 1: %u, 2: %u, 3: %u, "
                     "4+: %u; in the same refresh %u, never shown %u, present time lost %u; the "
                     "largest distance of an interval from whole refreshes %lf ms; queued: at "
                     "their refresh %u, later %u, earlier %u; against the guest's VBlanks: on time "
                     "%u, late %u (by 2 or more refreshes %u), early %u, load pauses %u",
                     &n, &c[1], &c[2], &c[3], &c[4], &same, &never, &lost, &off, &at, &later,
                     &earlier, &on, &late, &late2, &early, &pauses) == 17,
          "a MEASURE pictures on the display line per screen");
    printf("linux_core: %s: %u intervals (2: %u, 3: %u), lost %u, off %.3f ms; queued at %u, later %u, "
           "earlier %u; on time %u, late %u (2+ %u), early %u, pauses %u\n",
           screen, n, c[2], c[3], lost, off, at, later, earlier, on, late, late2, early, pauses);
    check(n >= (every == 2 ? 60u : 40u), "at least 60 (40) intervals between new pictures in the 3 s window");
    check(never == 0 && lost <= 1, "every picture's present time known but the mode set's");
    check(off < 0.01, "the present times on the panel's refresh grid (the events' times)");
    check(at * 10 >= n * 9 && earlier == 0, "the queued pictures at their refresh, none earlier");
    if (every == 2)
      check(c[2] * 10 >= n * 9 && on * 10 >= (on + late + early) * 9,
            "nine in ten pictures two refreshes apart and on time against the guest's VBlanks");
    else
      // A picture that misses its flip (`later`) is shown a refresh late, and the next one, at its own
      // refresh, then counts as early: one 10 ms stop of the host does it (CI, 2026-12-19). Early
      // with no such picture before it is the queueing's fault.
      check(c[3] * 10 >= (n - pauses) * 9 && on * 10 >= (on + late + early) * 9 &&
                early <= later && pauses >= 1,
            "pace 1: pictures 3 guest VBlanks apart nine in ten 3 refreshes apart and on time, "
            "none early but after one that missed its flip, the load pause counted apart");
  }
  check(fake::log_lines("MEASURE gpu done, top: no completion times") == 1,
        "the GPU's completion named as missing");
  const char* comp = fake::log_wait("MEASURE compositor, top: ", 0);
  check(comp != nullptr &&
            strstr(comp, "times not supported: rendering complete, latch, first composition "
                         "start, its GPU finished, last composition start") != nullptr,
        "the compositor's times named as missing");
  const char* w = fake::log_wait("WINDOW 1 s: ", 0);
  check(w != nullptr && strstr(w, "on the display top: on time ") != nullptr,
        "a WINDOW line with the display's counts");
  // The render thread's ledger line of the same second: its wall parts sum to its total, which is
  // the second (ledger.h), each part named.
  const char* led = fake::log_wait("LEDGER 1 s: ", 0);
  double total = 0, sum = 0, v = 0;
  int named = 0;
  if (led != nullptr && sscanf(led, "LEDGER 1 s: wall total %lf", &total) == 1) {
    const char* q = strstr(led, "; wall ms") + 9;
    const char* end = strstr(q, "; cpu ms");
    for (int p = 0; p < ledger::kParts; ++p) {
      char key[40];
      snprintf(key, sizeof key, " %s ", ledger::name(p));
      const char* f = strstr(q, key);
      if (f != nullptr && f < end && sscanf(f + strlen(key), "%lf", &v) == 1) sum += v, ++named;
    }
  }
  check(named == ledger::kParts && sum > total - 1.0 && sum < total + 1.0 && total > 900.0 &&
            total < 1200.0,
        "a LEDGER line: every part named, the wall parts sum to the second's wall time");
  check(led != nullptr && strstr(led, "; replay stages ") != nullptr,
        "the LEDGER line gives the replay's stages beside the replay part");
  check(releases == 1 && removed == 8 && g_pending.empty(), "measured scan-out rings retired");

  // The paced guest keeps absolute deadlines while the menu stalls its queue. Exercise the
  // lid and menu separately so the cadence test starts without a backlog of overdue frames.
  linux_platform::attach(nullptr);
  a.frames = 45;
  a.lever = 4;
  a.warmup_s = a.measure_s = 0;
  const int from = fake::log_count();
  const uint64_t menu_id = core::start(a);
  check(menu_id != 0, "the menu run started");
  auto wait = [](const std::atomic<int>& count, int n) {
    for (int j = 0; j < 300 && count < n; ++j) usleep(10000);
    return count >= n;
  };
  check(fake::log_wait("first frame shown", 3000, from) && core::menu_toggle(), "open menu");
  check(wait(menus, 1), "paint menu");
  core::pause(menu_id);
  check(wait(releases, 2), "lid releases Vulkan images");
  core::resume(menu_id, linux_platform::attach, nullptr);
  check(wait(menus, 2), "repaint menu on resume");
  for (int i = 0; i < menu::kSettings; ++i) core::menu_key(menu::kKeyDown);
  core::menu_key(menu::kKeyAccept);
  for (int i = 0; i < menu::kScreenshot; ++i) core::menu_key(menu::kKeyDown);
  core::menu_key(menu::kKeyAccept);
  check(fake::log_wait("MENU screenshot ", 3000, from), "capture both panels");
  core::menu_key(menu::kKeyBack);
  core::menu_key(menu::kKeyBack);
  const char* menu_end = fake::log_wait("END ", 5000, from);
  check(menu_end && strncmp(menu_end, "END ok", 6) == 0, "the menu run ended ok");
  core::stop(menu_id);
  check(!boss::compare, "paired flips always submit changed lower serials");
  check(releases == 3 && removed == 24 && g_pending.empty(), "both menu scan-out rings retired twice");
  check(counters > 0 && grabs == 2, "counter and both screenshot buffers");
  for (const char* screen : kScreens) {
    for (bool menu : {false, true}) {
      std::string path = std::string(files) + (menu ? "/shot-menu-" : "/shot-") + screen + ".ppm";
      FILE* f = fopen(path.c_str(), "rb");
      constexpr char header[] = "P6\n640 480\n255\n";
      char buf[sizeof header - 1];
      check(f && fread(buf, 1, sizeof buf, f) == sizeof buf && !memcmp(buf, header, sizeof buf) &&
            getc(f) == (menu ? 73 : 91), "shot starts with the upper left pixel");
      if (f) fclose(f);
    }
  }

  // FBINFO advances every fourth frame. The lower picture changes once.
  // Request the capture between two switches, while the serial is unchanged.
  linux_platform::open(kOps, p, kms::Screens::kFlipThread);
  fake::screen_change_every(2);
  fake::bottom_change_every(2);
  a.lever = 4;
  a.shot = 20;
  a.frames = 56;
  const int begin = fake::log_count();
  const uint64_t reuse = core::start(a);
  check(reuse != 0, "the lower panel run started");
  const char* result = fake::log_wait("END ", 5000, begin);
  check(result && strncmp(result, "END ok", 6) == 0, "the lower panel run ended ok");
  core::stop(reuse);
  check(boss::shots == 1, "the held panel was captured");
  check(boss::changed && boss::lower > boss::changed, "both lower pictures reached composition");
  check(boss::lower < 10, "unchanged pictures did not all flip");

  // Restore at the same lower content ID. No serial changes after the
  // first record. Check the game picture before and after the menu.
  linux_platform::attach(nullptr);
  const std::string state = std::string(files) + "/states/still";
  mkdir(state.c_str(), 0700);
  auto write_part = [&](const char* part, const char* text) {
    FILE* f = fopen((state + "/" + part).c_str(), "w");
    check(f, "create state part");
    if (f) {
      fputs(text, f);
      fclose(f);
    }
  };
  write_part("fake.txt", "fake state 32");
  write_part("renderer.bin", "fake renderer 32");
  a.state = "still";
  a.shot = 0;
  // The fake guest keeps its original deadlines during the held-key test.
  // Leave enough frames after the hold to see the menu fade finish.
  a.frames = timed ? 77 : 120;
  fake::screen_change_every(1000);
  const int restore_from = fake::log_count(), overlays = menus.load();
  const unsigned before = boss::lower;
  const uint64_t restore = core::start(a);
  check(restore && fake::log_wait("first frame shown", 3000, restore_from), "restored game");
  const int detached = releases.load() + 1;
  core::pause(restore);
  check(wait(releases, detached), "release the still panel");
  const int resume_from = fake::log_count();
  core::resume(restore, linux_platform::attach, nullptr);
  check(fake::log_wait("present bottom screen", 3000, resume_from), "replace the still panel");
  check(core::menu_toggle() && wait(menus, overlays + 1), "open menu after restore");
  if (!timed) {
    const int steps = lower_only.load();
    core::menu_key(menu::kKeyDown);
    check(wait(menus, overlays + 3) && wait(lower_only, steps + 1),
          "one Down press repaints the selection without refreshing the top each time");
    // Let a slow host finish the transition. A stationary selection must stop drawing.
    bool idle = false;
    for (int i = 0; i < 10 && !idle; ++i) {
      const int drawn = lower_only.load();
      sleep_to(mono() + menu::RowTransition::kDuration);
      idle = lower_only.load() == drawn;
    }
    check(idle, "the menu stopped animating without another key");
    // Down selected Save state. Slot changes do not animate the row, so
    // the next repaints require more than the initial Right press.
    const int first = menus.load();
    input::pad(1u << 4);
    check(wait(menus, first + 3), "holding Right browses slots without more input events");
    input::pad(0);
  }
  core::menu_key(menu::kKeyBack);
  result = fake::log_wait("END ", 5000, restore_from);
  check(result && strncmp(result, "END ok", 6) == 0, "the restored run ended ok");
  core::stop(restore);
  check(boss::lower == before + 3, "redraw on restore, surface replacement and menu exit");
  if (!timed) {
    using core::RunResult;
    auto await_result = [](uint64_t run) {
      for (int i = 0; i < 500 && core::result(run) == RunResult::Running; ++i) usleep(10000);
      return core::result(run);
    };
    static std::atomic<bool> prompt{false};
    a.quick_prompt = [](const char* reason) {
      prompt.store(reason != nullptr);
      return true;
    };
    a.profile = 0;
    a.state = "";
    a.image = "stop";
    a.frames = 4;
    auto start = [&] {
      linux_platform::attach(nullptr);
      return core::start(a);
    };
    auto failed = [&](const char* why) {
      const auto run = start();
      check(run && await_result(run) == RunResult::Failure, "terminal failure");
      const char* line = core::ended(run);
      check(line && strstr(line, why) && !prompt, "diagnostic without Quick");
      check(!core::stop(run, &final) && final == RunResult::Failure, "failure without save warning");
    };
    const int boot_from = fake::log_count();
    boss::hold_boot = true;
    const auto boot = start();
    check(fake::log_wait("test: preparing shaders", 3000, boot_from), "entered preparation");
    check(!core::stop(boot, &final) && final == RunResult::Success,
          "Home during Vulkan preparation is a clean exit");
    check(fake::log_wait("END ok: Vulkan preparation cancelled", 0, boot_from) &&
              !fake::log_wait("guest started:", 0, boot_from), "cancel before launch");
    boss::hold_boot = false;
    failed("forced at frame 4");
    a.image = "../invalid";
    failed("an extra names no plain file");
    a.image = "stop";
    const std::string quick = std::string(files) + "/states/quick";
    check(rename(state.c_str(), quick.c_str()) == 0, "install the synthetic Quick slot");
    a.input = "play.input";
    failed("forced at frame 4");
    a.input = "";
    const auto quit = start();
    check(await_result(quit) == RunResult::Quick && prompt, "offer Quick after guest STOP");
    check(!core::stop(quit, &final) && final == RunResult::Failure && !prompt,
          "Home leaves recovery with the original failure");

    a.image = "paced";
    a.frames = 600;
    fake::stop_at_frame(4);
    const auto retry = start();
    check(await_result(retry) == RunResult::Quick && prompt, "offer Quick after renderer STOP");
    fake::stop_at_frame(-1);
    const int next = fake::log_count();
    input::menu_button(true);
    input::menu_button(false);
    check(fake::log_wait("first frame shown", 5000, next) && !prompt &&
              core::result(retry) == RunResult::Running && !core::ended(retry),
          "Anbernic closes the prompt and restarts from Quick");
    check(!core::stop(retry, &final) && final == RunResult::Success,
          "Home during recovered play succeeds");

    a.has_launcher = true;
    const int launcher_from = fake::log_count();
    const auto launcher_run = start();
    check(fake::log_wait("first frame shown", 5000, launcher_from) && core::menu_toggle(),
          "open menu in a game started by the launcher");
    core::menu_key(menu::kKeyUp);  // Quit game
    core::menu_key(menu::kKeyUp);  // Back to launcher
    core::menu_key(menu::kKeyAccept);
    check(!core::return_to_launcher(launcher_run), "opening the prompt does not request a return");
    core::menu_key(menu::kKeyRight);
    core::menu_key(menu::kKeyAccept);
    check(await_result(launcher_run) == RunResult::Success && core::return_to_launcher(launcher_run) &&
              !core::player_quit(launcher_run) && !prompt,
          "confirmed return succeeds without Quit or Quick recovery");
    check(!core::stop(launcher_run, &final) && final == RunResult::Success, "clean return to launcher");

    const int menu_from = fake::log_count();
    const auto menu_run = start();
    check(fake::log_wait("first frame shown", 5000, menu_from) && core::menu_toggle(), "open quit menu");
    core::menu_key(menu::kKeyUp);  // wrap from Resume to Quit game
    core::menu_key(menu::kKeyAccept);
    core::menu_key(menu::kKeyRight);
    core::menu_key(menu::kKeyAccept);
    check(await_result(menu_run) == RunResult::Success && core::player_quit(menu_run) &&
              !core::return_to_launcher(menu_run) && !core::return_to_launcher(launcher_run),
          "confirmed menu exit succeeds without Quick");
    check(!core::stop(menu_run, &final) && final == RunResult::Success, "clean menu exit");
  }
  if (g_fail != 0) {
    printf("FAIL linux_core: %d checks\n", g_fail);
    return 1;
  }
  printf("PASS linux_core\n");
  return 0;
}
