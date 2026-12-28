// Screen placement and Vulkan panel filter selection.
#ifndef APP_JNI_BLIT_H
#define APP_JNI_BLIT_H

namespace blit {

// Where an image of `width` x `height` pixels (a 3DS screen: width x 240 at 1x; at native
// resolution, ROADMAP item 109, the panel's own size) is drawn on a surface of `surface_w` x
// `surface_h`: x, y its corner counted from the surface's bottom left, w x h its
// size.
struct Place {
  int x, y, w, h;
};

// Decision of round 149 (the integrator, PLAN.md section 5's two-display table): each screen at
// the largest size that fits its surface keeping its shape - scale = min(surface_w / width,
// surface_h / 240), no longer capped at 1 - centred. On the RG DS's 640x480 surfaces that is
// exactly the table's 1.6 for the top screen (400x240 -> 640x384, 48 px bars above and below)
// and 2.0 for the bottom one (320x240 -> 640x480, the whole panel). The sizes are computed in
// integers (w = width * surface_h / 240 when the height limits, else h = 240 * surface_w / width,
// each rounded down), so that an exact factor gives the exact size, never one pixel less. An image
// rendered at the panel's size (640x384, 640x480) gets the same place at scale 1: 1:1.
inline Place place(int surface_w, int surface_h, int width, int height = 240) {
  Place p;
  if (surface_w <= 0 || surface_h <= 0 || width <= 0 || height <= 0) return {0, 0, 0, 0};
  if (long(surface_w) * height >= long(surface_h) * width) {  // the height limits (or both)
    p.h = surface_h, p.w = int(long(width) * surface_h / height);
  } else {  // the width limits
    p.w = surface_w, p.h = int(long(height) * surface_w / width);
  }
  p.x = (surface_w - p.w) / 2, p.y = (surface_h - p.h) / 2;
  return p;
}

// ROADMAP item 111 (b), docs/spikes/S23-full-panel-top.md: with the guest's panel lever (bit 3 of
// --ei lever) the game draws the top screen with a view 1.25 times taller, squashed into its
// 400x240; the top is then drawn on the whole surface, stretched by each axis on its own (x 1.6,
// y 2.0 on the RG DS's 640x480 at 1x), which gives the scene back its shape and leaves no bars.
// The pixel rule below holds for each axis on its own. A surface of no size gets no place.
inline Place fill(int surface_w, int surface_h) {
  if (surface_w <= 0 || surface_h <= 0) return {0, 0, 0, 0};
  return {0, 0, surface_w, surface_h};
}

// Whether an image of `width` x `height` drawn at `p` is reduced (filter): larger
// than its place along either axis.
inline bool reduces(const Place& p, int width, int height) { return width > p.w || height > p.h; }
// Whether it is smoothed when asked for (filter 2): smaller than its place along
// both axes.
inline bool smooths(const Place& p, int width, int height) { return width < p.w && height < p.h; }
// filter for an image of `width` x `height` drawn at `p`: `twice` the app runs
// --ei native 2 (the only setting that reduces), `smooth` the app was asked to smooth upscales.
inline int filter(const Place& p, int width, int height, bool twice, bool smooth) {
  if (twice && reduces(p, width, height)) return 1;
  return smooth && smooths(p, width, height) ? 2 : 0;
}
}  // namespace blit

#endif  // APP_JNI_BLIT_H
