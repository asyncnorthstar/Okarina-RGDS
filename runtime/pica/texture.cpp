#include "texture.h"

#include <string.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

#include "pica.h"

namespace pica {

namespace {

constexpr uint32_t kMaxDim = 1024;  // the texture units' largest side

// ETC1's intensity modifier pairs (small, large), Khronos Table 3.17.2 / gbatek's offset table.
constexpr int kMod[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106},
                            {47, 183}};

uint8_t ext4(uint32_t v) { return uint8_t(v * 0x11); }
uint8_t ext5(uint32_t v) { return uint8_t(v << 3 | v >> 2); }
uint8_t ext6(uint32_t v) { return uint8_t(v << 2 | v >> 4); }

// Decode each ETC1 block's palette once and write the pixels directly
// to the requested row order. t_texture checks against a scalar reference.

// The 64 bits as a little-endian word (gbatek "ETC1" numbers its bits, the Khronos text the same
// bits of its big-endian word).
uint64_t le64(const uint8_t* p) {
  uint64_t v;
  memcpy(&v, p, 8);  // Both targets are little endian.
  return v;
}

// Differential mode stores three 5-bit bases and signed 3-bit deltas.
// Bias each sum by 32. The range is 28..66, so no carry can reach the
// next channel. Bit 5 is set exactly for legal results (32..63).
uint32_t etc1_second(uint32_t rgb) {
  const uint32_t first = (rgb >> 3) & 0x1F1F1F;
  const uint32_t delta_plus_four = (rgb & 0x070707) ^ 0x040404;
  return first + delta_plus_four + 0x1C1C1C;
}

bool etc1_ok(uint64_t b) {
  if (!(b >> 33 & 1)) return true;
  return (etc1_second(uint32_t(b >> 40)) & 0x202020) == 0x202020;
}

#ifndef __aarch64__
// The two subblocks' base colours, widened to 8 bits. etc1_ok(b) holds.
void etc1_base(uint64_t b, uint8_t base[2][3]) {
  const bool diff = b >> 33 & 1;
  for (int c = 0; c < 3; ++c) {
    const int shift = 56 - 8 * c;
    if (!diff) {
      base[0][c] = ext4(uint32_t(b >> (shift + 4) & 15));
      base[1][c] = ext4(uint32_t(b >> shift & 15));
    } else {
      const int c1 = int(b >> (shift + 3) & 31);
      int d = int(b >> shift & 7);
      if (d >= 4) d -= 8;
      base[0][c] = ext5(uint32_t(c1));
      base[1][c] = ext5(uint32_t(c1 + d));
    }
  }
}

uint8_t clamp8(int v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

// The block's colours: palette[sub][neg * 2 + large] as RGBA words (R in the low byte), alpha 0.
// etc1_ok(b) holds.
void etc1_palette(uint64_t b, uint32_t palette[2][4]) {
  const uint32_t table[2] = {uint32_t(b >> 37 & 7), uint32_t(b >> 34 & 7)};
  uint8_t base[2][3];
  etc1_base(b, base);
  for (int sub = 0; sub < 2; ++sub)
    for (int k = 0; k < 4; ++k) {  // k = neg * 2 + large
      const int m = (k & 2 ? -1 : 1) * kMod[table[sub]][k & 1];
      palette[sub][k] = uint32_t(clamp8(base[sub][0] + m)) |
                        uint32_t(clamp8(base[sub][1] + m)) << 8 |
                        uint32_t(clamp8(base[sub][2] + m)) << 16;
    }
}

// Decodes block b to the 4x4 pixels at `dst` (rows `stride` bytes apart). Pixel i = x * 4 + y
// of the block takes index bits i (large) and 16 + i (negative); its subblock is the second
// when x (y with the flip bit) is 2 or 3. `alpha`: the ETC1A4 word, pixel i's alpha in bits
// 4i..4i+3, or 0 with `opaque` for ETC1 (alpha FF).
void etc1_put(uint64_t b, uint64_t alpha, bool opaque, uint8_t* dst, ptrdiff_t stride) {
  uint32_t palette[2][4];
  etc1_palette(b, palette);
  const bool flip = b >> 32 & 1;
  for (int y = 0; y < 4; ++y) {
    uint32_t row[4];
    for (int x = 0; x < 4; ++x) {
      const int i = x * 4 + y;
      const int sub = (flip ? y : x) >= 2 ? 1 : 0;
      const uint32_t k = uint32_t(b >> (16 + i) & 1) << 1 | uint32_t(b >> i & 1);
      const uint32_t a = opaque ? 255 : ext4(uint32_t(alpha >> (4 * i) & 15));
      row[x] = palette[sub][k] | a << 24;
    }
    memcpy(dst + y * stride, row, sizeof row);  // R, G, B, A in memory (little endian)
  }
}
#else
// The same with NEON: the eight colours from two saturating additions and subtractions a
// subblock, every pixel's colour looked up by its index (subblock * 4 + negative * 2 + large). A
// frame of the RG DS Plus's boss replay decodes 589 K texels of it at once (2026-12-16, guest
// frame 5108). t_texture's etc1_reference checks it when the test is built for arm64.
void etc1_put(uint64_t b, uint64_t alpha, bool opaque, uint8_t* dst, ptrdiff_t stride) {
  // Red in the low byte, then green and blue. Widen all three
  // channels together, leaving the palette's alpha bytes zero.
  const uint32_t rgb = __builtin_bswap32(uint32_t(b >> 32));
  uint32_t base[2];
  if (b >> 33 & 1) {
    auto widen = [](uint32_t x) {
      x &= 0x1F1F1F;
      return (x << 3) | ((x >> 2) & 0x070707);
    };
    base[0] = widen(rgb >> 3);
    base[1] = widen(etc1_second(rgb));
  } else {
    base[0] = ((rgb >> 4) & 0x0F0F0F) * 17;
    base[1] = (rgb & 0x0F0F0F) * 17;
  }
  const int* m[2] = {kMod[b >> 37 & 7], kMod[b >> 34 & 7]};
  uint8x16x2_t palette;
  for (int sub = 0; sub < 2; ++sub) {
    const uint32x2_t mods = {uint32_t(m[sub][0]) * 0x010101, uint32_t(m[sub][1]) * 0x010101};
    const uint8x8_t colour = vreinterpret_u8_u32(vdup_n_u32(base[sub]));
    palette.val[sub] = vcombine_u8(vqadd_u8(colour, vreinterpret_u8_u32(mods)),
                                   vqsub_u8(colour, vreinterpret_u8_u32(mods)));
  }
  // Pixel (x, y) has bit x * 4 + y of the low half word (large) and the one above (negative);
  // the lanes are the pixels row by row.
  static const uint8_t kByte[16] = {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1};
  static const uint8_t kBit[16] = {1, 16, 1, 16, 2, 32, 2, 32, 4, 64, 4, 64, 8, 128, 8, 128};
  static const uint8_t kSub[2][16] = {{0, 0, 4, 4, 0, 0, 4, 4, 0, 0, 4, 4, 0, 0, 4, 4},
                                      {0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4}};
  const uint8x16_t bits = vreinterpretq_u8_u64(vdupq_n_u64(b)), bit = vld1q_u8(kBit);
  const uint8x16_t byte = vld1q_u8(kByte);
  const uint8x16_t large = vtstq_u8(vqtbl1q_u8(bits, byte), bit);
  const uint8x16_t negative = vtstq_u8(vqtbl1q_u8(bits, vaddq_u8(byte, vdupq_n_u8(2))), bit);
  const uint8x16_t k = vorrq_u8(vld1q_u8(kSub[b >> 32 & 1]),
                                vorrq_u8(vandq_u8(large, vdupq_n_u8(1)), vandq_u8(negative, vdupq_n_u8(2))));
  uint8x16_t a = vdupq_n_u8(255);
  if (!opaque) {  // pixel i's 4 bits: byte i / 2, the low half for an even i
    static const uint8_t kAlpha[16] = {0, 2, 4, 6, 0, 2, 4, 6, 1, 3, 5, 7, 1, 3, 5, 7};
    const uint8x16_t two = vqtbl1q_u8(vreinterpretq_u8_u64(vdupq_n_u64(alpha)), vld1q_u8(kAlpha));
    static const uint8_t kOdd[16] = {0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 0, 255, 255, 255, 255};
    const uint8x16_t four = vbslq_u8(vld1q_u8(kOdd), vshrq_n_u8(two, 4), vandq_u8(two, vdupq_n_u8(15)));
    a = vorrq_u8(four, vshlq_n_u8(four, 4));
  }
  // Four lanes of k to the 16 bytes of a row: k * 4 + 0..3, the alpha put in at the end.
  const uint8x16_t k4 = vshlq_n_u8(k, 2);
  const uint8x16_t step = vreinterpretq_u8_u32(vdupq_n_u32(0x03020100));
  const uint8x16_t lo = vzip1q_u8(k4, k4), hi = vzip2q_u8(k4, k4);
  const uint8x16_t index[4] = {vzip1q_u8(lo, lo), vzip2q_u8(lo, lo), vzip1q_u8(hi, hi), vzip2q_u8(hi, hi)};
  const uint8x16_t zero = vdupq_n_u8(0);
  const uint16x8_t alo = vreinterpretq_u16_u8(vzip1q_u8(zero, a)), ahi = vreinterpretq_u16_u8(vzip2q_u8(zero, a));
  const uint16x8_t zero16 = vdupq_n_u16(0);
  const uint16x8_t alphas[4] = {vzip1q_u16(zero16, alo), vzip2q_u16(zero16, alo), vzip1q_u16(zero16, ahi), vzip2q_u16(zero16, ahi)};
  for (int y = 0; y < 4; ++y)  // the palette's fourth bytes are 0
    vst1q_u8(dst + y * stride, vorrq_u8(vqtbl2q_u8(palette, vaddq_u8(index[y], step)), vreinterpretq_u8_u16(alphas[y])));
}

// Eight tiled RGBA4 texels form a 4x2 rectangle. Keep the little-endian
// words intact for packed output. For RGBA8 swap BA,RG before widening.
template <int bytes>
void rgba4_rows(uint32_t w, uint32_t h, const uint8_t* src, uint8_t* dst, bool last_first) {
  const uint8x16_t packed = {0, 1, 2, 3, 8, 9, 10, 11, 4, 5, 6, 7, 12, 13, 14, 15};
  const uint8x16_t order = bytes == 2 ? packed : vrev16q_u8(packed);
  const ptrdiff_t stride = ptrdiff_t(w) * (last_first ? -bytes : bytes);
  for (uint32_t y = 0; y < h; y += 2) {
    auto* row = dst + size_t(last_first ? h - 1 - y : y) * w * bytes;
    for (uint32_t x = 0; x < w; x += 4) {
      const auto* p = src + 2 * tiled_index(x, y, w);
      const auto pairs = vqtbl1q_u8(vld1q_u8(p), order);
      if constexpr (bytes == 2) {
        vst1_u8(row, vget_low_u8(pairs));
        vst1_u8(row + stride, vget_high_u8(pairs));
      } else {
        const auto high = vshrq_n_u8(pairs, 4);
        const auto first = vzip1q_u8(high, pairs), second = vzip2q_u8(high, pairs);
        // Replicate the low four bits of each channel into its high four.
        vst1q_u8(row, vsliq_n_u8(first, first, 4));
        vst1q_u8(row + stride, vsliq_n_u8(second, second, 4));
      }
      row += 4 * bytes;
    }
  }
}

// Each half of a tile holds four rows of eight alpha values. Put them
// in row order before storing either single bytes or black RGBA pixels.
template <TexFormat format, int channels>
void alpha_rows(uint32_t w, uint32_t h, const uint8_t* src, uint8_t* dst, bool last_first) {
  const ptrdiff_t stride = ptrdiff_t(w) * (last_first ? -channels : channels);
  for (uint32_t y = 0; y < h; y += 4) {
    auto* row = dst + size_t(last_first ? h - 1 - y : y) * w * channels;
    for (uint32_t x = 0; x < w; x += 8) {
      const auto i = tiled_index(x, y, w);
      uint8x16_t top, bottom;
      if constexpr (format == kTexA4) {
        // Each byte holds two neighbours, even x low.
        const uint8x16_t order = {0, 2, 8, 10, 1, 3, 9, 11, 4, 6, 12, 14, 5, 7, 13, 15};
        const auto pairs = vqtbl1q_u8(vld1q_u8(src + i / 2), order);
        const auto even = vsliq_n_u8(pairs, pairs, 4), odd = vsriq_n_u8(pairs, pairs, 4);
        top = vzip1q_u8(even, odd);
        bottom = vzip2q_u8(even, odd);
      } else {
        const uint8x16_t order = {0, 1, 4, 5, 16, 17, 20, 21, 2, 3, 6, 7, 18, 19, 22, 23};
        const uint8x16x2_t bytes = {{vld1q_u8(src + i), vld1q_u8(src + i + 16)}};
        top = vqtbl2q_u8(bytes, order);
        bottom = vqtbl2q_u8(bytes, vaddq_u8(order, vdupq_n_u8(8)));
      }
      auto write = [&](int n, uint8x8_t a) {
        if constexpr (channels == 1) {
          vst1_u8(row + n * stride, a);
        } else {
          uint8x8x4_t rgba = {};
          rgba.val[3] = a;
          vst4_u8(row + n * stride, rgba);
        }
      };
      write(0, vget_low_u8(top));
      write(1, vget_high_u8(top));
      write(2, vget_low_u8(bottom));
      write(3, vget_high_u8(bottom));
      row += 8 * channels;
    }
  }
}
#endif

// Pick the block stride and alpha path once per level, outside the
// tile loop. Both forms validate the whole level before the first store.
template <bool with_alpha>
TexResult etc1_rows(uint32_t w, uint32_t h, const uint8_t* src, uint8_t* dst, bool last_first) {
  const size_t blocks = size_t(w / 4) * (h / 4), step = with_alpha ? 16 : 8;
  for (size_t k = 0; k < blocks; ++k)  // a bad block anywhere: nothing is written
    if (!etc1_ok(le64(src + k * step + (with_alpha ? 8 : 0)))) return TexResult::kBadBlock;
  // Four consecutive blocks form an 8x8 tile in row-major order.
  const ptrdiff_t stride = ptrdiff_t(w) * (last_first ? -4 : 4);
  for (uint32_t y = 0; y < h; y += 8) {
    auto* tile = dst + size_t(last_first ? h - 1 - y : y) * w * 4;
    for (uint32_t x = 0; x < w; x += 8) {
      for (int i = 0; i < 4; ++i) {
        const uint64_t alpha = with_alpha ? le64(src) : 0;
        const uint64_t colour = le64(src + (with_alpha ? 8 : 0));
        etc1_put(colour, alpha, !with_alpha,
                 tile + (i >> 1) * 4 * stride + (i & 1) * 16, stride);
        src += step;
      }
      tile += 32;
    }
  }
  return TexResult::kOk;
}

}  // namespace

size_t texture_bytes(uint32_t format, uint32_t w, uint32_t h) {
  if (w == 0 || h == 0 || w % 8 || h % 8 || w > kMaxDim || h > kMaxDim) return 0;
  const size_t px = size_t(w) * h;
  switch (format) {
    case kTexRGBA8: return px * 4;
    case kTexRGB8: return px * 3;
    case kTexRGBA5551: case kTexRGBA4: case kTexRGB565: case kTexIA8: case kTexHILO8:
      return px * 2;
    case kTexI8: case kTexA8: case kTexIA4: case kTexETC1A4: return px;
    case kTexETC1: case kTexA4: case kTexI4: return px / 2;
    default: return 0;
  }
}

TexResult texture_rgba4(uint32_t w, uint32_t h, const uint8_t* src, size_t src_len,
                        uint8_t* dst, bool last_first) {
  const size_t need = texture_bytes(kTexRGBA4, w, h);
  if (!need || src_len < need) return TexResult::kBadSize;
#ifdef __aarch64__
  rgba4_rows<2>(w, h, src, dst, last_first);
#else
  for (uint32_t y = 0; y < h; ++y) {
    auto* row = dst + size_t(last_first ? h - 1 - y : y) * w * 2;
    for (uint32_t x = 0; x < w; ++x)
      memcpy(row + 2 * x, src + 2 * tiled_index(x, y, w), 2);
  }
#endif
  return TexResult::kOk;
}

TexResult texture_alpha(uint32_t format, uint32_t w, uint32_t h, const uint8_t* src,
                        size_t src_len, uint8_t* dst, bool last_first) {
  if (format != kTexA4 && format != kTexA8) return TexResult::kNotHandled;
  const size_t need = texture_bytes(format, w, h);
  if (!need || src_len < need) return TexResult::kBadSize;
#ifdef __aarch64__
  if (format == kTexA4)
    alpha_rows<kTexA4, 1>(w, h, src, dst, last_first);
  else
    alpha_rows<kTexA8, 1>(w, h, src, dst, last_first);
#else
  for (uint32_t y = 0; y < h; ++y) {
    auto* row = dst + size_t(last_first ? h - 1 - y : y) * w;
    for (uint32_t x = 0; x < w; ++x) {
      const auto i = tiled_index(x, y, w);
      row[x] = format == kTexA8 ? src[i] : ext4(uint32_t(src[i / 2] >> (i & 1) * 4 & 15));
    }
  }
#endif
  return TexResult::kOk;
}

TexResult texture_decode(uint32_t format, uint32_t w, uint32_t h, const uint8_t* src,
                         size_t src_len, uint8_t* dst, bool last_first) {
  if (format > kTexETC1A4) return TexResult::kNotHandled;
  const size_t need = texture_bytes(format, w, h);
  if (need == 0 || src_len < need) return TexResult::kBadSize;

#ifdef __aarch64__
  if (format == kTexRGBA4) {
    rgba4_rows<4>(w, h, src, dst, last_first);
    return TexResult::kOk;
  }
  if (format == kTexA4) {
    alpha_rows<kTexA4, 4>(w, h, src, dst, last_first);
    return TexResult::kOk;
  }
#endif

  if (format == kTexETC1A4) return etc1_rows<true>(w, h, src, dst, last_first);
  if (format == kTexETC1) return etc1_rows<false>(w, h, src, dst, last_first);

  for (uint32_t y = 0; y < h; ++y)
    for (uint32_t x = 0; x < w; ++x) {
      const size_t i = tiled_index(x, y, w);
      uint8_t* d = dst + 4 * (size_t(last_first ? h - 1 - y : y) * w + x);
      switch (format) {
        case kTexRGBA8: {
          const uint8_t* p = src + 4 * i;
          d[0] = p[3], d[1] = p[2], d[2] = p[1], d[3] = p[0];
          break;
        }
        case kTexRGB8: {
          const uint8_t* p = src + 3 * i;
          d[0] = p[2], d[1] = p[1], d[2] = p[0], d[3] = 255;
          break;
        }
        case kTexRGBA4: {
          const uint32_t v = src[2 * i] | src[2 * i + 1] << 8;
          d[0] = ext4(v >> 12), d[1] = ext4(v >> 8 & 15), d[2] = ext4(v >> 4 & 15);
          d[3] = ext4(v & 15);
          break;
        }
        case kTexRGBA5551: {  // R bits 15-11, G 10-6, B 5-1, A bit 0 (gbatek); 1 bit -> 0 or FF
          const uint32_t v = src[2 * i] | src[2 * i + 1] << 8;
          d[0] = ext5(v >> 11), d[1] = ext5(v >> 6 & 31), d[2] = ext5(v >> 1 & 31);
          d[3] = (v & 1) ? 255 : 0;
          break;
        }
        case kTexHILO8: {  // R bits 15-8, G bits 7-0, B 00h, A FFh (gbatek's "HILO88")
          d[0] = src[2 * i + 1], d[1] = src[2 * i], d[2] = 0, d[3] = 255;
          break;
        }
        case kTexRGB565: {
          const uint32_t v = src[2 * i] | src[2 * i + 1] << 8;
          d[0] = ext5(v >> 11), d[1] = ext6(v >> 5 & 63), d[2] = ext5(v & 31), d[3] = 255;
          break;
        }
        case kTexIA8:  // alpha in the low byte, intensity in the high one (A147)
          d[0] = d[1] = d[2] = src[2 * i + 1], d[3] = src[2 * i];
          break;
        case kTexI8: d[0] = d[1] = d[2] = src[i], d[3] = 255; break;
        case kTexIA4:  // one pixel to a byte: intensity in bits 4-7, alpha in bits 0-3 (gbatek)
          d[0] = d[1] = d[2] = ext4(uint32_t(src[i] >> 4)), d[3] = ext4(uint32_t(src[i] & 15));
          break;
        case kTexI4:  // gbatek's "L4": grey from the 4 bits, alpha FF; A4's nibble order (A361)
          d[0] = d[1] = d[2] = ext4(uint32_t(src[i / 2] >> (i & 1) * 4 & 15)), d[3] = 255;
          break;
        case kTexA4:  // two pixels to a byte, the even one in bits 0-3 (A187)
          d[0] = d[1] = d[2] = 0, d[3] = ext4(uint32_t(src[i / 2] >> (i & 1) * 4 & 15));
          break;
        default: d[0] = d[1] = d[2] = 0, d[3] = src[i]; break;  // A8
      }
    }
  return TexResult::kOk;
}

}  // namespace pica
