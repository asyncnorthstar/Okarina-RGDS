// Android entry points, window ownership, display timing and logging.
#include <android/log.h>
#include <android/native_window_jni.h>
#include "vulkan_window.h"
#include <jni.h>
#include <stdarg.h>
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_core.h"
#include "app_log.h"
#include "blit.h"
#include "motion.h"

// app_log.h on Android: one liblog line, tag "OOT3D", priority INFO. The line is formatted here
// and handed to liblog as "%s", which formats it again into its own buffer (a line longer than
// that buffer is cut there, as it was when the core called liblog itself).
void app_log(const char* fmt, ...) {
  char line[4096];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof line, fmt, a);
  va_end(a);
  __android_log_print(ANDROID_LOG_INFO, "OOT3D", "%s", line);
}

namespace {
// The windows Main.java's surfaces give (ANativeWindow_fromSurface), under g_present_mu once the
// render thread runs.
ANativeWindow* g_window[2];
std::atomic<int> g_battery{-1};
}  // namespace

extern "C" ANativeWindow* android_window(int i) { return g_window[i]; }

namespace platform {
void release_window(int i) {
  if (g_window[i] != nullptr) ANativeWindow_release(g_window[i]);
  g_window[i] = nullptr;
}
// The in-game menu's battery: only Java reaches it on Android, so Main.java's poll brings it
// (menuStatus). The resolution is the APK's setting
// (docs/architecture/08-boundary-and-app.md, "Settings").
int battery() { return g_battery.load(); }
bool chooses_size() { return false; }
}  // namespace platform

extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Main_menuStatus(JNIEnv*, jclass, jint battery) {
  g_battery.store(int(battery));
}

// The lower screen's rotation for aiming by motion (motion_core.h, to_screen), before start().
extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Main_motionRotation(JNIEnv*, jclass, jint rotation) {
  motion_rotation(int(rotation));
}

#ifdef OKARINA_VK_DISPLAY
// VK_GOOGLE_display_timing gives presentation times only. The other
// compositor and GPU timestamps remain unsupported.
namespace platform {
DisplayTimes display_times(const char*) {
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
#endif

// Starts a run on the two surfaces and returns its number (0: none started). Round 107 (review
// 197 N4): a new activity can be made before the last one's onDestroy (BACK during a run and an
// immediate am start; am start --activity-clear-task) - the last one is then on its way out, so
// its run is ended here ("ended: a newer activity started a run") and released, and the new run
// starts; that activity's own stop() later finds its number out of date and does nothing.
extern "C" JNIEXPORT jlong JNICALL Java_dev_okarina_app_Main_start(
    JNIEnv* env, jclass, jobject top, jobject bottom, jint top_display, jint bottom_display,
    jstring files, jstring libs, jint frames,
    jint interval, jint warmup_s, jint measure_s, jint wait_ms, jint depthcheck, jint profile,
    jint audio, jint audio_hw,
    jstring image,
    jstring romfs,
    jstring save,
    jstring input,
    jstring fault,
    jint quiet_ms, jint skip, jint counter_on, jint place, jint lever, jint native_res,
    jstring state, jint gyro, jint gyro_sens, jint gyro_invert, jstring apk_romfs,
    jstring source_dir, jstring shared_save, jstring game_romfs, jstring language, jint vulkan,
    jint stop_frame, jint pica_stop_frame) {
  core::end_older_run();
  g_window[0] = ANativeWindow_fromSurface(env, top);
  g_window[1] = ANativeWindow_fromSurface(env, bottom);
  const jstring from[] = {files, libs, image, romfs, save, input, fault, state, apk_romfs,
                          source_dir, shared_save, game_romfs, language};
  constexpr int kStrings = sizeof from / sizeof from[0];
  const char* text[kStrings];
  for (int i = 0; i < kStrings; ++i) text[i] = env->GetStringUTFChars(from[i], nullptr);
  core::Start a = {};
  a.top_display = top_display, a.bottom_display = bottom_display;
  a.files = text[0], a.libs = text[1];
  a.frames = frames, a.interval = interval, a.warmup_s = warmup_s, a.measure_s = measure_s;
  a.wait_ms = wait_ms, a.depthcheck = depthcheck, a.profile = profile;
  a.audio = audio, a.audio_hw = audio_hw;
  a.image = text[2], a.romfs = text[3], a.save = text[4], a.input = text[5], a.fault = text[6];
  a.quiet_ms = quiet_ms, a.skip = skip, a.counter_on = counter_on, a.place = place;
  a.lever = lever, a.native_res = native_res, a.vulkan = vulkan;
  // For native 1: each screen at the size it has on its window (blit.h place): 640x384 and 640x480
  // on the RG DS, 1200x720 and 960x720 on the RG DDS, whose defaults app.cpp takes from them
  // (rg_dds).
  for (int i = 0; i < 2; ++i) {
    if (g_window[i] == nullptr) continue;
    const blit::Place p = blit::place(ANativeWindow_getWidth(g_window[i]),
                                      ANativeWindow_getHeight(g_window[i]), i == 0 ? 400 : 320);
    a.screen_w[i] = p.w, a.screen_h[i] = p.h;
  }
  a.state = text[7];
  a.gyro = gyro, a.gyro_sens = gyro_sens, a.gyro_invert = gyro_invert;
  a.apk_romfs = text[8], a.source_dir = text[9], a.shared_save = text[10];
  a.game_romfs = text[11], a.language = text[12];
  a.stop_frame = stop_frame, a.pica_stop_frame = pica_stop_frame;
  const uint64_t id = core::start(a);
  for (int i = 0; i < kStrings; ++i) env->ReleaseStringUTFChars(from[i], text[i]);
  return jlong(id);
}

// Input.java's R3, on the UI thread: shows or hides the counter of
// new pictures a second; in a measurement run it stays hidden.
extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Input_counter(JNIEnv*, jclass) {
  core::counter();
}

// Item 131: the newest line about a savestate (g_note) once, for Main.java to show a few seconds;
// null when there is none since the last call, or for a run that is not the current one.
extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Main_note(JNIEnv* env, jclass,
                                                                       jlong id) {
  const char* line = core::note(uint64_t(id));
  return line == nullptr ? nullptr : env->NewStringUTF(line);
}

// Whether run `id` is going on (Main.java: a new intent while it is is ignored).
extern "C" JNIEXPORT jboolean JNICALL Java_dev_okarina_app_Main_running(JNIEnv*, jclass,
                                                                          jlong id) {
  return core::running(uint64_t(id)) ? 1 : 0;
}

// Round 118: how run `id` ended, a line for the player (g_end_text); null while it goes on, or
// for a run that is not the current one.
extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Main_ended(JNIEnv* env, jclass,
                                                                        jlong id) {
  const char* line = core::ended(uint64_t(id));
  return line == nullptr ? nullptr : env->NewStringUTF(line);
}

// Whether run `id` ended by the menu's "Quit game" (Main.java closes the app then).
extern "C" JNIEXPORT jboolean JNICALL Java_dev_okarina_app_Main_playerQuit(JNIEnv*, jclass,
                                                                             jlong id) {
  return core::player_quit(uint64_t(id)) ? 1 : 0;
}

// Retire both swapchains before returning to surfaceDestroyed.
extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Main_pause(JNIEnv*, jclass, jlong id) {
  core::pause(uint64_t(id));
}

// Round 107: the activity is back with both surfaces: new windows and window surfaces for them,
// and the run goes on (park()). Surfaces that cannot be made are logged; the run then fails its
// presents by name. The windows are taken on the core's present lock, once it has found the run
// paused (core::resume calls attach there).
namespace {
struct Surfaces {
  JNIEnv* env;
  jobject top, bottom;
};
void attach_windows(void* ctx) {
  const Surfaces& s = *static_cast<const Surfaces*>(ctx);
  g_window[0] = ANativeWindow_fromSurface(s.env, s.top);
  g_window[1] = ANativeWindow_fromSurface(s.env, s.bottom);
}
}  // namespace
extern "C" JNIEXPORT void JNICALL Java_dev_okarina_app_Main_resume(JNIEnv* env, jclass,
                                                                      jlong id, jobject top,
                                                                      jobject bottom) {
  Surfaces s = {env, top, bottom};
  core::resume(uint64_t(id), attach_windows, &s);
}

// The activity ends (round 105, Main.java's onDestroy, on the UI thread): run `id`, if it is still
// the current one, ends ("ended: the activity ended"; finish() ends the guest and the sink) and
// what it left is released (release_run()). Round 107: an older run's number does nothing - a
// newer activity's start() has already ended and released it.
extern "C" JNIEXPORT jstring JNICALL Java_dev_okarina_app_Main_stop(JNIEnv* env, jclass, jlong id) {
  const char* warning = core::stop(uint64_t(id));
  return warning ? env->NewStringUTF(warning) : nullptr;
}
