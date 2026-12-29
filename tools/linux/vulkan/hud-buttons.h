#pragma once
// Action buttons and legends in the guest sprite coordinate system.
namespace hud_art {
struct Stop {
  double at;
  unsigned col;
  double alpha = 1.;
};
struct Ink {
  cairo_t *c;
  void paint(unsigned col, double a = 1) {
    cairo_set_source_rgba(c, (col >> 16 & 255) / 255., (col >> 8 & 255) / 255., (col & 255) / 255.,
                          a);
  }
  void fade(double x, double y, double x2, double y2, std::initializer_list<Stop> stops) {
    auto p = cairo_pattern_create_linear(x, y, x2, y2);
    for (auto [at, col, a] : stops)
      cairo_pattern_add_color_stop_rgba(p, at, (col >> 16 & 255) / 255., (col >> 8 & 255) / 255.,
                                        (col & 255) / 255., a);
    cairo_set_source(c, p);
    cairo_pattern_destroy(p);
  }
  void outline(double w, unsigned col, double opacity = 1) {
    cairo_set_line_width(c, w);
    paint(col, opacity);
    cairo_stroke_preserve(c);
  }
  void move(double x, double y) { cairo_move_to(c, x, y); }
  void line(double x, double y) { cairo_line_to(c, x, y); }
  void curve(double a, double b, double d, double e, double x, double y) {
    cairo_curve_to(c, a, b, d, e, x, y);
  }
  void label_path(const char *label, double x, double y, double w, double h, bool bold) {
    cairo_select_font_face(c, "Nimbus Sans", 0, bold ? 1 : 0);
    cairo_set_font_size(c, 128);
    double a, b, d, e;
    move(0, 0);
    cairo_text_path(c, label);
    cairo_path_extents(c, &a, &b, &d, &e);
    cairo_new_path(c);
    if (!(d > a && e > b))
      fail("empty button label");
    cairo_save(c);
    cairo_translate(c, x, y);
    cairo_scale(c, w / (d - a), h / (e - b));
    move(-a, -b);
    cairo_text_path(c, label);
    cairo_restore(c);
  }
  void type(const char *label, double x, double y, double w, double h, bool gold = false) {
    label_path(label, x, y, w, h, gold);
    outline(gold ? 2.45 : 4.22, 0x000000, .4);
    outline(gold ? 1.95 : 3.64, 0x040505);
    outline(gold ? .05 : .24, gold ? 0xffeb01 : 0xffffff);
    paint(gold ? 0xffef00 : 0xffffff);
    cairo_fill(c);
  }
  void roman(bool two) {
    double l = two ? 2.05 : 4.1, r = two ? 10.95 : 8.9;
    for (double x : {l + 2.35, r - 2.35}) {
      cairo_rectangle(c, x - .72, 2.4, 1.44, 8.1);
    }
    cairo_rectangle(c, l, 2, r - l, 1.35);
    cairo_rectangle(c, l, 9.65, r - l, 1.35);
    outline(2.4, 0x000000);
    paint(0xffed00);
    cairo_fill(c);
  }
};

// Both minimap arrows on the US Rev 1 action sheet rotate about the
// centre of a 16x16 cell. Fit the triangle to the original alpha coverage
// (26.4 square texels, centroid at 8, 8.41). Keep the margins clear.
static void map_arrows() {
  for (bool red : {false, true}) {
    cell(Actions, 0, red ? 16 : 0, 16, 16, [red](cairo_t *c) {
      Ink pen{c};
      pen.move(8, 3.25);
      pen.line(11.4, 11);
      pen.line(4.6, 11);
      cairo_close_path(c);
      if (red)
        pen.fade(0, 4.5, 0, 10.5, {{0, 0xff9999}, {.5, 0xff3333}, {4./6, 0xff0000},
                                   {5./6, 0xff0000}, {1, 0xdd0000}});
      else
        pen.fade(0, 4.5, 0, 10.5, {{0, 0xffff77}, {1./6, 0xffff77}, {2./6, 0xffff00},
                                   {.5, 0xffee00}, {4./6, 0xffcc00}, {5./6, 0xff9900},
                                   {1, 0xff8800}});
      cairo_fill(c);
    });
  }
}

static void buttons() {
  over(Actions, 64, 0, 38, 38, {14, 2, 25, 12, Fill::Glass}, [](cairo_t *c) {
    Ink{c}.type("A", 14.93, 3.64, 8.16, 7.16, true);
  });
  over(Actions, 16, 8, 48, 48, {20, 4, 29, 13, Fill::Glass}, [](cairo_t *c) {
    Ink{c}.type("B", 20.86, 4.77, 6.47, 7.53, true);
  });
  // English action sheet, US Rev 1. Its three columns start at row 94.
  // Fit the face inside the measured ink box, leaving room for the outline.
  struct Word {
    const char *text;
    double left, width, height;
  };
  static constexpr Word labels[] = {
      {"Attack", 9.2, 45.6, 11.8}, {"Check", 10, 45, 11.85},      {"Enter", 13, 39, 12},
      {"Return", 5, 53, 12},       {"Open", 13, 39, 14},          {"Jump", 12, 42, 14},
      {"Decide", 7, 50, 12},       {"Dive", 16, 33, 12},          {"Faster", 6.8, 51, 11.75},
      {"Throw", 7.4, 50, 11.85},   {"Navi", 15, 33, 12},          {"Climb", 11, 42, 12},
      {"Drop", 14, 36, 14},        {"Down", 9, 43, 12},           {"Save", 13, 39, 12},
      {"Talk", 14, 34, 12},        {"Next", 14, 37, 12},          {"Grab", 14, 37, 12},
      {"Quit", 16, 32, 13},        {"Put Away", 2.7, 58.8, 13.8}, {"Reel", 15, 33, 12},
      {"Swap", 8.8, 46, 14},       {"Equip", 11, 43, 14}};
  int index = 0;
  for (auto [s, l, w, h] : labels) {
    cell(Actions, 64 * (index / 9), 94 + 18 * (index % 9), 64, 18,
         [&](cairo_t *c) { Ink{c}.type(s, l, 2, w, h); });
    ++index;
  }
  for (bool two : {false, true}) {
    cell(Keys, two ? 82 : 66, 34, 13, 13, [=](cairo_t *c) { Ink{c}.roman(two); });
    cell(Health, 160, two ? 192 : 128, 13, 13, [=](cairo_t *c) { Ink{c}.roman(two); });
  }
  for (int n = 0; n < 3; ++n) {
    const char *label = n == 0 ? "X" : n == 1 ? "Y" : "B";
    cell(Keys, 66 + 16 * n, 50, 13, 13,
         [=](cairo_t *c) { Ink{c}.type(label, n == 2 ? 2.5 : 2, 2, n == 2 ? 8 : 9, 9, true); });
    cell(Health, 160, 144 + 16 * n, 11, 11, [=](cairo_t *c) {
      Ink{c}.type(label, n == 2 ? 2 : 1.3, 1.35, n == 2 ? 7 : 8.4, 8.3, true);
    });
  }
}

static void fill_legend(cairo_t *c, double y, double h) {
  Ink pen{c};
  pen.outline(4.65, 0, .28);
  pen.outline(3.66, 0x040505);
  pen.outline(.33, 0xffffff);
  pen.fade(0, y, 0, y + h, {{0, 0xfffffd}, {.5, 0xffffff}, {1, 0xedece9}});
  cairo_fill(c);
}

static void legend(cairo_t *c, const char *text, double x, double y, double w, double h) {
  Ink{c}.label_path(text, x, y, w, h, true);
  fill_legend(c, y, h);
}

static void controls() {
  // The eye and camera are separate from the ink on the last rows.
  for (int i = 0; i < 3; ++i)
    over(Health, i == 2 ? 176 : 128, i ? 48 : 0, 48, 48, {0, 30, 48, 48, Fill::Clear},
         [i](cairo_t *c) {
           if (i == 2) legend(c, "BACK", 7, 32, 35, 9);
           else legend(c, "VIEW", 7.85, 32.10, 32.3, 9.44);
         });

  auto b = [](cairo_t *c, double y) {
    Ink pen{c};
    pen.label_path("B", 23.55, y, 5.02, 6.2, true);
    pen.paint(0x302b22);
    cairo_fill(c);
  };
  auto back = [&](cairo_t *c, bool quit = false) {
    b(c, 10.25);
    if (quit) legend(c, "Quit", 13.8, 21.85, 24.3, 10.1);
    else legend(c, "BACK", 9.05, 22.05, 33.9, 8.95);
  };
  constexpr Box word{7, 20, 45, 33, Fill::Across}, badge{23, 10, 29, 17, Fill::Across};
  over(GearMenu, 200, 176, 56, 36, word, back, badge);
  // Only the lettering is shared. Each sheet supplies its own plate.
  auto key = sprites[GearMenu].back();
  struct Placement { Page page; int x, y; };
  constexpr Placement copies[] = {
      {ItemMenu, 0, 220}, {DungeonMenu, 152, 0}, {FileMenu, 0, 112},
      {HintMenu, 336, 0}, {OptionMenu, 0, 220}, {NameMenu, 424, 40}, {GuideMenu, 320, 180},
  };
  for (auto [page, x, y] : copies) {
    key.x = x;
    key.y = y;
    sprites[page].push_back(key);
  }
  over(NameMenuPlain, 424, 40, 56, 36, {9, 10, 47, 24, Fill::Across},
       [](cairo_t *c) { legend(c, "BACK", 12, 12.4, 32, 9.3); });
  over(OcarinaMenu, 56, 156, 56, 36, {11, 20, 41, 34, Fill::Across},
       [&](cairo_t *c) { back(c, true); }, badge);
  // The map uses three strips. The first four rows contain no letters.
  over(MapMenu, 56, 240, 56, 16, {23, 6, 29, 13, Fill::Across},
       [&](cairo_t *c) { b(c, 6.25); });
  over(MapMenu, 112, 240, 56, 16, {7, 0, 45, 13, Fill::Across},
       [](cairo_t *c) { legend(c, "BACK", 9.05, 2.05, 33.9, 8.95); });

  struct Tab { const char *label; double x, y, w, h; };
  constexpr Tab tabs[] = {
      {"GEAR", 10.05, 11.92, 40.86, 10.73},
      {"MAP", 15.32, 12.05, 31.72, 10.5},
      {"ITEMS", 8.13, 11.86, 44.38, 10.8},
  };
  for (int i = 0; i < 3; ++i) {
    const auto &t = tabs[i];
    over(Health, 64, 128 + i * 40, 60, 36, {6, 9, 54, 26}, [&](cairo_t *c) {
      legend(c, t.label, t.x, t.y, t.w, t.h);
    });
  }
  // In the open menu the active tab is wider and taller. All four
  // sheets share the same six faces, at different source coordinates.
  struct Menu {
    Page page;
    int selected;
    struct { int x, y; } origin[3];
  };
  constexpr Menu menus[] = {
      {GearMenu, 0, {{184, 214}, {264, 222}, {328, 222}}},
      {ItemMenu, 2, {{138, 188}, {138, 222}, {64, 214}}},
      {MapMenu, 1, {{360, 128}, {344, 214}, {352, 176}}},
      {DungeonMenu, 1, {{64, 222}, {118, 211}, {200, 40}}},
  };
  Cell drawn[3][2]{};
  for (const auto &menu : menus) {
    for (int i = 0; i < 3; ++i) {
      auto [x, y] = menu.origin[i];
      bool active = menu.selected == i;
      auto &saved = drawn[i][active];
      if (saved.w) {
        auto copy = saved;
        copy.x = x;
        copy.y = y;
        sprites[menu.page].push_back(copy);
        continue;
      }
      const auto &t = tabs[i];
      int w = active ? 72 : 54, h = active ? 42 : 34;
      auto label = [&](cairo_t *c) {
        double width = std::min(t.w, w - 10.);
        legend(c, t.label, (w - width) / 2, t.y, width, t.h);
      };
      // The selected ITEMS legend extends two texels past centre on the
      // right. Cover the full source outline before centring the new text.
      constexpr int margins[2][3] = {{4, 9, 3}, {13, 17, 9}};
      int margin = margins[active][i];
      over(menu.page, x, y, w, h, {margin, 9, w - margin, active ? 26 : 27}, label);
      saved = sprites[menu.page].back();
    }
  }
}
} // namespace hud_art
