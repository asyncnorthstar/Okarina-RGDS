// Match the game's dynamic dialogue atlas to the QBF in the player's RomFS.
// The mask lookup and the original glyphs live only for this game session.
#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "shaderlist.h"

namespace dialogue {

class Font {
 public:
  Font() = default;
  Font(const Font&) = delete;
  Font& operator=(const Font&) = delete;
  ~Font() { clear(); }

  bool load(const shaderlist::RomFs& fs, char* error, size_t cap) {
    clear();
    const char* paths[] = {"/message/us/ltn16.qbf", "/message/eu/ltn16.qbf",
                           "/message/jp/std16.qbf", nullptr};
    size_t size;
    file_ = shaderlist::read_file(fs, paths, &size, error, cap);
    if (!file_) return false;
    auto reject = [&](const char* reason) {
      if (error && cap) snprintf(error, cap, "dialogue QBF: %s", reason);
      clear();
      return false;
    };

    // USA Rev 1, EUR and JPN RomFS, the files above. QBF1 has a 16-byte
    // header, 8 bytes per character in code point order, then packed masks.
    // The mask count includes padding. The second u16 in each entry selects
    // a mask independently of the entry's position.
    if (size < 16 || memcmp(file_, "QBF1", 4) || file_[12] != 4 ||
        file_[13] != 16 || file_[14] != 16)
      return reject("expected QBF1 with 16x16 four-bit glyphs");
    count_ = word(file_ + 4);
    const unsigned masks = word(file_ + 6);
    if (!count_ || !masks || size != 16 + 8 * count_ + kMask * masks)
      return reject("character or mask table has the wrong size");
    order_ = static_cast<uint16_t*>(malloc(count_ * sizeof(*order_)));
    if (!order_) return reject("no memory for character index");
    for (unsigned i = 0; i < count_; ++i) {
      const uint16_t c = code(i);
      if (!c || (c >= 0xd800 && c < 0xe000) || (i && c <= code(i - 1)))
        return reject("invalid or unordered character code");
      if (index(i) >= masks) return reject("mask index out of range");
      order_[i] = uint16_t(i);
    }
    // Keep only an index into the linear masks. When two codes share the
    // same shape (e.g. I and l), lower_bound selects the first code.
    std::sort(order_, order_ + count_, [&](uint16_t a, uint16_t b) {
      const int cmp = memcmp(mask(a), mask(b), kMask);
      return cmp ? cmp < 0 : a < b;
    });
    return true;
  }

  // Input is a 256x256 A4 texture in guest memory order, before the
  // renderer reverses rows. Return 16x16 codes in cell row order, zero
  // for empty cells. Leave the output untouched on any mismatch.
  bool identify(const uint8_t* tiled_a4, uint16_t* codes) const {
    if (!count_ || !tiled_a4 || !codes) return false;
    static constexpr uint8_t blank[64] = {};
    constexpr unsigned bottom = pica::tiled_index(0, 8, 256) / 2;
    uint16_t result[256] = {};
    bool found = false;
    for (unsigned i = 0; i < 256; ++i) {
      // Each half of a cell comprises two adjacent 8x8 tiles.
      const auto* cell = tiled_a4 + pica::tiled_index(16 * (i % 16), 16 * (i / 16), 256) / 2;
      if (!memcmp(cell, blank, 64) && !memcmp(cell + bottom, blank, 64)) continue;
      uint8_t linear[kMask];
      for (unsigned j = 0; j < kMask; ++j) {
        // A4 stores the even x in the low nibble. QBF puts it first.
        const uint8_t pair = cell[pica::tiled_index(2 * (j % 8), j / 8, 256) / 2];
        linear[j] = uint8_t((pair << 4) | (pair >> 4));
      }
      const auto* match = std::lower_bound(order_, order_ + count_, linear,
          [&](uint16_t row, const uint8_t* key) { return memcmp(mask(row), key, kMask) < 0; });
      if (match == order_ + count_ || memcmp(mask(*match), linear, kMask)) return false;
      result[i] = code(*match);
      found = true;
    }
    if (found) memcpy(codes, result, sizeof result);
    return found;
  }

  // Borrow the original linear 16x16 mask (high nibble first) until load
  // or destruction. Codes absent from this regional font have no mask.
  const uint8_t* glyph(uint16_t c) const {
    unsigned lo = 0, hi = count_;
    while (lo < hi) {
      const unsigned mid = (lo + hi) / 2;
      if (code(mid) == c) return mask(mid);
      if (code(mid) < c) lo = mid + 1;
      else hi = mid;
    }
    return nullptr;
  }

 private:
  static constexpr unsigned kMask = 16 * 16 / 2;
  static uint16_t word(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
  uint16_t code(unsigned i) const { return word(file_ + 16 + 8 * i); }
  uint16_t index(unsigned i) const { return word(file_ + 18 + 8 * i); }
  const uint8_t* mask(unsigned i) const { return file_ + 16 + 8 * count_ + kMask * index(i); }
  void clear() {
    free(order_);
    free(file_);
    order_ = nullptr;
    file_ = nullptr;
    count_ = 0;
  }

  uint8_t* file_ = nullptr;
  uint16_t* order_ = nullptr;
  unsigned count_ = 0;
};

}  // namespace dialogue
