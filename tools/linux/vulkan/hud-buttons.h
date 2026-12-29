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
  void disk(double x, double y, double r) { cairo_arc(c, x, y, r, 0, 6.28318530718); }
  void type(const char *label, double x, double y, double w, double h, bool gold = false) {
    cairo_select_font_face(c, "Nimbus Sans", 0, gold ? 1 : 0);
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
    outline(gold ? 2.45 : 4.22, 0x000000, .4);
    outline(gold ? 1.95 : 3.64, 0x040505);
    outline(gold ? .05 : .24, gold ? 0xffeb01 : 0xffffff);
    paint(gold ? 0xffef00 : 0xffffff);
    cairo_fill(c);
  }
  void button(bool primary) {
    const double r = primary ? 18. : 23., x = primary ? 19. : 24., y = x;
    // The top catches the light through the glass. Leave the lower
    // half transparent enough for the scene to show behind the item.
    disk(x, y, r);
    fade(0, y - r, 0, y + r,
         {{0, 0x929192, .54},
          {.18, 0xc3c2c0, .39},
          {.42, 0x818082, .28},
          {.65, 0x434146, .23},
          {1, 0x0d0e0e, .46}});
    cairo_fill(c);
    // Outer bevel and the narrow reflection just inside the rim.
    disk(x, y + .24, r - .52);
    cairo_set_line_width(c, 1.67);
    fade(x - r * .34, y - r, x + r * .34, y + r,
         {{0, 0x18181a, .72}, {.38, 0x3e3d40, .49}, {.66, 0x2d2c2f, .43}, {1, 0x020204, .84}});
    cairo_stroke(c);
    disk(x, y, r - .78);
    cairo_set_line_width(c, .83);
    fade(0, y - r, 0, y + r, {{0, 0xffffff, .62}, {.51, 0xa2a0a5, .4}, {1, 0x414044, .24}});
    cairo_stroke(c);
    disk(x, y, r - 1.91);
    cairo_set_line_width(c, 1.13);
    fade(x, y - r, x, y + r,
         {{0, 0xadadae, .51},
          {.29, 0xe9e9eb, .65},
          {.55, 0xbfbebf, .71},
          {.80, 0xd8d7dc, .76},
          {1, 0xcbcbcf, .86}});
    cairo_stroke(c);
    cairo_save(c);
    disk(x, y, r - 2.45);
    cairo_clip(c);
    cairo_translate(c, x - .16 * r, y - .64 * r);
    cairo_rotate(c, -.41);
    cairo_scale(c, .77 * r, .38 * r);
    auto sheen = cairo_pattern_create_radial(0, 0, 0, 0, 0, 1);
    cairo_pattern_add_color_stop_rgba(sheen, 0, 1, 1, 1, .74);
    cairo_pattern_add_color_stop_rgba(sheen, .44, 1, 1, 1, .48);
    cairo_pattern_add_color_stop_rgba(sheen, 1, 1, 1, 1, 0);
    cairo_set_source(c, sheen);
    cairo_pattern_destroy(sheen);
    cairo_paint(c);
    cairo_restore(c);
    if (primary)
      type("A", 14.93, 3.64, 8.16, 7.16, true);
    else
      type("B", 20.86, 4.77, 6.47, 7.53, true);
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

static void buttons() {
  cell(Actions, 64, 0, 38, 38, [](cairo_t *c) { Ink{c}.button(true); });
  cell(Actions, 16, 8, 48, 48, [](cairo_t *c) { Ink{c}.button(false); });
  // English action sheet, US Rev 1. Its three columns start at row 94.
  // Fit the face inside the measured ink box, leaving room for the outline.
  struct Word {
    const char *text;
    double left, width, height;
  };
  static constexpr Word labels[] = {
      {"Attack", 9.2, 45.6, 11.8}, {"Check", 10, 45, 11.85},      {"Enter", 13, 39, 12},
      {"Return", 5, 53, 12},       {"Open", 13, 39, 14},          {"Drop", 12, 42, 14},
      {"Decide", 7, 50, 12},       {"Dive", 16, 33, 12},          {"Faster", 6.8, 51, 11.75},
      {"Throw", 7.4, 50, 11.85},   {"Navi", 15, 33, 12},          {"Climb", 11, 42, 12},
      {"Jump", 14, 36, 14},        {"Down", 9, 43, 12},           {"Save", 13, 39, 12},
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
  // The game rotates two independent markers over the map.
  for (bool red : {false, true}) {
    cell(Actions, 0, red ? 16 : 0, 16, 16, [=](cairo_t *c) {
      Ink i{c};
      i.move(8, 3.54);
      i.line(11.33, 11.02);
      i.line(4.67, 11.02);
      cairo_close_path(c);
      i.outline(.46, 0x2f1a0a, .46);
      if (red)
        i.fade(0, 4.9, 0, 11, {{0, 0xff9b9b}, {.61, 0xff0000}, {1, 0xde0000}});
      else
        i.fade(0, 4.9, 0, 11, {{0, 0xffff7c}, {.25, 0xffff00}, {1, 0xff8900}});
      cairo_fill(c);
    });
  }
}
} // namespace hud_art
