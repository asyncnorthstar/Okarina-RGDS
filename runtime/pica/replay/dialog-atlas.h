// Rebuild a matched dialogue atlas with higher resolution coverage. The
// texture coordinates, character spacing and colours still come from the game.
#pragma once

#include <algorithm>
#include <memory>
#include <new>

#include "dialog-font.h"
#include "lettering.h"

namespace dialogue {

class Atlas {
 public:
  // Use one Atlas per loaded Font. codes comes from Font::identify. The
  // caller supplies a 1024x1024 R8 (texel 1) or RGBA8 (texel 4) image.
  void render(const Font& font, const uint16_t* codes, uint8_t* pixels, int texel) {
    memset(pixels, 0, 1024 * 1024 * texel);
    uint8_t scratch[kArea];
    for (unsigned i = 0; i < 256; ++i) {
      if (!codes[i]) continue;
      const auto* alpha = shape(font, codes[i], scratch);
      for (unsigned y = 0; y < 64; ++y) {
        // The Vulkan texture decoder stores the last guest row first.
        const unsigned row = 1023 - (i / 16 * 64 + y);
        auto* dst = pixels + (row * 1024 + (i % 16) * 64) * texel;
        if (texel == 1) {
          memcpy(dst, alpha + 64 * y, 64);
        } else {
          for (unsigned x = 0; x < 64; ++x) dst[4 * x + 3] = alpha[64 * y + x];
        }
      }
    }
  }

 private:
  // Sample a Catmull-Rom curve at the four new pixel centres between
  // adjacent original centres (1/8, 3/8, 5/8 and 7/8). Clip to the range
  // of those two neighbours to prevent halos along narrow strokes.
  static void expand(const uint8_t* src, unsigned step, uint8_t* dst, unsigned stride) {
    dst[0] = dst[stride] = src[0];
    dst[62 * stride] = dst[63 * stride] = src[15 * step];
    for (unsigned i = 0; i < 15; ++i) {
      const int a = src[(i ? i - 1 : 0) * step], b = src[i * step];
      const int c = src[(i + 1) * step], d = src[std::min(i + 2, 15u) * step];
      auto sample = [&](unsigned phase, int sum) {
        const int value = (sum + 512) >> 10;
        dst[(4 * i + 2 + phase) * stride] = uint8_t(std::clamp(value, std::min(b, c), std::max(b, c)));
      };
      sample(0, -49 * a + 987 * b + 93 * c - 7 * d);
      sample(1, -75 * a + 745 * b + 399 * c - 45 * d);
      sample(2, -45 * a + 399 * b + 745 * c - 75 * d);
      sample(3, -7 * a + 93 * b + 987 * c - 49 * d);
    }
  }

  static void interpolate(const uint8_t* packed, uint8_t* alpha) {
    uint8_t rows[16 * 64];
    for (unsigned y = 0; y < 16; ++y) {
      uint8_t row[16];
      for (unsigned x = 0; x < 16; x += 2) {
        const uint8_t pair = packed[8 * y + x / 2];
        row[x] = (pair >> 4) * 17;
        row[x + 1] = (pair & 15) * 17;
      }
      expand(row, 1, rows + 64 * y, 1);
    }
    for (unsigned x = 0; x < 64; ++x) expand(rows + x, 64, alpha + x, 64);
  }

  // Keep at most one full atlas of distinct glyphs, allocating each on
  // first use. Cache pressure only costs a redraw, even if allocation fails.
  const uint8_t* shape(const Font& font, uint16_t code, uint8_t* scratch) {
    unsigned slot = std::find(keys_, keys_ + used_, code) - keys_;
    if (slot < used_) {
      age_[slot] = ++clock_;
      return cells_[slot].get();
    }
    if (used_ == kSlots) {
      slot = std::min_element(age_, age_ + kSlots) - age_;
    } else {
      cells_[slot].reset(new (std::nothrow) uint8_t[kArea]);
      if (cells_[slot]) ++used_;
    }
    uint8_t* alpha = scratch;
    if (cells_[slot]) {
      alpha = cells_[slot].get();
      keys_[slot] = code;
      age_[slot] = ++clock_;
    }
    if (!lettering::rasterize(code, alpha)) interpolate(font.glyph(code), alpha);
    return alpha;
  }

  static constexpr unsigned kArea = 64 * 64, kSlots = 16 * 16;
  std::unique_ptr<uint8_t[]> cells_[kSlots];
  uint16_t keys_[kSlots] = {};
  uint64_t age_[kSlots] = {}, clock_ = 0;
  unsigned used_ = 0;
};

}  // namespace dialogue
