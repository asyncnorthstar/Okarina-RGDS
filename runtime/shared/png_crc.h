// PNG chunk CRC and the host replay's per-screen digests (PNG specification, section 5.5).
// Pass zero for the first block and the previous result for each subsequent block.
#ifndef RUNTIME_SHARED_PNG_CRC_H
#define RUNTIME_SHARED_PNG_CRC_H

#include <array>
#include <stddef.h>
#include <stdint.h>

namespace png_store {

inline uint32_t crc32(uint32_t crc, const uint8_t* p, size_t n) {
  // Table j applies one byte followed by j zero bytes.
  static constexpr auto table = [] {
    std::array<std::array<uint32_t, 256>, 4> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (auto& row : t) {
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320u : 0u);
        row[i] = c;
      }
    }
    return t;
  }();
  crc = ~crc;
  while (n >= 4) {
    crc ^= uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    crc = table[3][crc & 255] ^ table[2][crc >> 8 & 255] ^
          table[1][crc >> 16 & 255] ^ table[0][crc >> 24];
    p += 4;
    n -= 4;
  }
  for (size_t i = 0; i < n; ++i) crc = (crc >> 8) ^ table[0][(crc ^ p[i]) & 255];
  return ~crc;
}

}  // namespace png_store
#endif
