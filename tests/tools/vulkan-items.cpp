// Synthetic inputs only. The renderer must keep the original atlas available
// for triangles that do not address one of the recognized item rectangles.
#include "hud-filter.h"
#include "hud-items.h"
#include <cassert>
#include <cmath>

using namespace hud_art;
struct UV {
  float u, v;
  int guard = 7;

  UV(int x, int y) : u(float(x) / item_sheet), v(1 - float(y) / item_sheet) {}
};

static void placement(unsigned count) {
  ItemPage page(0, count);
  assert(page.capacity() >= count);
  for (int slot = 0; slot < 124 && page.layout.count < count; ++slot) {
    if (slot >= 90 && slot < 102) continue;
    const auto &c = page.append(slot);
    assert(c.left >= 1 && c.top >= 1);
    assert(c.left + c.w * scale < page.layout.width && c.top + c.h * scale < page.layout.height);
    assert(c.left > item_border || c.top > item_border);
    for (unsigned j = 0; j + 1 < page.layout.count; ++j) {
      auto &b = page.cells[j];
      assert(std::abs(c.left - b.left) >= item_pitch || std::abs(c.top - b.top) >= item_pitch);
    }
  }
  assert(page.present.count() == count);
  for (unsigned i = 0; i < count; ++i) {
    const auto &c = page.cells[i];
    UV uv[] = {{c.x, c.y}, {c.x + c.w, c.y}, {c.x, c.y + c.h}};
    remap(page.layout, page.cells.data(), reinterpret_cast<uint8_t *>(uv), 3, sizeof(UV));
    assert(uv[0].u == float(c.left) / page.layout.width);
    assert(uv[1].u == float(c.left + c.w * scale) / page.layout.width);
    assert(uv[2].v == 1 - float(c.top + c.h * scale) / page.layout.height);
    for (auto v : uv) assert(v.guard == 7);
  }
}

static void selection() {
  ItemSet all;
  for (int i = 0; i < 144; ++i) {
    int x = i % 12 * 42, y = i / 12 * 42;
    UV uv[] = {{x, y}, {x + 42, y}, {x, y + 42}, {x + 42, y}, {x, y + 42}, {x + 42, y + 42}};
    auto used = used_items(reinterpret_cast<uint8_t *>(uv), 6, sizeof(UV));
    if (i < 90 || (i >= 102 && i <= 123))
      assert(used.count() == 1 && used[i]);
    else
      assert(used.none());
    all |= used;
  }
  assert(all.count() == 112 && all[3]);
  UV mixed[] = {{127, 2}, {167, 2}, {167, 40},  // Clipped bow.
                {125, 0}, {168, 0}, {168, 42},  // Spans two cells.
                {126, 0}, {126, 0}, {126, 42},  // Edge only.
                {126, 840}, {168, 840}, {168, 882}};
  auto *data = reinterpret_cast<uint8_t *>(mixed);
  auto used = used_items(data, 12, sizeof(UV));
  assert(used.count() == 1 && used[3]);
  ItemPage page(0, 1);
  page.append(3);
  remap(page.layout, page.cells.data(), data, 12, sizeof(UV));
  assert(mixed[0].u == 5.f / page.layout.width && mixed[3].u == 126.f / page.layout.width);
  assert(mixed[6].u == 127.f / page.layout.width);
  assert(mixed[9].v == 1 - 513.f / page.layout.height);
}

static void filter() {
  // Vulkan stores the bottom row first. The cell sits between opaque
  // neighbours, has an invisible green texel and a translucent red texel.
  uint8_t src[4][4][4] = {};
  for (auto &row : src)
    for (auto &p : row) p[2] = p[3] = 255;
  for (int y : {1, 2}) {
    auto &left = src[y][1], &right = src[y][2];
    left[0] = 201;
    left[2] = 0;
    left[3] = y == 1 ? 128 : 255;
    right[1] = 255;
    right[2] = right[3] = 0;
  }
  uint8_t out[8][9][4] = {};
  soft_filter(&src[0][0][0], 4, 4, 1, 1, 2, 2, &out[0][0][0], sizeof out[0]);
  for (auto &row : out) {
    assert(row[8][0] == 0 && row[8][3] == 0);
    for (int i = 0; i < 8; ++i) {
      assert(!row[i][1] && !row[i][2]);
      if (row[i][3]) assert(row[i][0] == 201);
    }
    assert(row[0][3] > row[3][3] && row[3][3] > row[4][3] && row[4][3] > row[7][3]);
  }
  // Alpha across the diagonal edge with the soft preview settings on
  // this fixture. Allow one level for differences in floating-point math.
  constexpr int expected[][8] = {{140, 128, 111, 84, 45, 15, 3, 1},
                                 {234, 227, 203, 148, 71, 19, 4, 1}};
  for (int j : {0, 1})
    for (int i = 0; i < 8; ++i)
      assert(std::abs(out[j * 7][i][3] - expected[j][i]) <= 1);
}

int main() {
  selection();
  for (unsigned count : {1, 11, 12, 35, 36, 112}) placement(count);
  filter();
}
