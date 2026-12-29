#pragma once
#include "hud-atlas.h"
#include "hud-filter.h"
#include "hud-items.h"
#include "hud-map.h"
#include "texture.h"
#include "texunit.h"

namespace hud_art {
#include "hud-art.inc"

// FNV-1a over the encoded, tiled source, before any driver-dependent
// format conversion. Measured on the US Rev 1 Hyrule replay. A different
// atlas (for example another language) keeps its guest art and layout.
inline Page identify(const pica::TexUnit &t, const uint8_t *source) {
  if (t.levels != 1 || t.wrap_s != pica::kWrapEdge || t.wrap_t != pica::kWrapEdge ||
      !t.mag_linear || !t.min_linear)
    return None;
  struct Match {
    Page page;
    unsigned format;
    uint64_t hash;
  };
  constexpr Match match[] = {
      {Field, pica::kTexETC1A4, 0xc915059bc1a6889d}, {Actions, pica::kTexRGBA4, 0x92ea3c114efd7e2f},
      {Keys, pica::kTexRGBA4, 0x7c364b215830c087},   {Health, pica::kTexRGBA4, 0xb216011e1f24749c},
      {Items, pica::kTexETC1A4, 0xf4787e3f08bd45f3}, {Numbers, pica::kTexRGBA4, 0x3b10c101a019f94f},
  };
  for (auto [page, format, expected] : match) {
    const auto &p = pages[page];
    if (t.width != unsigned(p.w) || t.height != unsigned(p.h) || t.format != format ||
        t.bytes != pica::texture_bytes(t.format, t.width, t.height))
      continue;
    uint64_t hash = 14695981039346656037ull;
    for (unsigned j = 0; j < t.bytes; ++j)
      hash = (hash ^ source[j]) * 1099511628211ull;
    return hash == expected ? page : None;
  }
  return None;
}

// The HUD's quad list passes floating point UVs in input 3. Other uses of
// the same texture must continue to see the original, unmodified sampler.
inline bool compatible(const pica::Draw &d) {
  if (d.primitive != pica::Primitive::kTriangles || d.count % 3 || d.depth_write || d.depth_test)
    return false;
  for (unsigned j = 0; j < d.attributes; ++j) {
    const auto &a = d.attr[j];
    if (a.reg == 3)
      return !a.fixed && a.type == 3 && a.size == 2;
  }
  return false;
}
} // namespace hud_art
