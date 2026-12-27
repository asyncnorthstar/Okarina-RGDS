// Packed vertex input for devices with scaled integer fetch.
#pragma once
#include "hud.h"
#include "native.h"
#include <initializer_list>

namespace boss {
static inline uint16_t index_at(const uint8_t *list, uint32_t j) {
  uint16_t x;
  memcpy(&x, list + 2 * j, 2);
  return x;
}

// Copy integer arrays without converting them to float on the CPU.
// The scaled Vulkan formats retain the integer magnitude. Fixed inputs
// must match the defaults exactly, including the sign of zero.
static inline bool packable(const pica::Draw &d) {
  constexpr float defaults[] = {0, 0, 0, 1};
  unsigned seen = 0;
  for (uint32_t k = 0; k < d.attributes; ++k) {
    auto &a = d.attr[k];
    if (a.reg >= 8 || (seen & (1u << a.reg)))
      return false;
    seen |= 1u << a.reg;
    if (a.fixed) {
      if (memcmp(a.value, defaults, sizeof defaults))
        return false;
      continue;
    }
    switch (a.reg) {
    case 0:
      if (a.type != 3 || a.size != 3)
        return false;
      break;
    case 1:
      if (a.type != 0 || a.size != 3)
        return false;
      break;
    case 2:
    case 6:
    case 7:
      if (a.type != 1 || !a.size || a.size > 4)
        return false;
      break;
    case 3:
      if (a.type != 2 || a.size != 2)
        return false;
      break;
    default:
      return false;
    }
  }
  return seen == 255;
}

// Inputs validated by packable(). Test the whole indexed range once and
// gather only the supplied channels. The defaults also cover fixed inputs.
static inline void pack_vertices(const pica::Draw &d, const hud::Vertices &m,
                                 uint8_t *dst, uint32_t stride) {
  static constexpr uint8_t zero[12]{};
  struct Input {
    const uint8_t *first = zero;
    uint32_t step = 0, bytes = 0;
    const uint8_t *at(unsigned ix) const { return first + ix * step; }
  } input[8];
  for (uint32_t k = 0; k < d.attributes; ++k) {
    auto &a = d.attr[k];
    if (a.fixed) continue;
    const auto b = a.buffer;
    const uint32_t step = d.buffer[b].stride;
    const uint32_t bytes = a.size * (a.type == 3 ? 4 : a.type == 2 ? 2 : 1);
    TEST(uint64_t(m.hi - m.lo) * step + a.offset + bytes <= m.bytes[b]);
    input[a.reg] = {m.array[b] + a.offset, step, bytes};
  }
  // Float3 and short2 get missing channels on fetch. Byte4 needs an
  // explicit w of one unless a fourth component overwrites it.
  uint8_t row[PackedStride] = {};
  for (int reg : {1, 2, 4, 6, 7}) row[packed_offset[reg] + 3] = 1;
  for (uint32_t j = 0; j < d.count; ++j, dst += stride) {
    uint32_t ix = index_at(m.indices, j) - m.lo;
    memcpy(row + packed_offset[0], input[0].at(ix), 12);
    memcpy(row + packed_offset[1], input[1].at(ix), 3);
    memcpy(row + packed_offset[3], input[3].at(ix), 4);
    for (int reg : {2, 6, 7}) {
      const auto *p = input[reg].at(ix);
      auto *q = row + packed_offset[reg];
      // Constant sizes keep the copies inline on the Plus.
      switch (input[reg].bytes) {
      case 0: break;
      case 1: *q = *p; break;
      case 2: memcpy(q, p, 2); break;
      case 3: memcpy(q, p, 3); break;
      case 4: memcpy(q, p, 4); break;
      }
    }
    memcpy(dst, row, sizeof row);
  }
}
} // namespace boss
