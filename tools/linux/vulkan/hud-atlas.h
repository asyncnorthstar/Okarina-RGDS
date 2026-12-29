// Display-resolution HUD pages for the Linux player. The host generates
// only the new artwork. The player's game supplies all original texels.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace hud_art {
enum Page : uint8_t {
  None, Actions, Keys, Health, Numbers,
  GearMenu, ItemMenu, MapMenu, DungeonMenu, AreaTitle, BossTitle, Time, MenuTitle,
  FileMenu, HintMenu, OptionMenu, NameMenu, NameMenuPlain, GuideMenu, OcarinaMenu,
  FieldMap, RoomMap, Count
};
constexpr int scale = 4;
// Source bounds of letters baked into a button, relative to its top left.
// Restore the background between the two adjacent rows or columns, or
// clear lettering on a transparent part of the sheet.
enum class Fill { Down, Across, Clear, Glass, Slot, Plaque, Keyboard, Accents };
struct Box {
  int left = 0, top = 0, right = 0, bottom = 0;
  Fill fill = Fill::Down;
};
} // namespace hud_art

#include "hud-keyboard-box.h"

namespace hud_art {
struct Cell {
  int x, y, w, h; // Upright guest texels
  int left, top;  // Placement in the new texture
  unsigned offset;
  int factor = scale;
  Box ink{}, second{};
};
struct Layout {
  int w, h, width, height; // Guest and upload extents
  unsigned first, count;
};
constexpr bool inventory(Page page) {
  return page == GearMenu || page == ItemMenu || page == MapMenu || page == DungeonMenu;
}
constexpr bool minimap(Page page) { return page == FieldMap || page == RoomMap; }
constexpr bool packed(Page page) {
  return page == Actions || page == Keys || page == Health ||
         inventory(page) ||
         (page >= MenuTitle && page <= OcarinaMenu);
}

struct Triangle {
  float uv[3][2];
  float left, right, top, bottom;

  Triangle(const uint8_t *triangle, unsigned stride, int w, int h)
      : left(w), right(0), top(h), bottom(0) {
    for (int j = 0; j < 3; ++j) {
      auto &p = uv[j];
      memcpy(p, triangle + j * stride, sizeof p);
      p[0] *= w;
      p[1] = (1 - p[1]) * h;
      left = std::min(left, p[0]);
      top = std::min(top, p[1]);
      right = std::max(right, p[0]);
      bottom = std::max(bottom, p[1]);
    }
  }
};

// Mixed pages have an unchanged copy in the top left with a one-pixel
// border. The same draw can address both that copy and several HD cells.
// Select once per triangle, so an edge shared by two cells is unambiguous.
inline void remap(const Layout &page, const Cell *cells, uint8_t *vertices, unsigned count,
                  unsigned stride) {
  for (unsigned i = 0; i + 2 < count; i += 3) {
    auto *triangle = vertices + i * stride;
    Triangle t(triangle, stride, page.w, page.h);
    int k = 1, x = 1, y = 1;
    for (unsigned j = page.first; j < page.first + page.count; ++j) {
      const auto &c = cells[j];
      if (t.left >= c.x && t.top >= c.y && t.right <= c.x + c.w && t.bottom <= c.y + c.h) {
        k = c.factor;
        x = c.left - k * c.x;
        y = c.top - k * c.y;
        break;
      }
    }
    for (int j = 0; j < 3; ++j) {
      auto &p = t.uv[j];
      p[0] = (x + k * std::clamp(p[0], 0.f, float(page.w))) / page.width;
      p[1] = 1 - (y + k * std::clamp(p[1], 0.f, float(page.h))) / page.height;
      memcpy(triangle + j * stride, p, sizeof p);
    }
  }
}

// The game bakes some letters into painted and translucent controls.
// Keep the original sampler's straight RGBA interpolation. At 3x each
// guest texel centre falls on an output texel centre, including the
// half-texel transitions at the ends of the control.
inline void overlay(const Layout &p, const Cell &c, const uint32_t *letters,
                    const uint8_t *source, uint8_t *output) {
  auto original = [&](int x, int y) {
    int u = std::clamp(c.x + x, 0, p.w - 1);
    int v = std::clamp(c.y + y, 0, p.h - 1);
    return source + 4 * ((p.h - v - 1) * p.w + u);
  };
  struct Pixel { uint8_t rgba[4]; };
  auto background = [&](int x, int y) {
    const auto *texel = original(x, y);
    for (auto box : {c.ink, c.second}) {
      if (box.fill == Fill::Keyboard || box.fill == Fill::Accents)
        box = keyboard_box(box.fill == Fill::Keyboard, c.y / 166, x, y, texel);
      if (x < box.left || x >= box.right || y < box.top || y >= box.bottom) continue;
      if (box.fill == Fill::Clear) return Pixel{};
      if (box.fill == Fill::Slot || box.fill == Fill::Plaque) {
        // Flat interiors on the US slot numbers and heading plaques.
        // Keep the translucent rounded rim, even beside descenders.
        if (box.fill == Fill::Plaque && texel[3] < 204) break;
        auto *p = box.fill == Fill::Slot ? original(8, 4) : original(box.left - 1, 14);
        return Pixel{p[0], p[1], p[2], p[3]};
      }
      // A and B have opaque black and gold ink on a grey glass disc.
      if (box.fill == Fill::Glass && (texel[3] < 255 || (texel[0] && texel[0] == texel[2])))
        break;
      bool down = box.fill == Fill::Down;
      auto *a = down ? original(x, box.top - 1) : original(box.left - 1, y);
      auto *b = down ? original(x, box.bottom) : original(box.right, y);
      int n = down ? box.bottom - box.top + 1 : box.right - box.left + 1;
      int t = down ? y - box.top + 1 : x - box.left + 1;
      Pixel result;
      for (int k = 0; k < 4; ++k)
        result.rgba[k] = (a[k] * (n - t) + b[k] * t + n / 2) / n;
      return result;
    }
    return Pixel{texel[0], texel[1], texel[2], texel[3]};
  };

  // Reuse two rows, including one texel on either side for the gutter.
  Pixel rows[2][514];
  const int w = 3 * c.w, h = 3 * c.h;
  for (int y = -1; y <= c.h; ++y) {
    auto *next = rows[(y + 1) % 2] + 1;
    auto *prev = rows[y & 1] + 1;
    for (int x = -1; x <= c.w; ++x) next[x] = background(x, y);
    if (y < 0) continue;
    for (int j = 0; j < 3; ++j) {
      const int v = 3 * y - 2 + j;
      if (v < -1) continue;
      auto *dst = output + 4 * ((p.height - c.top - v - 1) * p.width + c.left);
      for (int u = -1; u <= w; ++u) {
        const int x = (u + 2) / 3 - 1, i = (u + 2) % 3;
        auto *d = dst + 4 * u;
        for (int k = 0; k < 4; ++k) {
          int a = (3 - i) * prev[x].rgba[k] + i * prev[x + 1].rgba[k];
          int b = (3 - i) * next[x].rgba[k] + i * next[x + 1].rgba[k];
          d[k] = ((3 - j) * a + j * b + 4) / 9;
        }
        if (u < 0 || u >= w || v < 0 || v >= h) continue;
        uint32_t ink = letters[v * w + u];
        int alpha = ink >> 24;
        if (!alpha) continue;
        int fg = 255 * alpha, bg = (255 - alpha) * d[3];
        for (int k = 0; k < 3; ++k)
          d[k] = (fg * int((ink >> (8 * k)) & 255) + bg * d[k] + (fg + bg) / 2) / (fg + bg);
        d[3] = (fg + bg + 127) / 255;
      }
    }
  }
}

// Source and destination are both in Vulkan row order. Artwork is stored
// top down. Preserve the edge texels of the original clamp-to-edge image.
inline void assemble(const Layout &p, const Cell *cells, const uint32_t *art, const uint8_t *source,
                     uint8_t *output) {
  memset(output, 0, 4 * p.width * p.height);
  auto row = [&](int y) { return output + 4 * (p.height - 1 - y) * p.width; };
  if (source) {
    for (int y = 0; y < p.h + 2; ++y) {
      auto *dst = row(y);
      const auto *src = source + 4 * std::clamp(p.h - y, 0, p.h - 1) * p.w;
      memcpy(dst, src, 4);
      memcpy(dst + 4, src, 4 * p.w);
      memcpy(dst + 4 * (p.w + 1), src + 4 * (p.w - 1), 4);
    }
  }
  for (unsigned j = p.first; j < p.first + p.count; ++j) {
    const auto &c = cells[j];
    if (c.ink.right) {
      if (source) overlay(p, c, art + c.offset, source, output);
      continue;
    }
    const int width = c.w * c.factor;
    for (int y = 0; y < c.h * c.factor; ++y)
      memcpy(row(c.top + y) + 4 * c.left, art + c.offset + width * y, width * 4);
  }
}
} // namespace hud_art
