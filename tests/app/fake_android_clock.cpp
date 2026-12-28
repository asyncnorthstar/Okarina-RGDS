#include <string.h>
#include "app_core.h"
#include "app_log.h"
#include "vulkan_window.h"

// Legacy host clock and lifecycle fixtures use the simulated EGL windows.
// Production Android owns its own Vulkan display clock.
namespace platform {
EGLDisplay egl_display() { return eglGetDisplay(EGL_DEFAULT_DISPLAY); }
// SurfaceFlinger takes the swapped buffer itself: nothing after eglSwapBuffers.
bool swap(int, EGLDisplay display, EGLSurface s) { return eglSwapBuffers(display, s) == EGL_TRUE; }
bool has_window(int i) { return android_window(i) != nullptr; }
EGLSurface window_surface(int i, EGLDisplay display, EGLConfig config) {
  return eglCreateWindowSurface(display, config, android_window(i), nullptr);
}
}  // namespace platform

namespace {
using NextId = EGLBoolean (*)(EGLDisplay, EGLSurface, uint64_t*);
using FrameTimes = EGLBoolean (*)(EGLDisplay, EGLSurface, uint64_t, EGLint, const EGLint*,
                                  int64_t*);
using Supported = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint);
using Compositor = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint, const EGLint*, int64_t*);
using PresentationTime = EGLBoolean (*)(EGLDisplay, EGLSurface, int64_t);
// The render thread's, set by display_times() at each run's start.
NextId g_next_id = nullptr;
FrameTimes g_frame_times = nullptr;
Supported g_supported = nullptr;
Compositor g_compositor = nullptr;
PresentationTime g_presentation_time = nullptr;
constexpr EGLint kTimestamps = 0x3430, kCompositeDeadline = 0x3431, kCompositeInterval = 0x3432,
                 kCompositeToPresent = 0x3433;
// platform::Stamp's tokens, in its order.
constexpr EGLint kStampToken[platform::kStamps] = {0x3435, 0x3436, 0x3437, 0x3439, 0x343A, 0x3438};
}  // namespace

namespace platform {
DisplayTimes display_times(const char* egl_ext) {
  g_next_id = nullptr, g_frame_times = nullptr, g_supported = nullptr;
  g_compositor = nullptr, g_presentation_time = nullptr;
  bool usable =
      egl_ext != nullptr && strstr(egl_ext, "EGL_ANDROID_get_frame_timestamps") != nullptr;
  if (usable) {
    g_next_id = reinterpret_cast<NextId>(eglGetProcAddress("eglGetNextFrameIdANDROID"));
    g_frame_times = reinterpret_cast<FrameTimes>(eglGetProcAddress("eglGetFrameTimestampsANDROID"));
    g_supported = reinterpret_cast<Supported>(
        eglGetProcAddress("eglGetFrameTimestampSupportedANDROID"));
    g_compositor = reinterpret_cast<Compositor>(eglGetProcAddress("eglGetCompositorTimingANDROID"));
    usable = g_next_id != nullptr && g_frame_times != nullptr && g_supported != nullptr;
  }
  LOG("display clock: EGL_ANDROID_get_frame_timestamps %s", usable ? "yes" : "no");
  const bool pt = egl_ext != nullptr && strstr(egl_ext, "EGL_ANDROID_presentation_time") != nullptr;
  if (pt)
    g_presentation_time =
        reinterpret_cast<PresentationTime>(eglGetProcAddress("eglPresentationTimeANDROID"));
  return DisplayTimes{usable, g_compositor != nullptr, g_presentation_time != nullptr};
}
bool frame_times_on(EGLDisplay display, EGLSurface s) {
  return eglSurfaceAttrib(display, s, kTimestamps, EGL_TRUE) == EGL_TRUE;
}
bool frame_time_supported(EGLDisplay display, EGLSurface s, Stamp name) {
  return g_supported(display, s, kStampToken[name]) == EGL_TRUE;
}
bool next_frame(EGLDisplay display, EGLSurface s, uint64_t* id) {
  return g_next_id(display, s, id) == EGL_TRUE;
}
bool frame_times(EGLDisplay display, EGLSurface s, uint64_t id, int n, const Stamp* names,
                 int64_t* times) {
  EGLint tokens[kStamps];
  for (int k = 0; k < n; ++k) tokens[k] = kStampToken[names[k]];
  return g_frame_times(display, s, id, n, tokens, times) == EGL_TRUE;
}
// eglGetCompositorTimingSupportedANDROID is not asked; a name the surface does not support makes
// the query fail ("If any error is generated the function will return EGL_FALSE").
bool compositor_timing(EGLDisplay display, EGLSurface s, int64_t v[3]) {
  const EGLint names[3] = {kCompositeDeadline, kCompositeInterval, kCompositeToPresent};
  return g_compositor(display, s, 3, names, v) == EGL_TRUE;
}
bool present_at(EGLDisplay display, EGLSurface s, int64_t t) {
  return g_presentation_time(display, s, t) == EGL_TRUE;
}
}  // namespace platform
