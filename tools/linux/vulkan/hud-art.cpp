// Build the Linux player's vector HUD artwork on the host. This
// generator uses no cartridge inputs. Cairo is never linked on the device.
#include "hud-title.h"
#include "hud-time.h"
#include "hud-cairo.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>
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
template <int density = scale, class F, class Output>
void rasterize(int w, int h, F draw, Output emit) {
  constexpr int aa = 2, factor = aa * density;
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
        unsigned value = sum[3] ? std::min(255u, (sum[2 - k] * 255 + sum[3] / 2) / sum[3]) : 0;
        colour |= value << (8 * k);
      }
      emit(colour);
    }
}

template <int density = scale, class F>
void cell(Page page, int x, int y, int w, int h, F draw) {
  sprites[page].push_back({x, y, w, h, 0, 0, unsigned(ink.size()), density});
  rasterize<density>(w, h, draw, [](uint32_t colour) { ink.push_back(colour); });
}

// A mixed cell contains original artwork with one or two inset labels.
// Use an odd factor so its background retains the original sample grid.
template <class F>
static void over(Page page, int x, int y, int w, int h, Box old_ink, F draw, Box second = {}) {
  cell<3>(page, x, y, w, h, draw);
  auto &key = sprites[page].back();
  if (page == NameMenu && old_ink.fill == Fill::Keyboard) old_ink.fill = Fill::Accents;
  key.ink = old_ink;
  key.second = second;
}

// Reserve a one-pixel gutter around the original and every patch.
// Try aligned widths and fit each label against an existing edge.
// The name-entry layouts leave space above the third keyboard that
// the smaller controls must be able to occupy.
static void pack_dense(std::vector<Cell> &list, Layout &p) {
  int min_width = p.w + 2;
  for (const auto &c : list)
    min_width = std::max(min_width, c.w * c.factor + 2);
  auto trial = list;
  struct Rect { int left, top, right, bottom; };
  for (int width = (min_width + 15) & ~15; width <= 2048; width += 16) {
    std::vector<Rect> used{{0, 0, p.w + 2, p.h + 2}};
    int height = p.h + 2;
    for (auto &c : trial) {
      const int w = c.w * c.factor + 2, h = c.h * c.factor + 2;
      int left = 0, top = std::numeric_limits<int>::max();
      auto fit = [&](int x) {
        if (x + w > width) return;
        int y = 0;
        for (const auto &r : used)
          if (x < r.right && x + w > r.left && y < r.bottom && y + h > r.top)
            y = r.bottom;
        if (y < top) {
          left = x;
          top = y;
        }
      };
      fit(width - w);
      fit(0);
      for (const auto &r : used) fit(r.right);
      c.left = left + 1;
      c.top = top + 1;
      auto pos = std::upper_bound(used.begin(), used.end(), top,
                                  [](int y, const Rect &r) { return y < r.top; });
      used.insert(pos, {left, top, left + w, top + h});
      height = std::max(height, top + h);
    }
    height = (height + 15) & ~15;
    if (height <= 2048 && (!p.width || width * height < p.width * p.height)) {
      p.width = width;
      p.height = height;
      list = trial;
    }
  }
  if (!p.width || 4 * p.width * p.height > (8 << 20))
    fail("packed page exceeds the upload limit");
}

// Keep the upper screen's existing row layout and normalized UVs.
static void pack(Page page, Layout &p) {
  auto &list = sprites[page];
  p.count = list.size();
  if (!packed(page)) {
    const int density = page == Time ? time_scale : scale;
    p.width = p.w * density;
    p.height = p.h * density;
    for (auto &c : list) {
      c.left = c.x * density;
      c.top = c.y * density;
    }
    return;
  }
  std::stable_sort(list.begin(), list.end(), [](auto &a, auto &b) { return a.h > b.h; });
  pack_dense(list, p);
}
} // namespace hud_art

#include "hud-buttons.h"
#include "hud-vitals.h"
#include "hud-serif.h"
#include "hud-menu.h"
#include "hud-ocarina.h"
#include "hud-extra.h"
#include "hud-prompts.h"
#include "hud-keyboard.h"

int main() {
  using namespace hud_art;
  buttons();
  map_arrows();
  numbers();
  controls();
  menu::draw();
  ocarina::draw();
  extra_labels();
  prompts();
  keyboard();
  Layout sheets[Count] = {{},
                          {256, 256, 0, 0, 0, 0}, // Actions
                          {128, 128, 0, 0, 0, 0}, // Keys
                          {512, 256, 0, 0, 0, 0}, // Health
                          {256, 128, 0, 0, 0, 0}, // Numbers
                          {512, 256, 0, 0, 0, 0}, // GearMenu
                          {256, 256, 0, 0, 0, 0}, // ItemMenu
                          {512, 256, 0, 0, 0, 0}, // MapMenu
                          {512, 256, 0, 0, 0, 0}, // DungeonMenu
                          {256, 32, 0, 0, 0, 0}, // AreaTitle
                          {256, 64, 0, 0, 0, 0}, // BossTitle
                          {256, 256, 0, 0, 0, 0}, // Time
                          {256, 256, 0, 0, 0, 0}, // MenuTitle
                          {512, 256, 0, 0, 0, 0}, // FileMenu
                          {512, 128, 0, 0, 0, 0}, // HintMenu
                          {256, 256, 0, 0, 0, 0}, // OptionMenu
                          {512, 512, 0, 0, 0, 0}, // NameMenu
                          {512, 512, 0, 0, 0, 0}, // NameMenuPlain
                          {512, 256, 0, 0, 0, 0}, // GuideMenu
                          {512, 256, 0, 0, 0, 0}, // OcarinaMenu
                          {128, 128, 0, 0, 0, 0}, // FieldMap
                          {128, 128, 0, 0, 0, 0}}; // RoomMap
  puts("static constexpr Layout pages[Count] = {");
  unsigned first = 0;
  for (int i = 0; i < Count; ++i) {
    auto &p = sheets[i];
    pack(Page(i), p);
    for (const auto &c : sprites[i]) {
      if (c.x < 0 || c.y < 0 || c.x + c.w > p.w || c.y + c.h > p.h || c.left < 0 || c.top < 0 ||
          c.left + c.w * c.factor > p.width || c.top + c.h * c.factor > p.height ||
          c.offset + c.w * c.h * c.factor * c.factor > ink.size())
        fail("cell outside atlas");
      for (auto box : {c.ink, c.second}) {
        if (!box.right) continue;
        if (c.factor != 3 || c.w > 512 || box.left < 0 || box.top < 0 || box.right > c.w ||
            box.bottom > c.h || box.left >= box.right || box.top >= box.bottom)
          fail("invalid lettering bounds");
      }
    }
    p.first = first;
    first += p.count;
    printf("  {%d,%d,%d,%d,%u,%u},\n", p.w, p.h, p.width, p.height, p.first, p.count);
  }
  puts("};\nstatic constexpr Cell cells[] = {");
  for (auto &sheet : sprites)
    for (auto &c : sheet) {
      printf("  {%d,%d,%d,%d,%d,%d,%u,%d", c.x, c.y, c.w, c.h, c.left, c.top, c.offset, c.factor);
      for (auto b : {c.ink, c.second})
        if (b.right)
          printf(",{%d,%d,%d,%d,Fill(%d)}", b.left, b.top, b.right, b.bottom, int(b.fill));
      puts("},");
    }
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
  serif::write_titles();
  return fflush(stdout) != 0;
}
