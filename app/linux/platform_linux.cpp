// okarina-linux's platform functions (platform_linux.h): the windows, the presents and the
// display's clock on KMS.
#include "platform_linux.h"
#include "vulkan_kms.h"

#ifndef OKARINA_VK_DISPLAY
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "app_core.h"
#include "app_log.h"
#include "ledger.h"

static_assert(kms::Screens::kPending == platform::kStampPending &&
                  kms::Screens::kNotShown == platform::kStampInvalid,
              "the screens' frame times are app_core.h's");

namespace {
kms::Screens g_screens;
// The windows the core may make surfaces on: both, from the start of the run until a pause
// releases them (core::pause, release_window) and again from its resume (attach).
bool g_window[2] = {false, false};
// The reference renderer identifies a panel by its window surface.
platform::ClockSurface g_surface[2] = {};
// The display clock is used (display_times: the device's event times are CLOCK_MONOTONIC).
bool g_clock = false;

int panel_of(platform::ClockSurface s) {
  if (s == nullptr) return -1;
  for (int i = 0; i < 2; ++i)
    if (g_window[i] && s == &g_window[i]) return i;
  return s == g_surface[0] ? 0 : s == g_surface[1] ? 1 : -1;
}
}  // namespace

namespace linux_platform {
void open(const kms::Ops& ops, const kms::Panel panels[2], int flip) {
  g_screens.open(ops, panels, flip);
  g_screens.set_ledger(&ledger::render());
  g_window[0] = g_window[1] = true;
  g_surface[0] = g_surface[1] = nullptr;
  g_clock = false;
}
void attach(void*) { g_window[0] = g_window[1] = true; }
kms::Screens& screens() { return g_screens; }
}  // namespace linux_platform

bool vulkan_kms_threaded() { return g_screens.threaded(); }
void* vulkan_kms_clock(int i) {
  return i >= 0 && i < 2 && g_window[i] ? &g_window[i] : nullptr;
}
bool vulkan_kms_size(int i, uint32_t* w, uint32_t* h) {
  if (!vulkan_kms_clock(i) || !w || !h) return false;
  const auto& p = g_screens.panel(i);
  *w = p.width;
  *h = p.height;
  return *w && *h;
}
bool vulkan_kms_register(int i, int slot, int fd, uint32_t pitch, uint32_t offset, bool bgra) {
  return vulkan_kms_clock(i) && g_screens.register_image(i, slot, fd, pitch, offset, bgra);
}
int vulkan_kms_acquire(int i) {
  return vulkan_kms_clock(i) ? g_screens.acquire(i) : -1;
}
bool vulkan_kms_present(int i, int slot, int sync_fd) {
  return g_screens.present_image(i, slot, sync_fd);
}
void vulkan_kms_release(int i) {
  if (vulkan_kms_clock(i)) g_screens.release(i);
}

namespace platform {
bool has_window(int i) { return g_window[i]; }
#ifndef OKARINA_VK_DISPLAY
// The panel's GBM surface in the config's format: for EGL_PLATFORM_GBM_KHR "the
// EGL_NATIVE_VISUAL_ID attribute is a GBM color format", and a surface whose format differs from
// it fails (`docs/reference/EGL_KHR_platform_gbm - Khronos.txt`).
EGLSurface window_surface(int i, EGLDisplay display, EGLConfig config) {
  EGLint visual = 0;
  if (!eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &visual)) return EGL_NO_SURFACE;
  void* s = g_screens.surface(i, uint32_t(visual));
  if (s == nullptr) return EGL_NO_SURFACE;
  g_surface[i] = eglCreatePlatformWindowSurface(display, config, s, nullptr);
  return g_surface[i];
}
#endif
void release_window(int i) {
  g_screens.release(i);
  g_window[i] = false;
  g_surface[i] = nullptr;
}
#ifndef OKARINA_VK_DISPLAY
bool swap(int i, EGLDisplay display, EGLSurface s) {
  bool swapped;
  {
    ledger::Scope scope(&ledger::render(), ledger::kEgl);
    swapped = eglSwapBuffers(display, s) == EGL_TRUE;
  }
  return swapped && g_screens.present(i);
}

#endif
// The display's clock on KMS (kms.h "The display clock"): each picture's present time is its page
// flip's event time; the compositor's timing is the panel's own - its last flip event, the mode's
// frame duration and blanking - and a queued picture's flip is held until its time. There is no
// compositor and no time of the GPU's completion here: those times are not supported, and the
// core's MEASURE gpu done and compositor lines name them as missing.
DisplayTimes display_times(const char*) {
  const int m = g_screens.monotonic();
  g_clock = m == 1;
  if (!g_clock) {
    LOG("display clock: refused: the DRM device's event times are not CLOCK_MONOTONIC "
        "(DRM_CAP_TIMESTAMP_MONOTONIC %s): presents shown as soon as they are ready, unmeasured",
        m == 0 ? "0, CLOCK_REALTIME" : strerror(-m));
    return DisplayTimes{false, false, false};
  }
  LOG("display clock: Linux KMS page-flip events (DRM_CAP_TIMESTAMP_MONOTONIC 1): present times "
      "yes; refresh and vblank from the panels' modes; queued by holding the flip; GPU completion "
      "and compositor times not available (no compositor, no fence times)");
  return DisplayTimes{true, true, true};
}
bool frame_times_on(ClockDisplay, ClockSurface s) { return g_clock && panel_of(s) >= 0; }
bool frame_time_supported(ClockDisplay, ClockSurface s, Stamp name) {
  return g_clock && panel_of(s) >= 0 && name == kDisplayPresentTime;
}
bool next_frame(ClockDisplay, ClockSurface s, uint64_t* id) {
  const int i = panel_of(s);
  if (!g_clock || i < 0) return false;
  *id = g_screens.next_frame(i);
  return true;
}
bool frame_times(ClockDisplay, ClockSurface s, uint64_t id, int n, const Stamp* names,
                 int64_t* times) {
  const int i = panel_of(s);
  if (!g_clock || i < 0) return false;
  for (int k = 0; k < n; ++k)
    if (names[k] != kDisplayPresentTime || !g_screens.shown_time(i, id, &times[k])) return false;
  return true;
}
bool compositor_timing(ClockDisplay, ClockSurface s, int64_t v[3]) {
  const int i = panel_of(s);
  return g_clock && i >= 0 && g_screens.timing(i, v);
}
bool present_at(ClockDisplay, ClockSurface s, int64_t t) {
  const int i = panel_of(s);
  return g_clock && i >= 0 && g_screens.present_at(i, t);
}
// --- The in-game menu's battery (app_core.h), from sysfs -------------------------------------
// The RG DS Plus under BananaOS 0.7.0 (read on the device, 2026-12-14): the battery is
// /sys/class/power_supply/battery (type "Battery", capacity 0..100).
namespace {
bool read_int(const char* path, int* v) {
  FILE* f = fopen(path, "r");
  if (f == nullptr) return false;
  const bool ok = fscanf(f, "%d", v) == 1;
  fclose(f);
  return ok;
}
// Calls f(dir) for each entry of `base` that is not hidden.
template <class F>
void each_entry(const char* base, F f) {
  DIR* d = opendir(base);
  if (d == nullptr) return;
  while (const struct dirent* e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    char dir[512];
    snprintf(dir, sizeof dir, "%s/%s", base, e->d_name);
    f(dir);
  }
  closedir(d);
}
}  // namespace

int battery() {
  int percent = -1;
  each_entry("/sys/class/power_supply", [&](const char* dir) {
    char path[600], type[32] = "";
    snprintf(path, sizeof path, "%s/type", dir);
    if (FILE* f = fopen(path, "r")) {
      if (fgets(type, sizeof type, f) == nullptr) type[0] = '\0';
      fclose(f);
    }
    int v = 0;
    snprintf(path, sizeof path, "%s/capacity", dir);
    if (percent < 0 && strncmp(type, "Battery", 7) == 0 && read_int(path, &v) && v >= 0 && v <= 100)
      percent = v;
  });
  return percent;
}

bool chooses_size() { return true; }

}  // namespace platform
