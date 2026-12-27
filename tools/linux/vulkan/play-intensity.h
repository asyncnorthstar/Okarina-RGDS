#pragma once
#include "combiner.h"
#include <algorithm>
#include <span>

namespace intensity {
// A white intensity channel stays one through the supported edge, repeat
// and mirror modes. Inspect the decoded RGBA8 bytes of every mip, keeping
// alpha independent. This proof belongs to an image, never its address.
inline bool white(std::span<const uint8_t> rgba) {
  if (rgba.empty() || rgba.size() % 4) return false;
  for (size_t i = 0; i < rgba.size(); i += 4)
    if ((rgba[i] & rgba[i + 1] & rgba[i + 2]) != 255) return false;
  return true;
}

// Recognize modulate x2 followed by subtract, with the two original
// alpha multiplies and no further use of the intermediate RGB values.
inline bool matches(const pica::Combiner &c) {
  if (c.fog || c.lit || c.zeros || c.buffer_input[0] || c.buffer_input[1] ||
      (c.sources & pica::kTextureSources) != (1u << pica::kSrcTexture0)) return false;
  const auto &a = c.stage[0], &b = c.stage[1];
  for (int h = 0; h < 2; ++h) {
    if (a.combine[h] != 1 || a.scale[h] != (h ? 1 : 2) ||
        b.combine[h] != (h ? 1 : 5) || b.scale[h] != 1 ||
        a.src[h][0] != pica::kSrcTexture0 || a.src[h][1] != pica::kSrcConstant ||
        b.src[h][0] != pica::kSrcPrevious || b.src[h][1] != pica::kSrcConstant ||
        a.op[h][0] || a.op[h][1] || b.op[h][0] || b.op[h][1]) return false;
    for (int i = 2; i < 6; ++i) {
      const auto &s = c.stage[i];
      if (s.combine[h] || s.scale[h] != 1 || s.src[h][0] != pica::kSrcPrevious ||
          s.op[h][0]) return false;
    }
  }
  return true;
}

// Replace only RGB. The sampled alpha, depth writes and blend still run.
inline void specialize(pica::Combiner &c) {
  for (int i = 0; i < 2; ++i) {
    auto &s = c.stage[i];
    s.combine[0] = 0;
    s.scale[0] = 1;
    s.src[0][0] = i ? pica::kSrcPrevious : pica::kSrcConstant;
  }
}

// Preserve the two stage clamps and the float constants between them.
inline float channel(float a, float b) {
  return std::max(0.0f, std::min(1.0f, 2 * a) - b);
}
} // namespace intensity
