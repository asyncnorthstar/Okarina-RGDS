// Display cells for the verified US Rev 1 Items sheet. The original
// occupies the upper left so unlabeled regions in the same draw still work.
#pragma once
#include "hud-atlas.h"
#include <array>
#include <bitset>
#include <cassert>

namespace hud_art {
constexpr int item_sheet = 512;
constexpr int item_side = 42;
constexpr int item_columns = 12;
constexpr int item_pitch = item_side * scale + 2;
constexpr int item_border = item_sheet + 2;
constexpr int item_count = 112;
using ItemSet = std::bitset<124>;

// The sheet has a gap between the fishing rod and the first medallion.
// Ignore the blank cells, the question marks below the grid and UVs for
// empty button assignments. The latter extend past the bottom edge.
inline int item_slot(const Triangle &t) {
  if (!(t.left >= 0 && t.top >= 0 && t.left < t.right && t.top < t.bottom &&
        t.right <= item_columns * item_side && t.bottom <= item_sheet))
    return -1;
  int x = int(t.left) / item_side, y = int(t.top) / item_side;
  if (t.right > (x + 1) * item_side || t.bottom > (y + 1) * item_side) return -1;
  int slot = y * item_columns + x;
  return slot < 90 || (slot >= 102 && slot < 124) ? slot : -1;
}

inline ItemSet used_items(const uint8_t *uv, unsigned count, unsigned stride) {
  ItemSet used;
  for (unsigned i = 0; i + 2 < count; i += 3) {
    int slot = item_slot(Triangle(uv + i * stride, stride, item_sheet, item_sheet));
    if (slot >= 0) used.set(slot);
  }
  return used;
}

struct ItemPage {
  int source, image;
  Layout layout;
  ItemSet present;
  std::array<Cell, item_count> cells{};

  // Allow the whole draw to bind one image. At least one row of five
  // cells below the original, plus two columns in the space beside it.
  // Larger lists use eleven columns, enough for all slots in a square.
  explicit ItemPage(int src, unsigned needed) : source(src), image(-1) {
    int columns = needed <= 11 ? 5 : 11;
    int rows = std::max(4, (int(needed) + 9 + columns - 1) / columns);
    auto extent = [](int n) { return (item_border + (n - 3) * item_pitch + 15) & ~15; };
    layout = {item_sheet, item_sheet, extent(columns), extent(rows), 0, 0};
  }

  unsigned capacity() const {
    return (layout.width / item_pitch) * (layout.height / item_pitch) - 9;
  }

  // Slot placement is permanent until texture eviction. Appending another
  // cell cannot move the UVs of meshes that already reference this page.
  const Cell &append(int slot) {
    assert(!present[slot] && layout.count < capacity() && layout.count < cells.size());
    const int columns = layout.width / item_pitch;
    const int i = int(layout.count++);
    const int below = columns * (layout.height / item_pitch - 3);
    int left, top;
    if (i < below) {
      left = i % columns * item_pitch;
      top = item_border + i / columns * item_pitch;
    } else {
      left = item_border + (i - below) % (columns - 3) * item_pitch;
      top = (i - below) / (columns - 3) * item_pitch;
    }
    present.set(slot);
    cells[i] = {slot % item_columns * item_side, slot / item_columns * item_side,
                item_side, item_side, left + 1, top + 1, from_source};
    return cells[i];
  }
};
} // namespace hud_art
