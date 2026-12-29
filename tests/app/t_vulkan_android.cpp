// Exercise the Android Vulkan cache key, startup progress and presentation clock.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "vulkan_cache.h"
#include "vulkan_window.h"
#include "game.h"
#include "app_core.h"
#include <jni.h>
#include <string>

extern "C" jlong Java_dev_okarina_app_Main_vulkanProgress(JNIEnv*, jclass);
extern "C" void play_progress(unsigned, unsigned, int);
void app_log(const char*, ...) {}
static bool timing;
static int clock_id;
static int64_t requested;
bool android_timing() { return timing; }
bool android_period(void* clock, int64_t* times) {
  times[1] = 16666667;
  return clock == &clock_id;
}
bool android_present_at(void* clock, int64_t time) {
  requested = time;
  return clock == &clock_id;
}
bool android_next_frame(void* clock, uint64_t* id) {
  *id = 7;
  return clock == &clock_id;
}
bool android_frame_time(void* clock, uint64_t id, int64_t* time) {
  *time = requested;
  return clock == &clock_id && id == 7;
}

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    ++g_fail;
  }
}
void put(const char* path, const char* text) {
  const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd >= 0) (void)!write(fd, text, strlen(text)), close(fd);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return printf("usage: t_vulkan_android <scratch dir>\n"), 2;
  char a[1100], b[1100], c[1100];
  snprintf(a, sizeof a, "%s/build-a", argv[1]);
  snprintf(b, sizeof b, "%s/build-b", argv[1]);
  snprintf(c, sizeof c, "%s/build-a-copy", argv[1]);
  put(a, "okarina-linux build one");
  put(b, "okarina-linux build two");
  put(c, "okarina-linux build one");
  const int64_t ia = vulkan_cache::build_id(a), ib = vulkan_cache::build_id(b), ic = vulkan_cache::build_id(c);
  check(ia > 0 && ib > 0, "a readable build has a positive identity");
  check(ia != ib, "another build has another identity");
  check(ia == ic, "the same build has the same identity");
  // FNV-1a 64 of "a" is af63dc4c8601ec8c; the top bit cleared.
  put(a, "a");
  check(vulkan_cache::build_id(a) == int64_t(0x2F63DC4C8601EC8Cu), "the identity is FNV-1a 64, top bit clear");
  snprintf(c, sizeof c, "%s/none", argv[1]);
  check(vulkan_cache::build_id(c) == 0, "no file: identity 0");
  put(b, "");
  check(vulkan_cache::build_id(b) == 0, "an empty file: identity 0");

  std::string lib = std::string(argv[1]) + "/liboot3d.so";
  put(lib.c_str(), "build");
  auto progress = [] { return Java_dev_okarina_app_Main_vulkanProgress(nullptr, nullptr); };
  boss::android_game(argv[1], argv[1], "build-a", "game.bin:0:1", true);
  std::string key = play_option("VK_PLAY_KEY");
  check(key.size() == 64 && progress() == 0 && !play_option("VK_SKIP_PREPARE"), "prepare enabled");
  check(std::string(play_option("OKARINA_ROMFS")) == std::string(argv[1]) + "/game.bin:0:1",
        "relative RomFS path resolved");
  play_progress(8, 24, 1);
  check(progress() == (jlong(24) << 32) + 8, "shader stage progress");
  play_progress(9, 24, 0);
  check(progress() == (jlong(24) << 32) + 0x80000009u, "pipeline progress");
  boss::android_ready();
  check(progress() == -1, "progress hidden after preparation");
  put(lib.c_str(), "another build");
  boss::android_game(argv[1], argv[1], "build-a", "/abs/game:0:1", false);
  check(key != play_option("VK_PLAY_KEY") && play_option("VK_SKIP_PREPARE"), "changed build");
  check(std::string(play_option("OKARINA_ROMFS")) == "/abs/game:0:1", "absolute RomFS");
  boss::android_game(argv[1], argv[1], "build-b", "", true);
  check(!*play_option("VK_PLAY_KEY") && progress() == -1, "missing game identity");

  check(!*play_option("OKARINA_ROMFS"), "no font source without a RomFS");

  using namespace platform;
  check(!display_times().frames, "no timestamps without extension");
  timing = true;
  auto t = display_times();
  check(t.frames && t.compositor && t.presentation, "presentation clock enabled");
  uint64_t id = 0;
  int64_t values[3] = {};
  check(frame_times_on(nullptr, &clock_id) && compositor_timing(nullptr, &clock_id, values)
            && values[1] == 16666667, "panel refresh");
  check(next_frame(nullptr, &clock_id, &id) && id == 7 && present_at(nullptr, &clock_id, 123),
        "panel frame ID and deadline");
  for (int i = 0; i < kStamps; ++i) {
    auto name = Stamp(i);
    check(frame_time_supported(nullptr, &clock_id, name) == (name == kDisplayPresentTime),
          "only presentation timestamps supported");
    check(frame_times(nullptr, &clock_id, id, 1, &name, values) == (name == kDisplayPresentTime),
          "read only supported timestamp");
  }
  check(values[0] == 123, "presentation timestamp");

  if (g_fail == 0) printf("PASS vulkan_android\n");
  return g_fail == 0 ? 0 : 1;
}
