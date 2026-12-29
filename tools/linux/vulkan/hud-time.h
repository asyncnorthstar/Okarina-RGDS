#pragma once
#include "hud-atlas.h"

namespace hud_art {

// US Rev 1 builds the file dates and times from /message/sys8.qbf.
// Each IA4 cell is two 8x8 tiles. Hash both in guest order so a change
// of date, slot or character order does not require a new sheet hash.
inline constexpr char time_symbols[] = "0123456789/:AMP";
inline constexpr int time_scale = 3;

inline int time_glyph(const uint8_t *page, int slot) {
  constexpr uint64_t masks[] = {
      0xf77bcfb36a731317, 0xab0936bf4cc1c19c, 0x0d13e87a2dc81d34, 0x5301c83d2a8a779d,
      0x00e6682e1e2788d9, 0x41356f1bfe79aa41, 0x7b20b454688ac99e, 0xa9b7d393deb54441,
      0x7faa15011a143fe7, 0x7067cb60a6bbccd5, 0x9d9e474c31422b4d, 0x5a3547b6038a8405,
      0x6cb16c7db2ea21fa, 0x9f074c3d13098947, 0x4ed29aa93ec74c1e,
  };
  static_assert(sizeof masks / sizeof *masks == sizeof time_symbols - 1);
  const auto *tile = page + slot / 32 * 4096 + slot % 32 * 64;
  static constexpr uint8_t blank[64] = {};
  if (!memcmp(tile, blank, 64) && !memcmp(tile + 2048, blank, 64)) return -1;
  uint64_t hash = 14695981039346656037ull;
  for (int row : {0, 2048})
    for (int i = 0; i < 64; ++i) hash = (hash ^ tile[row + i]) * 1099511628211ull;
  if (hash == 0xbbe9c812ef3fed25) return -1; // QBF space
  for (int i = 0; time_symbols[i]; ++i)
    if (hash == masks[i]) return i;
  return -2;
}

inline bool time_page(const uint8_t *page) {
  bool digit = false, date = false, clock = false;
  for (int i = 0; i < 32 * 16; ++i) {
    int index = time_glyph(page, i);
    if (index == -2) return false;
    if (index < 0) continue;
    char c = time_symbols[index];
    digit |= c >= '0' && c <= '9';
    date |= c == '/';
    clock |= c == ':';
  }
  return digit && date && clock;
}

// Preserve the dynamic page layout, including duplicate glyphs, and keep
// the game's strip coordinates. Vulkan rows run from the bottom upwards.
inline void render_time(const uint8_t *page, uint8_t *output, const Cell *alphabet,
                        const uint32_t *letters) {
  constexpr int extent = 256 * time_scale, w = 8 * time_scale, h = 16 * time_scale;
  memset(output, 0, extent * extent * 4);
  for (int i = 0; i < 32 * 16; ++i) {
    int index = time_glyph(page, i);
    if (index < 0) continue;
    auto *src = letters + alphabet[index].offset;
    for (int y = 0; y < h; ++y) {
      int row = extent - 1 - (i / 32 * h + y);
      memcpy(output + 4 * (row * extent + i % 32 * w), src + y * w, w * 4);
    }
  }
}

} // namespace hud_art
