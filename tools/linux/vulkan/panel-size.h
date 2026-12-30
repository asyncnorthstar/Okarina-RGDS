#pragma once
// Attachments are in guest orientation. Configure once before Vulkan startup.
#ifdef __cplusplus
extern "C" {
#endif
#ifdef __ANDROID__
const char *play_option(const char *name);
#else
#define play_option getenv
#endif
// Only the player boot path calls into the app core.
int play_cancelled(void);

#ifdef PLUS_VULKAN
typedef struct {
  int width[2], height[2];
  int unscaled;
} PanelSizes;
#define DEFAULT_PANEL_SIZES {{480, 480}, {800, 640}, 0}
extern PanelSizes panel_sizes;
#ifdef LIVE_CATALOG
typedef struct {
  int width[2], height[2];
  int smooth;
} DialogueSizes;
extern DialogueSizes dialogue_sizes;
#endif
#define PanelWidth(i) (panel_sizes.width[i])
#define PanelHeight(i) (panel_sizes.height[i])
#define PanelUnscaled (panel_sizes.unscaled)
#else
#define PanelWidth(i) 480
#define PanelHeight(i) ((i) ? 640 : 800)
#define PanelUnscaled 0
#endif
#ifdef __cplusplus
}
namespace boss {
// A 480-column target scaled equally along both axes retains the
// guest's two samples per displayed pixel (including unscaled 1x).
inline bool panel_halves(int i, int width, int height) {
  return width * (i ? 320 : 400) == height * 480;
}
inline bool panel_halves(int i) {
  return panel_halves(i, PanelWidth(i), PanelHeight(i));
}

inline void panel_viewport(int vp[4], int i, int width, int x, int y, int w, int h) {
  int cols = PanelUnscaled ? width : PanelWidth(i), rows = i ? 320 : 400;
  if (cols == 480 && PanelHeight(i) == rows * 2) {
    int k = width == 240 ? 2 : 1;
    vp[0] = x * k;
    vp[1] = y * 2;
    vp[2] = w * k;
    vp[3] = h * 2;
    return;
  }
  // Round the endpoints, as in targets::scaled. Adjacent draws share an edge.
  auto scale = [](int v, int n, int d) { return (v * n + (v < 0 ? -d : d) / 2) / d; };
  vp[0] = scale(x, cols, width);
  vp[1] = scale(y, PanelHeight(i), rows);
  vp[2] = scale(x + w, cols, width) - vp[0];
  vp[3] = scale(y + h, PanelHeight(i), rows) - vp[1];
}
#ifdef PLUS_VULKAN
inline PanelSizes panel_layout(int native, const int w[2], const int h[2]) {
  PanelSizes sizes = DEFAULT_PANEL_SIZES;
  if (native == 1) {
    for (int i = 0; i < 2; ++i) {
      bool given = w[i] > 0 && h[i] > 0;
      sizes.width[i] = given ? h[i] : (i ? 480 : 384);
      sizes.height[i] = given ? w[i] : 640;
    }
  } else if (native != 2 && native >= 0) {
    // At 1x keep all 480 columns for guest supersampling. A narrow
    // framebuffer uses the first 240 columns of the same allocation.
    sizes = {{480, 480}, {400, 320}, 1};
  }
  return sizes;
}
inline void configure_panels(int native, const int w[2], const int h[2]) {
  panel_sizes = panel_layout(native, w, h);
#ifdef LIVE_CATALOG
  for (int i = 0; i < 2; ++i) {
    dialogue_sizes.width[i] = h[i];
    dialogue_sizes.height[i] = w[i];
  }
#endif
}
#endif
} // namespace boss
#endif
