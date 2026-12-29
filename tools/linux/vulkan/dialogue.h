#pragma once
#include "dialog-atlas.h"
#include "native.h"
#include <memory>
#include <vector>

namespace boss {
void load_dialogue_font(dialogue::Font &font);

struct Dialogue {
  dialogue::Font font;
  dialogue::Atlas atlas;
  struct Page {
    int id;
    uint16_t codes[256];
  };
  std::vector<Page> pages;
  unsigned uploads = 0, passes[2] = {};

  // A page is identified by its complete cell layout and sampler. The game
  // can rewrite an unchanged page at a different guest address.
  int find(const Scene &frame, Texture key, const Page &page) const {
    for (const auto &old : pages) {
      const auto &t = frame.t[old.id];
      key.offset = t.offset;
      if (!memcmp(&key, &t, sizeof t) && !memcmp(page.codes, old.codes, sizeof old.codes))
        return old.id;
    }
    return -1;
  }
};

// Select only a depth-independent suffix. A later draw may cover the HUD,
// so it has to move with it. Never separate a depth test from its producer.
inline bool dialogue_pass(ReplayBuffers &out, const bool *display_layer, int screen,
                          int first, int crop, int guest_width) {
  auto &frame = *out.frame;
  frame.dialogue_first = -1;
  const int w = dialogue_sizes.width[screen], h = dialogue_sizes.height[screen];
  const int cols = PanelUnscaled ? guest_width : PanelWidth(screen);
  const int visible = crop == 1 ? cols / 2 : cols;
  const int rows = PanelHeight(screen);
  if (w <= 0 || h <= 0 || (w == visible && h == rows && crop != 2)) return false;
  for (int i = frame.draws - 1; i >= first; --i) {
    const auto &draw = out.materials[out.slots[i]];
    if (draw.state.depth != scene_format::kAlways || draw.state.write) break;
    if (draw.tex[0] >= 0 && display_layer[draw.tex[0]]) frame.dialogue_first = i;
  }
  if (frame.dialogue_first < 0) return false;
  // The lower screen is a single UI layer. Both attachments start
  // cleared. Draw its background at the same resolution as the HUD,
  // keeping depth together and avoiding an extra full-screen copy.
  if (screen == 1 && !crop) frame.dialogue_first = first;
  frame.dialogue_width = crop == 2 ? cols / 2 : visible;
  const bool reduce = frame.dialogue_width > w || rows > h;
  const bool smooth = dialogue_sizes.smooth && frame.dialogue_width < w && rows < h;
  frame.dialogue_filter = (reduce ? 1 : smooth ? 2 : 0) + (crop == 2 ? 4 : 0);
  for (int i = frame.dialogue_first; i < frame.draws; ++i) {
    auto *vp = frame.viewport[i].rect;
    auto scale = [](int v, int n, int d) { return (v * n + (v < 0 ? -d : d) / 2) / d; };
    int x = scale(vp[0], w, visible), y = scale(vp[1], h, rows);
    vp[2] = scale(vp[0] + vp[2], w, visible) - x;
    vp[3] = scale(vp[1] + vp[3], h, rows) - y;
    vp[0] = x;
    vp[1] = y;
  }
  return true;
}

// On the Plus the lower edge of the upper display is the left edge in
// attachment coordinates. Clip the backdrop to contain every HUD draw.
// A strip divisible by 32 also ends on an integral 2x source column for
// readback (480 / 768). Other ratios use the original full pass.
inline int hud_strip(const Scene &frame, const float *right, int first) {
  if (frame.dialogue_first <= first || frame.dialogue_filter ||
      frame.dialogue_width != 480 || dialogue_sizes.width[0] != 768) return 0;
  int edge = 0;
  for (int i = frame.dialogue_first; i < frame.draws; ++i) {
    const auto *vp = frame.viewport[i].rect;
    float x = vp[0] + vp[2] * right[i];
    if (!(x < 766)) return 0;
    if (x > edge) edge = int(x) + 1;
  }
  // Leave a pixel beyond the conservative bound for viewport rounding.
  int strip = (edge + 1 + 31) & ~31;
  return strip < 768 ? strip : 0;
}
} // namespace boss
