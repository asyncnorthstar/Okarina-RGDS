// Display-resolution HUD pages for the Linux player. The host generates
// only the new artwork. Original texels come from the game at upload time.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace hud_art {
enum Page : uint8_t { None, Field, Actions, Keys, Health, Items, Numbers, Count };
struct Cell {
  int x, y, w, h; // Upright guest texels
  int left, top;  // Placement in the new texture
  unsigned offset;
};
struct Layout {
  int w, h, width, height; // Guest and upload extents
  unsigned first, count;
};
constexpr int scale = 4;
constexpr unsigned from_source = ~0u;
constexpr bool packed(Page page) {
  return page == Actions || page == Keys || page == Health || page == Items;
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
      if (c.offset == from_source && (t.left >= t.right || t.top >= t.bottom)) continue;
      if (t.left >= c.x && t.top >= c.y && t.right <= c.x + c.w && t.bottom <= c.y + c.h) {
        k = scale;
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
    if (c.offset == from_source) continue;
    for (int y = 0; y < c.h * scale; ++y)
      memcpy(row(c.top + y) + 4 * c.left, art + c.offset + c.w * scale * y, c.w * scale * 4);
  }
}
} // namespace hud_art
