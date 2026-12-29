// Build the Linux player's original vector artwork on the host. This
// generator uses no cartridge inputs. Cairo is never linked on the device.
#include "hud-atlas.h"
#include "hud-cairo.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace hud_art {
static std::vector<uint32_t> ink;
static std::vector<Cell> sprites[Count];

[[noreturn]] static void fail(const char *why) {
  fprintf(stderr, "hud-art: %s\n", why);
  exit(1);
}

// Render at twice the texture density. Average in premultiplied space
// before converting Cairo ARGB32 into the straight RGBA used by Vulkan.
template <class F> void cell(Page page, int x, int y, int w, int h, F draw, int bleed = 0) {
  constexpr int aa = 2, factor = aa * scale;
  const int width = w * factor, height = h * factor;
  std::vector<uint32_t> pixels(width * height);
  auto *surface = cairo_image_surface_create_for_data(
      reinterpret_cast<unsigned char *>(pixels.data()), 0, width, height, width * 4);
  auto *c = cairo_create(surface);
  cairo_scale(c, factor, factor);
  cairo_set_line_join(c, 1);
  cairo_set_line_cap(c, 1);
  draw(c);
  if (cairo_status(c))
    fail("cannot draw cell");
  cairo_surface_flush(surface);
  cairo_destroy(c);
  cairo_surface_destroy(surface);
  sprites[page].push_back({x, y, w, h, 0, 0, unsigned(ink.size())});
  for (int j = 0; j < height; j += aa)
    for (int i = 0; i < width; i += aa) {
      unsigned sum[4] = {};
      for (int u = 0; u < aa; ++u)
        for (int v = 0; v < aa; ++v) {
          auto word = pixels[(j + u) * width + i + v];
          for (int k = 0; k < 4; ++k)
            sum[k] += word >> (k * 8) & 255;
        }
      uint32_t colour = (sum[3] + aa * aa / 2) / (aa * aa) << 24;
      for (int k = 0; k < 3; ++k) {
        unsigned value = sum[3] ? std::min(255u, (sum[2 - k] * 255 + sum[3] / 2) / sum[3]) : bleed;
        colour |= value << (8 * k);
      }
      ink.push_back(colour);
    }
}

// The numbers fill a whole replacement page. For mixed sheets pack the
// patches below the source copy, with transparent gutters for filtering.
static void pack(Page page, Layout &p) {
  auto &list = sprites[page];
  p.count = list.size();
  if (!packed(page)) {
    p.width = p.w * scale;
    p.height = p.h * scale;
    for (auto &c : list) {
      c.left = c.x * scale;
      c.top = c.y * scale;
    }
    return;
  }
  std::stable_sort(list.begin(), list.end(), [](auto &a, auto &b) { return a.h > b.h; });
  p.width = page == Actions ? 528 : std::max(256, p.w + 16);
  int x = 1, y = p.h + 3, height = 0;
  for (auto &c : list) {
    if (x + c.w * scale >= p.width) {
      x = 1;
      y += height + 2;
      height = 0;
    }
    c.left = x;
    c.top = y;
    x += scale * c.w + 2;
    height = std::max(height, scale * c.h);
  }
  p.height = (y + height + 16) & ~15;
  // The B-button sword in the Hyrule Field capture comes from the health
  // sheet. Reserve space after the artwork without baking in game pixels.
  if (page == Health) {
    list.push_back({128, 160, 26, 27, 1, p.height + 2, from_source});
    p.height = (list.back().top + list.back().h * scale + 16) & ~15;
    ++p.count;
  }
}
} // namespace hud_art

#include "hud-buttons.h"
#include "hud-vitals.h"

int main() {
  using namespace hud_art;
  buttons();
  vitals();
  Layout sheets[Count] = {{},
                          {128, 128, 0, 0, 0, 0},
                          {256, 256, 0, 0, 0, 0},
                          {128, 128, 0, 0, 0, 0},
                          {512, 256, 0, 0, 0, 0},
                          {512, 512, 0, 0, 0, 0},
                          {256, 128, 0, 0, 0, 0}};
  puts("static constexpr Layout pages[Count] = {");
  unsigned first = 0;
  for (int i = 0; i < Count; ++i) {
    auto &p = sheets[i];
    pack(Page(i), p);
    for (const auto &c : sprites[i]) {
      if (c.x < 0 || c.y < 0 || c.x + c.w > p.w || c.y + c.h > p.h || c.left < 0 || c.top < 0 ||
          c.left + c.w * scale > p.width || c.top + c.h * scale > p.height ||
          (c.offset != from_source && c.offset + c.w * c.h * scale * scale > ink.size()))
        fail("cell outside atlas");
    }
    p.first = first;
    first += p.count;
    printf("  {%d,%d,%d,%d,%u,%u},\n", p.w, p.h, p.width, p.height, p.first, p.count);
  }
  puts("};\nstatic constexpr Cell cells[] = {");
  for (auto &sheet : sprites)
    for (auto &c : sheet)
      printf("  {%d,%d,%d,%d,%d,%d,%u},\n", c.x, c.y, c.w, c.h, c.left, c.top, c.offset);
  puts("};\nstatic const uint32_t art[] = {");
  for (size_t i = 0; i < ink.size(); ++i) {
    if (i % 12 == 0)
      putchar('\n');
    if (ink[i])
      printf("0x%x,", ink[i]);
    else
      printf("0,");
  }
  puts("\n};");
  return fflush(stdout) != 0;
}
