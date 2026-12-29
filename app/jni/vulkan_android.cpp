// The Android equivalent of the Linux launcher's renderer options. The app
// process can run several Activities in succession. Keep paths and options
// local to the renderer, out of the process and guest environments.
#include "app_core.h"
#include "app_log.h"
#include "vulkan_window.h"
#include "game.h"
#include "panel-size.h"
#include "vulkan_cache.h"
#include <cstring>
#include <jni.h>
#include <atomic>
#include <string>

namespace {
std::string cache, game, code;
char key[65];
bool prepare;
std::atomic<jlong> progress{-1};
}

void boss::android_game(const char *files, const char *libs, const char *elf,
                        const char *romfs, bool warm) {
  cache = files;
  code = cache + "/" + elf;
  game = *romfs == '/' ? romfs : cache + "/" + romfs;
  if (!*elf || !*romfs) game.clear();
  prepare = warm && *elf && *romfs;
  progress.store(prepare ? 0 : -1);
  // A snapshot stores portable SPIR-V, never the driver's pipeline binaries.
  key[0] = 0;
  if (!*elf) return;  // Synthetic guest, no game catalogue.
  auto build = vulkan_cache::build_id((std::string(libs) + "/liboot3d.so").c_str());
  auto image = vulkan_cache::build_id(code.c_str());
  snprintf(key, sizeof key, "%032llx%032llx", (unsigned long long)build, (unsigned long long)image);
  if (!build || !image) key[0] = 0;
}

const char *play_option(const char *name) {
  if (!strcmp(name, "XDG_CACHE_HOME")) return cache.c_str();
  if (!strcmp(name, "OKARINA_ROMFS")) return game.c_str();
  if (!strcmp(name, "OKARINA_ELF")) return code.c_str();
  if (!strcmp(name, "VK_PLAY_KEY")) return key;
  if (!strcmp(name, "VK_SKIP_PREPARE")) return prepare ? nullptr : "1";
  static const char *const enabled[] = {
      "SUBMIT_FIRST", "PACK_VERTEX", "KEEP_COMMANDS", "SECOND_COMMAND",
      "OVERLAP", "RECORD_AHEAD", "DEFER_IDLE", "QUICK_STORE",
      "REUSE_STATE", "STATE_TABLE", "TEXTURE_PAGES", "VK_PARALLEL_BOOT"};
  for (auto option : enabled)
    if (!strcmp(name, option)) return "1";
  return nullptr;
}

// Publish a consistent snapshot of the real counters for the blade and the
// legacy percentage view. High word: total. Low word: pipeline flag and done.
// -1 hides the overlay when the render callback can start the guest.
extern "C" void play_progress(unsigned done, unsigned total, int stages) {
  progress.store((jlong(total) << 32) | (stages ? 0 : 0x80000000u) | done);
}

void boss::android_ready() { progress.store(-1); }

extern "C" JNIEXPORT jlong JNICALL Java_dev_okarina_app_Main_vulkanProgress(JNIEnv*, jclass) {
  return progress.load();
}

// VK_GOOGLE_display_timing gives presentation times only. The other
// compositor and GPU timestamps remain unsupported.
namespace platform {
DisplayTimes display_times() {
  const bool enabled = android_timing();
  LOG("display clock: VK_GOOGLE_display_timing %s", enabled ? "yes" : "no, FPS counts submissions");
  return {enabled, enabled, enabled};
}
bool frame_times_on(ClockDisplay, ClockSurface s) {
  int64_t times[3];
  return android_period(s, times);
}
bool frame_time_supported(ClockDisplay, ClockSurface, Stamp name) {
  return name == kDisplayPresentTime;
}
bool next_frame(ClockDisplay, ClockSurface s, uint64_t* id) {
  return android_next_frame(s, id);
}
bool frame_times(ClockDisplay, ClockSurface s, uint64_t id, int n, const Stamp* names, int64_t* times) {
  return n == 1 && names[0] == kDisplayPresentTime && android_frame_time(s, id, times);
}
bool compositor_timing(ClockDisplay, ClockSurface s, int64_t times[3]) {
  return android_period(s, times);
}
bool present_at(ClockDisplay, ClockSurface s, int64_t t) { return android_present_at(s, t); }
}  // namespace platform
