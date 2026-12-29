#pragma once
// Menu titles and map labels in guest texture coordinates.
namespace hud_art::menu {

// All labels on each sheet are resident together. At 4x the Deku Tree
// replay crosses the 32 MiB texture eviction threshold on opening Map.
constexpr int label_scale = 3;

// Match the mixed-case title's ink width and cap height. Descenders
// extend below the baseline, as on the area cards.
static serif::Line label(const char *text, double x, double y, double w, double h,
                         double extra_space = 0) {
  auto line = serif::layout(text, extra_space).line;
  double left = line.front().left;
  double sx = w / (line.back().left + line.back().width - left);
  double sy = h / 17.67;
  for (auto &glyph : line) {
    glyph.left = x + (glyph.left - left) * sx;
    glyph.width *= sx;
    glyph.top = y + (glyph.top - 5.66) * sy;
    glyph.height_scale *= sy;
  }
  return line;
}

static void titles() {
  // The US inventory plaques use wider, individually spaced capitals.
  // Positions here are relative to the start of each tile.
  struct Span { double left, width; };
  auto title = [](const char *text, std::initializer_list<Span> spans) {
    serif::Line line;
    if (std::strlen(text) != spans.size()) fail("wrong inventory letter count");
    for (auto [x, w] : spans) line.push_back({*text++, x, w, 7, 14. / 24});
    return line;
  };
  over(MenuTitle, 0, 0, 104, 32, {12, 4, 92, 24, Fill::Plaque}, [&](cairo_t *c) {
    auto line = title("ITEMS", {{15.55, 6.40}, {24.25, 13.90}, {40.55, 12.70},
                                {54.30, 20.40}, {75.60, 12.30}});
    serif::draw_line(c, line, 1.8, 0xffffff);
  });
  over(MenuTitle, 0, 32, 128, 32, {30, 4, 98, 24, Fill::Plaque}, [&](cairo_t *c) {
    auto line = title("GEAR", {{33.25, 16.10}, {49.85, 12.15}, {60.95, 18.80}, {79.20, 15.70}});
    serif::draw_line(c, line, 1.8, 0xffffff);
  });
  over(MenuTitle, 128, 32, 128, 32, {33, 4, 94, 24, Fill::Plaque}, [&](cairo_t *c) {
    auto line = title("MAP", {{36.80, 20.40}, {57.20, 19.65}, {78, 12.60}});
    serif::draw_line(c, line, 1.8, 0xffffff);
  });
  struct Heading {
    const char *text;
    int x, y, w, center, width, ink;
    double top = 7, height = 14;
  };
  constexpr Heading headings[] = {
      {"Save", 104, 0, 120, 62, 80, 57, 8},
      {"Enter Name", 0, 64, 144, 72, 138, 123},
      {"Erase File", 0, 96, 144, 72, 138, 121},
      {"Copy File", 0, 128, 144, 72, 138, 119, 5.9, 13.4},
      {"Options", 144, 128, 112, 56, 109, 96, 5.9, 13.4},
      {"Select File", 0, 160, 144, 72, 138, 120},
  };
  for (const auto &t : headings) {
    int half = t.width / 2 - 3;
    Box area{t.center - half, 4, t.center + half, t.height < 14 ? 27 : 24, Fill::Plaque};
    over(MenuTitle, t.x, t.y, t.w, 32, area, [&](cairo_t *c) {
      auto text = label(t.text, t.center - t.ink / 2., t.top, t.ink, t.height);
      serif::draw_line(c, text, 1.8, 0xffffff);
    });
  }

  // On the map ribbon only the area name uses the title face. The small
  // caption above it is a separate, translucent sans-serif cell.
  cell(MenuTitle, 152, 176, 96, 9, [](cairo_t *c) {
    Ink pen{c};
    pen.label_path("CURRENT LOCATION", 5, 2, 86, 6.1, true);
    pen.paint(0x392412, .8);
    cairo_fill(c);
  });
}

static void dungeon_labels() {
  // The US dungeon menu draws 157 texels even for the short titles.
  // Keep the blank space on the right, and the warm outline on the left.
  struct Name {
    const char *text;
    int x, y, left, top, width;
  };
  constexpr Name names[] = {
      {"Inside the Deku Tree", 96, 88, 5, 7, 127},
      {"Dodongo's Cavern", 96, 112, 8, 5, 113},
      {"Inside Jabu-Jabu's Belly", 96, 136, 5, 6, 127},
      {"Forest Temple", 96, 160, 11, 6, 107},
      {"Fire Temple", 192, 184, 18, 6, 94},
      {"Water Temple", 192, 208, 9, 6, 112},
      {"Spirit Temple", 192, 232, 13, 5, 106},
      {"Shadow Temple", 352, 184, 12, 6, 105},
      {"Bottom of the Well", 352, 208, 9, 6, 114},
      {"Ice Cavern", 352, 232, 28, 6, 74},
  };
  for (const auto &t : names)
    cell<label_scale>(DungeonMenu, t.x, t.y, 157, 24, [&](cairo_t *c) {
      auto text = label(t.text, t.left, t.top, t.width, 11, 1.65);
      serif::draw_line(c, text, 1.8, 0xfffcf4, 0x412b12);
    });

  constexpr const char *floors[] = {"5F", "4F", "3F", "2F", "1F", "B1", "B2", "B3", "B4", "B5"};
  for (int i = 0; i < std::ssize(floors); ++i)
    cell<label_scale>(DungeonMenu, 64, i * 22, 32, 22, [&](cairo_t *c) {
      Ink pen{c};
      pen.label_path(floors[i], 6, 4, 20, 13, true);
      pen.outline(3.7, 0x000000);
      pen.paint(0xdfdfdf);
      cairo_fill(c);
    });
}

static void world_labels() {
  // World map pins have their own sans-serif labels, left-aligned
  // beside the skull. The same 96x32 cell holds one or two lines.
  struct Place {
    const char *first, *second;
    int first_width, second_width;
  };
  constexpr Place places[] = {
      {"Haunted", "Wasteland", 60, 76}, {"Gerudo's", "Fortress", 65, 62},
      {"Gerudo", "Valley", 53, 44},      {"Lake Hylia", nullptr, 73, 0},
      {"Lon Lon", "Ranch", 61, 46},     {"Market", nullptr, 53, 0},
      {"Hyrule", "Field", 49, 35},       {"Death", "Mountain", 43, 68},
      {"Kakariko", "Village", 62, 48},  {"Lost", "Woods", 33, 52},
      {"Kokiri", "Forest", 39, 46},      {"Zora's", "Domain", 47, 53},
  };
  for (int i = 0; i < std::ssize(places); ++i)
    cell<label_scale>(MapMenu, i < 8 ? 416 : 320, i % 8 * 32, 96, 32, [&](cairo_t *c) {
      const auto &p = places[i];
      Ink pen{c};
      auto row = [&](const char *text, int width, double top) {
        double height = std::strpbrk(text, "gy") ? 12.1 : 10.8;
        pen.label_path(text, 11, top, width, height, true);
        pen.outline(3.75, 0x000000);
        pen.paint(0xffffff);
        cairo_fill(c);
      };
      row(p.first, p.first_width, p.second ? 3.35 : 10.8);
      if (p.second) row(p.second, p.second_width, 17.3);
    });
}

static void draw() {
  titles();
  dungeon_labels();
  world_labels();
}
} // namespace hud_art::menu
