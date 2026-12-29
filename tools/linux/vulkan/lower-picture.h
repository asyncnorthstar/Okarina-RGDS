// Identify consecutive fully cleared lower passes without reading GPU memory.
#pragma once
#include "hud.h"
#include "scene.h"

namespace boss {
class LowerPicture {
  // A single CPU copy of the preceding pass. Longer passes always redraw.
  uint8_t bytes[64 * 1024];
  size_t used = 0, size = 0;
  bool different = false, invalid = false;
  uint64_t serial = 0, slots[ScreenSlots] = {};

public:
  void reset() {
    // The display can still show an earlier serial after a texture eviction.
    // Keep counting across resets. Zero is reserved for unknown content.
    memset(slots, 0, sizeof slots);
    size = used = 0;
    different = invalid = false;
  }

  void reject() { invalid = true; }

  void append(const void *src, size_t n) {
    if (invalid || n > sizeof bytes - used) {
      reject();
      return;
    }
    if (used + n > size || memcmp(bytes + used, src, n)) {
      memcpy(bytes + used, src, n);
      different = true;
    }
    used += n;
  }

  template<class T> void add(const T &v) { append(&v, sizeof v); }

  // draw_config zeroes the attribute structs. Include fixed values, array
  // layouts and every source byte used by packed or expanded vertices.
  void geometry(const pica::Draw &d, const hud::Vertices &m) {
    add(d.attributes);
    append(d.attr, d.attributes * sizeof d.attr[0]);
    add(d.count);
    append(m.indices, d.count * 2);
    add(m.bytes);
    for (unsigned j = 0; j < 12; ++j)
      if (m.bytes[j]) {
        add(d.buffer[j].stride);
        append(m.array[j], m.bytes[j]);
      }
  }

  // Every direct pass clears colour and depth over the full render area.
  // FBINFO can choose a different slot, even on a record without draws.
  // A matching pass in a different slot can save a display flip, but
  // only the same slot already holds the pixels for a later GX read.
  bool transfer(int slot, uint8_t crop) {
    const uint64_t previous = slots[slot];
    if (!used) reject();
    add(crop);
    if (different || used != size) ++serial;
    slots[slot] = invalid ? 0 : serial;
    size = invalid ? 0 : used;
    used = 0;
    different = invalid = false;
    return previous && previous == slots[slot];
  }

  void invalidate(int slot) { slots[slot] = 0; }

  uint64_t picture(int slot) const {
    return slot >= 0 && slot < ScreenSlots ? slots[slot] : 0;
  }
};
} // namespace boss
