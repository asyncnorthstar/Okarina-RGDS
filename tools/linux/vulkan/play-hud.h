#pragma once
#include "hud-atlas.h"
#include "hud-minimap.h"
#include "hud-time.h"
#include "hud-title.h"
#include "texture.h"
#include "texunit.h"

namespace hud_art {
#include "hud-art.inc"

// Title runs hold a repeat count and a single intensity/alpha pair.
// Expand directly into the upload buffer on first use, with no scratch atlas.
inline bool render_title(Page page, const TitleLabel *label, uint8_t *dst) {
  static_assert(std::size(title_offsets) == std::size(area_titles) + std::size(boss_titles) + 1);
  static_assert(title_offsets[std::size(title_offsets) - 1] == std::size(title_runs));
  if (!label || (page != AreaTitle && page != BossTitle)) return false;
  const auto *labels = page == AreaTitle ? area_titles : boss_titles;
  size_t count = page == AreaTitle ? std::size(area_titles) : std::size(boss_titles);
  size_t index = 0;
  while (index < count && &labels[index] != label) ++index;
  if (index == count) return false;
  if (page == BossTitle) index += std::size(area_titles);
  unsigned remaining = pages[page].width * pages[page].height;
  for (unsigned i = title_offsets[index]; i < title_offsets[index + 1]; ++i) {
    uint16_t run = title_runs[i];
    unsigned n = run / title_repeat + 1;
    // A black edge stores alpha. A solid face stores intensity.
    uint8_t intensity = (run & title_ink) ? uint8_t(run) : 0;
    uint8_t alpha = (run & title_ink) ? 255 : uint8_t(run);
    if (n > remaining) return false;
    remaining -= n;
    for (unsigned j = 0; j < n; ++j) {
      dst[0] = dst[1] = dst[2] = intensity;
      dst[3] = alpha;
      dst += 4;
    }
  }
  return !remaining;
}

// FNV-1a over the encoded, tiled source, before any driver-dependent
// format conversion. Hashes come from US Rev 1 HUD and menu textures.
// A different atlas keeps its guest art and layout.
struct Sheet {
  Page page;
  unsigned format;
  uint64_t hash;
};
constexpr Sheet sheet_sources[] = {
    {Health, pica::kTexRGBA4, 0xb216011e1f24749c},
    {Keys, pica::kTexRGBA4, 0x7c364b215830c087},
    {Actions, pica::kTexRGBA4, 0x92ea3c114efd7e2f},
    {Numbers, pica::kTexRGBA4, 0x3b10c101a019f94f},
    {GearMenu, pica::kTexETC1A4, 0xc789995792d162b0},
    {ItemMenu, pica::kTexETC1A4, 0xef33523f203938ef},
    {MapMenu, pica::kTexETC1A4, 0x5118051248f66edf},
    {DungeonMenu, pica::kTexETC1A4, 0x3aae4661ad98e282},
    {MenuTitle, pica::kTexETC1A4, 0x0faf059ac41939df},
    {FileMenu, pica::kTexRGBA4, 0x01435b74beb643c9},
    {FileMenu, pica::kTexRGBA4, 0x12904b36789c1ea5},
    {HintMenu, pica::kTexRGBA8, 0xe48798cb4484e4e7},
    {OptionMenu, pica::kTexETC1A4, 0x17a8c0b8b32dfa8e},
    {NameMenu, pica::kTexRGBA4, 0xe6cebd486ad66bd8},
    {NameMenuPlain, pica::kTexRGBA4, 0x8e7a9c7bd72f893b},
    {GuideMenu, pica::kTexRGBA8, 0x9ef91383102e2339},
    {OcarinaMenu, pica::kTexETC1A4, 0x2c7468ddf823d8ba},
};

inline uint64_t fingerprint(const uint8_t *source, size_t bytes) {
  uint64_t hash = 14695981039346656037ull;
  for (size_t j = 0; j < bytes; ++j)
    hash = (hash ^ source[j]) * 1099511628211ull;
  return hash;
}

inline bool same_layout(const pica::TexUnit &t, const Sheet &sheet) {
  const auto &p = pages[sheet.page];
  return t.width == unsigned(p.w) && t.height == unsigned(p.h) && t.format == sheet.format;
}

inline Page match_page(const pica::TexUnit &t, uint64_t hash, FieldStyle *style = nullptr) {
  for (const auto &sheet : sheet_sources)
    if (sheet.hash == hash && same_layout(t, sheet)) return sheet.page;
  if (t.width == 128 && t.height == 128) return match_minimap(t.format, hash, style);
  return None;
}

inline Page identify(const pica::TexUnit &t, const uint8_t *source, const TitleLabel *&title,
                     hud_map::FieldStyle &map_style) {
  title = nullptr;
  map_style = hud_map::FieldStyle::Standard;
  if (t.levels != 1 || t.wrap_s != pica::kWrapEdge || t.wrap_t != pica::kWrapEdge ||
      !t.mag_linear || !t.min_linear)
    return None;
  if (t.format == pica::kTexIA8 && t.width == 256 && t.height == 32 &&
      t.bytes == 256 * 32 * 2) {
    title = area_title(fingerprint(source, t.bytes));
    return title ? AreaTitle : None;
  }
  if (t.format == pica::kTexIA8 && t.width == 256 && t.height == 64 &&
      t.bytes == 256 * 64 * 2) {
    title = boss_title(fingerprint(source, t.bytes));
    return title ? BossTitle : None;
  }
  if (t.format == pica::kTexIA4 && t.width == 256 && t.height == 256 &&
      t.bytes == 256 * 256 && time_page(source))
    return Time;
  // Keys and RGBA4 rooms share a layout. Check both with the same hash.
  if (t.width == 128 && t.height == 128 &&
      (t.format == pica::kTexETC1A4 || t.format == pica::kTexRGBA4) &&
      t.bytes == pica::texture_bytes(t.format, t.width, t.height)) {
    return match_page(t, fingerprint(source, t.bytes), &map_style);
  }
  // Several menu sheets share a format and dimensions. Hash only once.
  for (const auto &sheet : sheet_sources)
    if (same_layout(t, sheet) && t.bytes == pica::texture_bytes(t.format, t.width, t.height))
      return match_page(t, fingerprint(source, t.bytes));
  return None;
}

// HUD triangle lists and title strips pass UVs in input 3. Other uses of
// the same texture must continue to see the original, unmodified sampler.
inline bool compatible(const pica::Draw &d, Page page, bool bottom) {
  if (d.depth_write || d.depth_test) return false;
  if (page == MenuTitle && bottom) return false;
  if (minimap(page)) {
    if (bottom || d.primitive != pica::Primitive::kTriangles || d.count != 6) return false;
  } else if (page == Time) {
    if (!bottom || d.primitive != pica::Primitive::kTriangleStrip || d.count < 4) return false;
  } else if (page == AreaTitle || page == BossTitle) {
    // The upper map in the inventory replay draws its current location as
    // two triangles. Area transitions and boss introductions use a strip.
    const bool location = page == AreaTitle && d.primitive == pica::Primitive::kTriangles &&
                          d.count == 6;
    const bool strip = d.primitive == pica::Primitive::kTriangleStrip && d.count == 4;
    if (bottom || !(strip || location)) return false;
  } else if (d.primitive != pica::Primitive::kTriangles || d.count % 3 ||
             ((inventory(page) || page >= FileMenu) && !bottom)) {
    return false;
  }
  for (unsigned j = 0; j < d.attributes; ++j) {
    const auto &a = d.attr[j];
    if (a.reg == 3)
      return !a.fixed && a.type == 3 && a.size == 2;
  }
  return false;
}

} // namespace hud_art
