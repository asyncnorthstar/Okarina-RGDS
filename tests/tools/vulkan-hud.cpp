// Exercise the host-generated artwork through the player's atlas and UV transform.
#include "play-hud.h"
#include <cassert>
#include <cmath>
#include <vector>

using namespace hud_art;

// Expanded US Rev 1 triangles. The bottom tabs and status bar on the
// Health sheet sample the same column. The inventory uses other sheets.
static void lower_backdrops() {
  pica::Draw d{};
  d.attributes = 3;
  d.attr[0] = {false, 0, 3, 3, 0, 0, {}};
  d.attr[1] = {false, 2, 3, 4, 0, 12, {}};
  d.attr[2] = {false, 3, 3, 2, 0, 28, {}};
  d.count = 6;
  Page page = Health;
  auto check = [&](int x, int y, int width, int height, int u, int v, int w, bool clear,
                   bool bottom = true) {
    float vertices[6][8][4] = {};
    for (unsigned i = 0; i < d.count; ++i) {
      auto &a = vertices[i];
      bool right = i == 2 || i == 3 || i == 5, lower = i == 1 || i >= 4;
      a[0][0] = x + right * width;
      a[0][1] = y + lower * height;
      a[2][3] = .75f;
      a[3][0] = float(u + right * w) / pages[page].w;
      a[3][1] = 1 - float(v + lower * height) / pages[page].h;
    }
    remap_page(page, bottom, d, reinterpret_cast<uint8_t *>(vertices), sizeof vertices[0]);
    for (const auto &a : vertices) assert(a[2][3] == (clear ? 0.f : .75f));
  };
  check(0, 0, 48, 56, 121, 0, 1, true);
  check(264, 184, 8, 56, 120, 0, 8, true);
  check(282, 65, 36, 36, 472, 136, 36, true);
  check(264, 107, 36, 36, 472, 136, 36, true);
  check(64, 202, 8, 38, 64, 56, 8, true);
  check(72, 202, 176, 38, 70, 56, 1, true);
  check(248, 202, 8, 38, 64, 56, 8, true);
  check(64, 0, 192, 38, 70, 56, 1, false); // Hearts and carrots
  check(64, 1, 192, 38, 70, 56, 1, false);
  check(64, 0, 192, 38, 64, 56, 8, false);
  check(64, 0, 192, 38, 70, 56, 1, false, false);
  check(2, 2, 52, 52, 64, 0, 52, false); // Stone face
  check(0, 0, 48, 56, 121, 0, 1, false, false);
  d.attr[1].fixed = true;
  check(0, 0, 48, 56, 121, 0, 1, false);
  check(64, 0, 192, 38, 70, 56, 1, false);
  d.attr[1].fixed = false;
  page = ItemMenu;
  check(264, 0, 8, 56, 128, 152, 8, true);
  check(272, 184, 48, 56, 134, 152, 1, true);
  check(272, 70, 24, 48, 168, 88, 24, true);
  check(284, 122, 24, 48, 168, 88, 24, true);
  check(274, 72, 44, 44, 124, 0, 44, false); // X face
  check(266, 2, 52, 52, 140, 136, 52, false); // I face
  struct Strip { Page sheet; int u, v, centre, back, row; };
  for (auto s : {Strip{GearMenu, 248, 40, 254, 216, 96}, Strip{ItemMenu, 160, 48, 167, 152, 48},
                 Strip{MapMenu, 336, 218, 342, 408, 176}, Strip{DungeonMenu, 96, 40, 102, 241, 0}}) {
    page = s.sheet;
    check(0, 202, 50, 38, s.back, s.row, 1, true);
    check(50, 202, 8, 38, s.back, s.row, 8, true);
    check(64, 202, 8, 38, s.u, s.v, 8, true);
    check(248, 202, 8, 38, s.u, s.v, 8, true);
    check(72, 202, 176, 38, s.centre, s.v, 1, true);
    check(72, 202, 176, 38, s.centre, s.v, 1, false, false);
    check(64, 0, 192, 38, s.centre, s.v, 1, false);
    check(72, 202, 176, 38, 70, 56, 1, false);
  }
}

static void titles() {
  auto field = area_title(0x5f636842db6b66fb);
  assert(field && !std::strcmp(field->text, "Hyrule Field"));
  auto forest = area_title(0x4e00addaf434efe0);
  assert(forest && !std::strcmp(forest->text, "Kokiri Forest"));
  assert(!area_title(0x5f636842db6b66fa));
  pica::Draw d{};
  d.attributes = 1;
  d.attr[0] = {false, 3, 3, 2, 0, 0, {}};
  d.primitive = pica::Primitive::kTriangleStrip;
  d.count = 4;
  assert(compatible(d, AreaTitle, false));
  assert(!compatible(d, AreaTitle, true));
  assert(compatible(d, BossTitle, false) && !compatible(d, BossTitle, true));
  assert(!compatible(d, MenuTitle, false));
  assert(!compatible(d, Health, false));
  d.depth_test = true;
  assert(!compatible(d, AreaTitle, false));
  d.depth_test = false;
  d.primitive = pica::Primitive::kTriangles;
  d.count = 6;
  // On the upper map the game draws the current area as two triangles.
  assert(compatible(d, AreaTitle, false) && !compatible(d, AreaTitle, true));
  d.depth_write = true;
  assert(!compatible(d, AreaTitle, false));
  d.depth_write = false;
  d.count = 3;
  assert(!compatible(d, AreaTitle, false));
  d.count = 6;
  assert(compatible(d, ItemMenu, true) && !compatible(d, ItemMenu, false));
  assert(!compatible(d, BossTitle, false));
  assert(compatible(d, MenuTitle, false) && !compatible(d, MenuTitle, true));
  assert(compatible(d, FileMenu, true) && !compatible(d, FileMenu, false));

  const auto &p = pages[AreaTitle];
  assert(p.w == 256 && p.h == 32 && p.width == 1024 && p.height == 128);
  assert(std::size(area_titles) == 57);
  std::vector<uint8_t> dst(p.width * p.height * 4, 255);
  auto pixel = [&](int x, int y) { return &dst[4 * ((p.height - 1 - y) * p.width + x)]; };
  uint64_t previous = 0;
  for (const auto &label : area_titles) {
    assert(label.hash > previous && area_title(label.hash) == &label);
    previous = label.hash;
    assert(render_title(AreaTitle, &label, dst.data()));
    bool ink = false, outline = false, partial = false;
    int left = p.width, right = 0;
    for (int y = 0; y < p.height; ++y)
      for (int x = 0; x < p.width; ++x) {
        auto *q = pixel(x, y);
        assert(q[0] == q[1] && q[1] == q[2] && q[0] <= 220);
        if (!q[3]) {
          assert(!q[0]);
          continue;
        }
        assert(x && y && x < p.width - 1 && y < p.height - 1);
        left = std::min(left, x);
        right = std::max(right, x);
        ink |= q[0] == 220 && q[3] == 255;
        outline |= q[0] == 0 && q[3] == 255;
        partial |= q[3] < 255;
      }
    // The advance is centred. Asymmetric side bearings and overhanging
    // serifs can move the ink centre by one source texel.
    assert(ink && outline && partial && std::abs(left + right + 1 - p.width) <= 2 * scale);
  }

  // The first T in the US Temple of Time caption has a broad crossbar,
  // a narrow stem and flared feet. Sample the upload in screen order.
  auto temple = area_title(0xa52bbdf6cae311d5);
  assert(render_title(AreaTitle, temple, dst.data()));
  for (int x = 186; x <= 225; ++x) assert(pixel(x, 26)[0] == 220);
  assert(pixel(205, 72)[0] == 220 && !pixel(185, 72)[3]);
  assert(pixel(196, 72)[0] == 0 && pixel(196, 92)[0] == 220);
  assert(!render_title(AreaTitle, nullptr, dst.data()));
  assert(!render_title(AreaTitle, &boss_titles[0], dst.data()));
  assert(!render_title(BossTitle, temple, dst.data()));
  assert(!render_title(MenuTitle, temple, dst.data()));
}

static void boss_names() {
  const auto &p = pages[BossTitle];
  assert(p.w == 256 && p.h == 64 && p.width == 1024 && p.height == 256);
  assert(std::size(boss_titles) == 10);
  std::vector<uint8_t> dst(p.width * p.height * 4, 255);
  for (const auto &label : boss_titles) {
    assert(boss_title(label.hash) == &label && !area_title(label.hash));
    assert(!boss_title(label.hash ^ 1));
    assert(render_title(BossTitle, &label, dst.data()));
    int lines = 0;
    bool previous = false;
    for (int y = 0; y < p.height; ++y) {
      bool visible = false;
      for (int x = 0; x < p.width; ++x) {
        auto *q = &dst[4 * ((p.height - 1 - y) * p.width + x)];
        if (!q[3]) {
          assert(!q[0] && !q[1] && !q[2]);
          continue;
        }
        assert(x && y && x < p.width - 1 && y < p.height - 1);
        // The two lines in the US boss textures are separated at row 23.
        if (label.subtitle) assert(y < 23 * scale - 1 || y > 23 * scale);
        visible |= q[0] >= 220;
      }
      if (visible && !previous) ++lines;
      previous = visible;
    }
    assert(lines == (label.subtitle ? 2 : 1));
    assert(bool(label.subtitle) == (std::strcmp(label.text, "GANON") != 0));
  }
  // The I in BARINADE widens into wedge serifs at both ends.
  assert(render_title(BossTitle, boss_title(0xc3eab119c8903c36), dst.data()));
  auto ink = [&](int x, int y) { return dst[4 * ((p.height - 1 - y) * p.width + x)]; };
  assert(ink(431, 115) > 220 && ink(431, 160) == 0 && ink(431, 207) > 220);
  assert(ink(445, 160) > 220);
}

static void menu_art() {
  auto patch = [](Page page, int x, int y) -> const Cell & {
    const auto &p = pages[page];
    for (unsigned j = p.first; j < p.first + p.count; ++j)
      if (cells[j].x == x && cells[j].y == y) return cells[j];
    assert(false);
    return cells[0];
  };
  // Every label must keep its own transparent border, including the
  // descenders in Copy File, Options, Gerudo Valley and Kakariko Village.
  Page current = None;
  std::vector<uint32_t> atlas;
  auto word = [&](Page page, int x, int y, int w, int h, int factor = 3) {
    const auto &p = pages[page];
    if (page != current) {
      current = page;
      atlas.resize(p.width * p.height);
      assemble(p, cells, art, nullptr, reinterpret_cast<uint8_t *>(atlas.data()));
    }
    const auto &c = patch(page, x, y);
    assert(c.w == w && c.h == h && c.factor == factor);
    const auto *pixels = art + c.offset;
    w *= factor;
    h *= factor;
    bool light = false, dark = false;
    for (int j = 0; j < h; ++j) {
      auto *row = &atlas[(p.height - c.top - j - 1) * p.width + c.left];
      if (!c.ink.right) assert(std::equal(row, row + w, pixels + j * w));
      for (int i = 0; i < w; ++i) {
        auto v = pixels[j * w + i];
        if (!(v >> 24)) continue;
        assert(i && j && i < w - 1 && j < h - 1);
        if ((v >> 24) == 255) {
          light |= (v & 255) > 200;
          dark |= (v & 255) < 80;
        }
      }
    }
    assert(light && dark);
  };
  word(MenuTitle, 0, 0, 104, 32);
  word(MenuTitle, 0, 32, 128, 32);
  word(MenuTitle, 128, 32, 128, 32);
  word(MenuTitle, 104, 0, 120, 32);
  word(MenuTitle, 144, 128, 112, 32);
  for (int y : {64, 96, 128, 160}) word(MenuTitle, 0, y, 144, 32);
  for (int y : {88, 112, 136, 160}) word(DungeonMenu, 96, y, 157, 24);
  for (int x : {192, 352})
    for (int y : {184, 208, 232}) word(DungeonMenu, x, y, 157, 24);
  for (int y = 0; y < 220; y += 22) word(DungeonMenu, 64, y, 32, 22);
  for (int y = 0; y < 256; y += 32) {
    word(MapMenu, 416, y, 96, 32);
    if (y < 128) word(MapMenu, 320, y, 96, 32);
  }
  // The first I in ITEMS flares at the cap and the foot.
  const auto &title = patch(MenuTitle, 0, 0);
  const auto *items = art + title.offset;
  auto stem = [&](int row) {
    const auto *p = items + row * 104 * title.factor;
    return std::count_if(p + 15 * title.factor, p + 23 * title.factor, [](uint32_t v) { return (v & 255) > 170; });
  };
  assert(stem(7 * title.factor) > stem(14 * title.factor) && stem(21 * title.factor - 1) > stem(14 * title.factor));
  const auto &caption = patch(MenuTitle, 152, 176);
  assert(caption.w == 96 && caption.h == 9);
  const auto *label = art + caption.offset;
  unsigned opacity = 0;
  for (int i = 0; i < caption.w * caption.h * scale * scale; ++i)
    opacity = std::max(opacity, label[i] >> 24);
  assert(!label[0] && opacity && opacity < 255);
  const auto &back = patch(GearMenu, 200, 176);
  assert(patch(ItemMenu, 0, 220).offset == back.offset);
  assert(patch(DungeonMenu, 152, 0).offset == back.offset);
  assert(patch(FileMenu, 0, 112).offset == back.offset);
  assert(patch(OptionMenu, 0, 220).offset == back.offset);
  assert(patch(NameMenuPlain, 424, 40).offset != back.offset);
  assert(patch(OcarinaMenu, 56, 156).offset != back.offset);
  for (int i = 0; i < 5; ++i) word(OcarinaMenu, 392 + i * 24, 232, 19, 22, scale);
  assert(patch(MapMenu, 56, 240).h == 16 && patch(MapMenu, 112, 240).h == 16);
  for (int i = 0; i < 6; ++i) {
    const auto &key = patch(OcarinaMenu, 144 + i * 16, 160);
    assert(key.w == 16 && key.h == 16 && key.ink.right && !art[key.offset]);
  }
  // In the US action sheet the first column has Jump and the second
  // has Drop. The D fills a much wider top stroke than the J.
  auto top_ink = [&](int x, int y) {
    auto *row = art + patch(Actions, x, y).offset + 3 * scale * 64 * scale;
    return std::count_if(row, row + 64 * scale, [](uint32_t v) { return (v & 255) > 160; });
  };
  assert(top_ink(0, 184) > 0 && top_ink(0, 184) < top_ink(64, 148));
}

static void timestamps() {
  const auto &p = pages[Time];
  assert(p.width == 256 * time_scale && p.height == p.width && !packed(Time));
  assert(p.count == sizeof(time_symbols) - 1);
  for (unsigned i = 0; i < p.count; ++i) {
    const auto &glyph = cells[p.first + i];
    assert(glyph.w == 8 && glyph.h == 16 && glyph.factor == time_scale);
    auto *start = art + glyph.offset;
    assert(std::any_of(start, start + 8 * 16 * time_scale * time_scale,
                       [](uint32_t pixel) { return pixel >> 24; }));
  }
  std::vector<uint8_t> data(256 * 256);
  assert(time_glyph(data.data(), 511) == -1 && !time_page(data.data()));
  std::fill(data.begin(), data.end(), 0xf0);
  assert(time_glyph(data.data(), 0) == -1 && !time_page(data.data()));
  data.back() = 0;
  assert(time_glyph(data.data(), 511) == -2 && !time_page(data.data()));
  pica::Draw d{};
  d.attributes = 1;
  d.attr[0] = {false, 3, 3, 2, 0, 0, {}};
  d.primitive = pica::Primitive::kTriangleStrip;
  d.count = 94;
  assert(compatible(d, Time, true) && !compatible(d, Time, false));
}

static void sheets() {
  // Both USA Rev 1 Hyrule Field sheets have the same size and format.
  constexpr uint64_t world = 0x371286d9fa4a338d, clouds = 0xe8cb1d4b711bb5dd;
  pica::TexUnit t{};
  t.width = t.height = 256;
  t.format = pica::kTexETC1A4;
  assert(match_page(t, world) == None && match_page(t, clouds) == None);
  assert(match_page(t, 0xef33523f203938ef) == ItemMenu);
  assert(match_page(t, 0xc915059bc1a6889d) == None); // Field minimap
  t.format = pica::kTexETC1;
  assert(match_page(t, 0x2a8662cfd5a8365d) == None); // Leather
  t.format = pica::kTexETC1A4;
  t.width = t.height = 512;
  assert(match_page(t, 0xf4787e3f08bd45f3) == None); // All 112 inventory icons
  t.height = 256;
  assert(match_page(t, 0x2c7468ddf823d8ba) == OcarinaMenu);
  t.format = pica::kTexRGBA4;
  assert(match_page(t, 0x2c7468ddf823d8ba) == None);
}

static void minimaps() {
  pica::TexUnit t{};
  t.width = t.height = 128;
  auto check = [&](auto &maps, unsigned format, Page expected) {
    assert(std::is_sorted(std::begin(maps), std::end(maps)));
    assert(std::adjacent_find(std::begin(maps), std::end(maps)) == std::end(maps));
    for (auto hash : maps) {
      t.format = format;
      assert(match_page(t, hash) == expected);
      t.format = format == pica::kTexRGBA4 ? pica::kTexETC1A4 : pica::kTexRGBA4;
      assert(match_page(t, hash) == None);
    }
  };
  uint64_t previous = 0;
  for (const auto &field : field_maps) {
    assert(previous < field.hash);
    previous = field.hash;
    FieldStyle style = FieldStyle::Standard;
    t.format = pica::kTexETC1A4;
    assert(match_page(t, field.hash, &style) == FieldMap && style == field.style);
    t.format = pica::kTexRGBA4;
    assert(match_page(t, field.hash) == None);
  }
  check(dungeon_etc, pica::kTexETC1A4, RoomMap);
  check(dungeon_rgba, pica::kTexRGBA4, RoomMap);
  auto style = [](uint64_t hash) {
    FieldStyle result{};
    assert(match_minimap(pica::kTexETC1A4, hash, &result) == FieldMap);
    return result;
  };
  assert(style(0xa9776efd1b474deb) == FieldStyle::Kokiri);
  assert(style(0x120b6ea57cd1f2ce) == FieldStyle::Lake);
  assert(style(0x43cb209007ecc370) == FieldStyle::DrainedLake);
  assert(style(0xdc2ec7bf349d3bd7) == FieldStyle::Area17);
  assert(style(0xf0ab786e9bfd493b) == FieldStyle::Dark);
  assert(style(0xabe67739a9727ed8) == FieldStyle::Maze);
  assert(style(0x29a1ddc058f1fc55) == FieldStyle::Paths);
  assert(style(0xac997991a5162976) == FieldStyle::Mixed);
  assert(style(0xcb0f88683e902ffd) == FieldStyle::Area18);
  assert(style(0xc915059bc1a6889d) == FieldStyle::Standard);
  t.format = pica::kTexETC1A4;
  assert(match_page(t, 0xc915059bc1a6889d) == FieldMap);
  assert(match_page(t, 0x8cc4c928d990f772) == RoomMap);
  assert(match_page(t, 0xfb83907ed1116325) == None); // Empty room
  t.format = pica::kTexRGBA4;
  assert(match_page(t, 0x674d3f2813eecfb6) == RoomMap);
  assert(match_page(t, 0x7c364b215830c087) == Keys);
  assert(match_page(t, 0x08e013bef2242eeb) == None); // Same-size menu floor
  for (Page page : {FieldMap, RoomMap}) {
    assert(!packed(page) && !pages[page].count);
    pica::Draw d{};
    d.attributes = 1;
    d.attr[0] = {false, 3, 3, 2, 0, 0, {}};
    d.primitive = pica::Primitive::kTriangles;
    d.count = 6;
    assert(compatible(d, page, false) && !compatible(d, page, true));
    d.depth_test = true;
    assert(!compatible(d, page, false));
    d.depth_test = false;
    d.count = 12;
    assert(!compatible(d, page, false));
  }
}

static Triangle mapped(Page page, int x, int y, int w, int h) {
  const auto &p = pages[page];
  float uv[3][2] = {{float(x) / p.w, 1 - float(y) / p.h},
                    {float(x + w) / p.w, 1 - float(y) / p.h},
                    {float(x) / p.w, 1 - float(y + h) / p.h}};
  auto *v = reinterpret_cast<uint8_t *>(uv);
  remap(p, cells, v, 3, sizeof uv[0]);
  return Triangle(v, sizeof uv[0], p.width, p.height);
}

static void map_arrows() {
  const auto &p = pages[Actions];
  std::vector<uint32_t> atlas(p.width * p.height);
  assemble(p, cells, art, nullptr, reinterpret_cast<uint8_t *>(atlas.data()));
  for (int row : {0, 16}) {
    auto t = mapped(Actions, 0, row, 16, 16);
    constexpr int side = 16 * scale;
    assert(std::abs(t.right - t.left - side) < .001f);
    assert(std::abs(t.bottom - t.top - side) < .001f);
    auto pixel = [&](int x, int y) {
      return atlas[(p.height - 1 - std::lround(t.top) - y) * p.width + std::lround(t.left) + x];
    };
    double area = 0, cx = 0, cy = 0;
    for (int y = 0; y < side; ++y) {
      for (int x = 0; x < side; ++x) {
        double a = (pixel(x, y) >> 24) / 255.;
        if (x < 4 * scale || x >= 12 * scale || y < 3 * scale || y >= 11 * scale) assert(!a);
        area += a;
        cx += a * (x + .5);
        cy += a * (y + .5);
      }
    }
    // Coverage and centre of mass of the US Rev 1 RGBA4 arrows.
    assert(std::abs(area / (scale * scale) - 26.4) < .2);
    assert(std::abs(cx / area / scale - 8) < .05 && std::abs(cy / area / scale - 8.41) < .05);
    auto tip = pixel(side / 2, 5 * scale), base = pixel(side / 2, 10 * scale);
    assert((tip >> 24) == 255 && (base >> 24) == 255 && (base & 255) >= 220);
    assert((tip >> 16 & 255) > (base >> 16 & 255));
    assert(row == 0 ? (base >> 8 & 255) >= 130 : (base >> 8 & 255) == 0);
  }
}

// These guest UVs must sample the copy of the original sheet, including
// the three staff strips and the icon next to the B action.
static void original_regions() {
  auto original = [](Page page, int x, int y, int w, int h) {
    auto t = mapped(page, x, y, w, h);
    assert(std::abs(t.left - x - 1) < .001f && std::abs(t.top - y - 1) < .001f);
    assert(std::abs(t.right - x - w - 1) < .001f && std::abs(t.bottom - y - h - 1) < .001f);
  };
  for (int y : {0, 16, 32, 48, 64}) original(Health, 240, y, 12, 12);
  for (int y : {0, 24}) original(Health, 488, y, 24, 24);
  original(Health, 128, 96, 18, 18);
  original(Health, 128, 160, 26, 27);
  original(Health, 64, 0, 52, 52);
  for (int y : {56, 96}) original(Health, 472, y, 32, 32);
  original(Health, 70, 56, 1, 38);
  original(Actions, 0, 32, 16, 16);
  original(Actions, 16, 0, 16, 8);
  for (int x : {0, 32, 64, 96}) original(Keys, x, 0, 32, 32);
  original(GearMenu, 160, 0, 44, 44);
  original(ItemMenu, 0, 200, 64, 16);
  original(OcarinaMenu, 232, 0, 273, 157);
  original(OcarinaMenu, 56, 192, 48, 64);
  original(OcarinaMenu, 103, 192, 1, 64);
  original(OcarinaMenu, 104, 192, 32, 64);
  original(OcarinaMenu, 0, 192, 52, 32);
  original(OcarinaMenu, 328, 216, 56, 32);
  original(OcarinaMenu, 456, 168, 46, 46);
  for (int i = 0; i < 12; ++i) original(OcarinaMenu, i % 3 * 64, i / 3 * 40, 64, 36);
}

// Use distinct colours and alpha values to expose any replacement of
// the original texture or its border, even in a mixed button sprite.
static void mixed_pages() {
  for (int page = Actions; page < Count; ++page) {
    if (!packed(Page(page))) continue;
    const auto &p = pages[page];
    assert(p.width * p.height * 4 <= 8 << 20);
    std::vector<uint32_t> src(p.w * p.h), dst(p.width * p.height);
    for (unsigned i = 0; i < src.size(); ++i) src[i] = 0x10203040u + 992393u * i;
    assemble(p, cells, art, reinterpret_cast<const uint8_t *>(src.data()),
             reinterpret_cast<uint8_t *>(dst.data()));
    auto pixel = [&](int x, int y) { return dst[(p.height - 1 - y) * p.width + x]; };
    auto guest = [&](int x, int y) { return src[(p.h - 1 - y) * p.w + x]; };
    for (int y = 0; y < p.h; ++y)
      for (int x = 0; x < p.w; ++x) assert(pixel(x + 1, y + 1) == guest(x, y));
    for (unsigned i = p.first; i < p.first + p.count; ++i) {
      const auto &c = cells[i];
      for (unsigned j = p.first; j < i; ++j) {
        const auto &d = cells[j];
        assert(c.left + c.w * c.factor + 2 <= d.left || d.left + d.w * d.factor + 2 <= c.left ||
               c.top + c.h * c.factor + 2 <= d.top || d.top + d.h * d.factor + 2 <= c.top);
      }
      if (!c.ink.right) continue;
      assert(c.factor == 3);
      for (int y = 0; y < c.h; ++y) {
        for (int x = 0; x < c.w; ++x) {
          auto inside = [&](Box b) {
            if (b.fill == Fill::Keyboard || b.fill == Fill::Accents)
              b = keyboard_box(b.fill == Fill::Keyboard, c.y / 166, x, y);
            return x >= b.left && x < b.right && y >= b.top && y < b.bottom;
          };
          unsigned u = 3 * x + 1, v = 3 * y + 1;
          auto text = art[c.offset + v * 3 * c.w + u];
          auto sample = pixel(c.left + u, c.top + v);
          if ((text >> 24) == 255) assert(sample == text);
          if (!(text >> 24) && !inside(c.ink) && !inside(c.second))
            assert(sample == guest(c.x + x, c.y + y));
        }
      }
    }
  }
}

int main() {
  lower_backdrops();
  titles();
  boss_names();
  menu_art();
  timestamps();
  sheets();
  minimaps();
  map_arrows();
  original_regions();
  mixed_pages();
}
