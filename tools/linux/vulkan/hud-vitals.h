#pragma once

// Host artwork for the health display and counters. All coordinates are
// relative to the upper left of one cell in the original atlas.
namespace hud_art {
namespace {
struct VitalPen {
  cairo_t *c;

  struct Point {
    double x, y;
  };
  struct Stop {
    double t;
    unsigned rgb;
    double a = 1;
  };

  static double channel(unsigned rgb, unsigned shift) {
    return ((rgb >> shift) & 255) / 255.;
  }

  void move(double x, double y) const { cairo_move_to(c, x, y); }
  void line(double x, double y) const { cairo_line_to(c, x, y); }
  void curve(double a, double b, double d, double e, double x, double y) const {
    cairo_curve_to(c, a, b, d, e, x, y);
  }

  void solid(unsigned rgb, double alpha = 1) const {
    cairo_set_source_rgba(c, channel(rgb, 16), channel(rgb, 8), channel(rgb, 0), alpha);
  }

  void paint(cairo_pattern_t *p, std::initializer_list<Stop> stops) const {
    for (auto [t, rgb, a] : stops)
      cairo_pattern_add_color_stop_rgba(p, t, channel(rgb, 16), channel(rgb, 8), channel(rgb, 0),
                                        a);
    cairo_set_source(c, p);
    cairo_pattern_destroy(p);
  }

  void linear(double x, double y, double x2, double y2, std::initializer_list<Stop> stops) const {
    paint(cairo_pattern_create_linear(x, y, x2, y2), stops);
  }

  void flash(double x, double y, double rx, double ry, double angle,
             std::initializer_list<Stop> stops) const {
    cairo_save(c);
    cairo_translate(c, x, y);
    cairo_rotate(c, angle);
    cairo_scale(c, rx, ry);
    paint(cairo_pattern_create_radial(0, 0, 0, 0, 0, 1), stops);
    cairo_paint(c);
    cairo_restore(c);
  }

  void facet(std::initializer_list<Point> points) const {
    auto p = points.begin();
    move(p->x, p->y);
    for (++p; p != points.end(); ++p) line(p->x, p->y);
    cairo_close_path(c);
    cairo_fill(c);
  }

  // Broad shoulders and a rounded point keep the white rim visible on
  // both the resting and the enlarged, beating heart.
  void heart(int quarters) const {
    move(6, .93);
    curve(5.31, .19, 4.65, .02, 3.64, .02);
    curve(1.38, .02, .04, 1.33, .04, 3.58);
    curve(.04, 5.86, .24, 6.47, 1.56, 7.90);
    line(5.13, 11.58);
    curve(5.65, 12.12, 6.35, 12.12, 6.87, 11.58);
    line(10.44, 7.90);
    curve(11.76, 6.47, 11.96, 5.86, 11.96, 3.58);
    curve(11.96, 1.33, 10.62, .02, 8.36, .02);
    curve(7.35, .02, 6.69, .19, 6, .93);
    linear(6, 0, 6, 12, {{0, 0xfffcff}, {.5, 0xffffff}, {1, 0xede9f4}});
    cairo_fill(c);

    // Glass inset. Paint the empty well before clipping the filled quarters.
    move(6, 2.64);
    curve(5.04, 1.38, 4.52, 1.17, 3.57, 1.17);
    curve(2.03, 1.17, 1.18, 2.38, 1.18, 3.97);
    curve(1.18, 5.61, 1.56, 6.29, 2.38, 7.15);
    line(5.69, 10.48);
    curve(5.86, 10.66, 6.14, 10.66, 6.31, 10.48);
    line(9.62, 7.15);
    curve(10.44, 6.29, 10.82, 5.61, 10.82, 3.97);
    curve(10.82, 2.38, 9.97, 1.17, 8.43, 1.17);
    curve(7.48, 1.17, 6.96, 1.38, 6, 2.64);
    cairo_clip(c);
    linear(5, 1, 6, 10.7, {{0, 0xa697c0}, {.28, 0x8e7ead}, {.72, 0x8776aa}, {1, 0x786696}});
    cairo_paint(c);
    if (!quarters) return;
    if (quarters < 4) {
      cairo_rectangle(c, 0, 0, 6, quarters == 1 ? 6 : 12);
      if (quarters == 3) cairo_rectangle(c, 6, 6, 6, 6);
      cairo_clip(c);
    }

    linear(6, 1, 6, 10.7,
           {{0, 0xff503e},
            {.19, 0xff211c},
            {.41, 0xff1212},
            {.72, 0xfb0d13},
            {.93, 0xf20b1b},
            {1, 0xff494b}});
    cairo_paint(c);
    // A soft pink reflection low on the left lobe, with a second smaller glint.
    flash(3.68, 4.58, 2.64, 2.56, .34, {{0, 0xffbbf6}, {.48, 0xff8198, .91}, {1, 0xff5843, 0}});
    flash(3.49, 4.46, 1.27, 1.22, .45, {{0, 0xffebfe}, {.45, 0xffcaf7, .82}, {1, 0xff8eca, 0}});
    flash(4.98, 5.56, .99, .61, .26, {{0, 0xffbfd3, .81}, {1, 0xff7c91, 0}});
    flash(8.42, 2.04, 2.4, .94, .08, {{0, 0xffccc6, .43}, {1, 0xff8774, 0}});
  }

  // The cut has a wide green crown. Light comes through the upper facets
  // and reflects just inside the opposite edge.
  void gem() const {
    solid(0);
    facet({{.02, 7.62}, {7.62, .02}, {17.98, .02}, {17.98, 10.38}, {10.38, 17.98}, {.02, 17.98}});
    const Point a{1.05, 8.10}, b{8.10, 1.05}, d{16.95, 1.05}, e{16.95, 9.90}, f{9.90, 16.95},
        g{1.05, 16.95};
    const Point p{4.39, 9.17}, q{9.37, 4.06}, r{13.87, 4.06}, s{13.87, 8.74}, t{8.95, 13.91},
        u{4.39, 13.91};
    solid(0x037208);
    facet({a, b, d, e, f, g});
    linear(4.54, 4.54, 6.73, 6.73, {{0, 0x00c700}, {.58, 0x03f30a}, {1, 0x19ff0b}});
    facet({a, b, q, p});
    linear(9, 1, 9, 4.2, {{0, 0x00d801}, {.50, 0x04ff03}, {1, 0x23ff22}});
    facet({b, d, r, q});
    linear(13.71, 5, 16.91, 5, {{0, 0x006806}, {.27, 0x004202}, {1, 0x005500}});
    facet({d, e, s, r});
    linear(11.31, 11.31, 13.38, 13.38,
           {{0, 0x009d0c}, {.30, 0x003902}, {.74, 0x004501}, {1, 0x005905}});
    facet({e, f, t, s});
    linear(5, 13.9, 5, 17, {{0, 0x003900}, {.43, 0x004900}, {1, 0x005709}});
    facet({f, g, u, t});
    linear(1, 11, 4.4, 10.6, {{0, 0x009a00}, {.63, 0x00b700}, {1, 0x05d10d}});
    facet({g, a, p, u});

    // Keep the central face quiet at the size of the currency counter.
    linear(6.8, 6.8, 11.58, 11.58,
           {{0, 0x00c20a}, {.16, 0x00a600}, {.47, 0x00ad00}, {.81, 0x0cc60b}, {1, 0x13eb13}});
    facet({p, q, r, s, t, u});
    linear(4.3, 13.9, 13.86, 8.8, {{0, 0x02c500}, {.46, 0x36ff21}, {1, 0x0adb0d}});
    facet({u, t, s, {13.84, 9.24}, {9.28, 14.08}});
    linear(1.15, 16.7, 4.21, 14.1, {{0, 0x007600}, {.31, 0x00b300}, {1, 0x0cda0c}});
    facet({g, {1.05, 15.62}, {4.38, 13.47}, {4.49, 14.02}});
    flash(15.32, 2.27, 2.04, .52, -.80, {{0, 0x90ff88, .68}, {1, 0x37ff32, 0}});
    flash(9.32, 3.59, 2.38, 1.14, .24, {{0, 0x84ff64, .47}, {1, 0x47ff41, 0}});
  }

  void oval(double cx, double cy, double rx, double ry) const {
    double a = rx * .60, b = ry * .60;
    move(cx, cy - ry);
    curve(cx + a, cy - ry, cx + rx, cy - b, cx + rx, cy);
    curve(cx + rx, cy + b, cx + a, cy + ry, cx, cy + ry);
    curve(cx - a, cy + ry, cx - rx, cy + b, cx - rx, cy);
    curve(cx - rx, cy - b, cx - a, cy - ry, cx, cy - ry);
    cairo_close_path(c);
  }

  // Ammunition uses a second face with squared figures. Draw overlapping
  // segments so the corners read clearly at the much smaller display size.
  void ammo(int digit, unsigned colour, bool large) const {
    cairo_translate(c, 2, 2);
    if (!large) cairo_scale(c, 7. / 8, .775);
    auto segment = [this](double x, double y, double w, double h, double r) {
      move(x + r, y);
      line(x + w - r, y);
      curve(x + w, y, x + w, y, x + w, y + r);
      line(x + w, y + h - r);
      curve(x + w, y + h, x + w, y + h, x + w - r, y + h);
      line(x + r, y + h);
      curve(x, y + h, x, y + h, x, y + h - r);
      line(x, y + r);
      curve(x, y, x, y, x + r, y);
      cairo_close_path(c);
    };
    for (int pass = 0; pass < 2; ++pass) {
      double d = pass ? 0 : 1.99;
      solid(pass ? colour : 0);
      auto bar = [&](double x, double y, double w, double h) {
        segment(x - d, y - d, w + 2 * d, h + 2 * d, pass ? .37 : 1.64);
      };
      if (digit == 1) {
        bar(2, 0, 4, 2.1);
        bar(3.88, 0, 2.12, 10);
      } else {
        if (digit != 4) bar(0, 0, 8, 2.10);
        if (digit != 0 && digit != 7) bar(0, digit == 4 ? 5.95 : 3.95, 8, 2.10);
        if (digit != 4 && digit != 7) bar(0, 7.90, 8, 2.10);
        if (digit != 2 && digit != 3 && digit != 7) bar(0, 0, 2.14, digit == 4 ? 8.05 : 6.05);
        if (digit != 5 && digit != 6) bar(5.86, 0, 2.14, 6.05);
        if (digit == 0 || digit == 2 || digit == 6 || digit == 8) bar(0, 3.95, 2.14, 6.05);
        if (digit != 2) bar(5.86, 3.95, 2.14, 6.05);
      }
      cairo_fill(c);
    }
  }

  void fraction(unsigned colour, bool large) const {
    // The fraction shares one cell. Pack the two digits closer together
    // and draw the slash outline behind both.
    auto slash = [&](unsigned shade, double size) {
      move(large ? 8.82 : 7.79, large ? 11.12 : 8.91);
      line(large ? 15.18 : 13.21, 2.85);
      solid(shade);
      stroke(size);
    };
    slash(0, large ? 6.10 : 4.65);
    cairo_save(c);
    cairo_translate(c, large ? -2 : -1.5, 0);
    ammo(1, colour, large);
    cairo_restore(c);
    cairo_save(c);
    cairo_translate(c, large ? 16 : 13, 0);
    ammo(2, colour, large);
    cairo_restore(c);
    slash(colour, large ? 2.26 : 1.82);
  }

  void colon(unsigned colour) const {
    for (double y : {5.94, 10.94}) {
      solid(0);
      oval(3.96, y, 2.84, 2.86);
      cairo_fill(c);
      solid(colour);
      oval(3.96, y, 1.04, 1.04);
      cairo_fill(c);
    }
  }

  void numeral(int digit, unsigned colour) const {
    // Each hand-drawn figure sits on the same baseline. The outline follows
    // the same path as the body so both remain concentric during scaling.
    switch (digit) {
      case 0: oval(6.38, 7.45, 2.67, 4.63); break;
      case 1:
        move(3.69, 5.12);
        curve(5.14, 4.71, 6.25, 3.72, 6.87, 2.76);
        line(7.25, 2.76);
        line(7.25, 12.81);
        break;
      case 2:
        move(3.50, 5.14);
        curve(3.99, 3.44, 4.96, 2.79, 6.35, 2.79);
        curve(8, 2.79, 8.95, 3.76, 8.95, 5.40);
        curve(8.95, 7.91, 5.09, 9.45, 3.52, 11.96);
        line(9.84, 11.96);
        break;
      case 3:
        move(3.41, 4.62);
        curve(3.92, 3.42, 4.69, 2.79, 6.16, 2.79);
        curve(7.78, 2.79, 8.73, 3.74, 8.73, 5.06);
        curve(8.73, 6.45, 7.47, 7.20, 6.33, 7.20);
        line(5.20, 7.20);
        move(6.18, 7.20);
        curve(7.71, 7.2, 9.12, 7.98, 9.12, 9.63);
        curve(9.12, 12.24, 5.92, 13.23, 3.16, 11.08);
        break;
      case 4:
        move(8.17, 12.88);
        line(8.17, 2.85);
        line(2.98, 10.13);
        line(9.92, 10.13);
        break;
      case 5:
        move(9.08, 2.94);
        line(4.67, 2.94);
        line(4.05, 6.80);
        curve(6.42, 6.27, 9.07, 6.95, 9.07, 9.27);
        curve(9.07, 12.15, 6.03, 13.00, 3.14, 11.13);
        break;
      case 6:
        move(8.58, 2.74);
        curve(5.43, 2.25, 3.48, 5.70, 3.56, 8.77);
        curve(3.60, 10.90, 4.75, 12.11, 6.30, 12.11);
        curve(7.94, 12.11, 8.98, 10.95, 8.98, 9.06);
        curve(8.98, 6.34, 6.02, 5.04, 3.70, 7.74);
        break;
      case 7:
        move(2.92, 2.94);
        line(9.25, 2.94);
        curve(6.78, 6.34, 5.20, 9.51, 4.49, 12.8);
        break;
      case 8:
        oval(6.17, 4.98, 2.45, 2.24);
        oval(6.17, 9.64, 2.79, 2.45);
        break;
      case 9:
        move(3.81, 12.20);
        curve(6.96, 12.69, 8.91, 9.24, 8.83, 6.17);
        curve(8.79, 4.04, 7.64, 2.83, 6.09, 2.83);
        curve(4.45, 2.83, 3.41, 3.99, 3.41, 5.88);
        curve(3.41, 8.6, 6.37, 9.9, 8.69, 7.2);
        break;
    }
    edge(5.34, colour);
    cairo_set_line_cap(c, {}); // Flat ends only on the coloured stroke.
    stroke(1.70);
  }

  void stroke(double w) const {
    cairo_set_line_width(c, w);
    cairo_stroke(c);
  }

  void edge(double w, unsigned rgb) const {
    solid(0);
    cairo_set_line_width(c, w);
    cairo_stroke_preserve(c);
    solid(rgb);
  }
};
} // namespace

static void vitals() {
  for (int q = 0; q <= 4; ++q)
    cell(Health, 240, 16 * q, 12, 12, [q](cairo_t *c) { VitalPen{c}.heart(q); }, 255);
  cell(Health, 128, 96, 18, 18, [](cairo_t *c) { VitalPen{c}.gem(); });

  // One row per colour and size. Both faces use a 12-texel advance.
  struct AmmoRow {
    int y;
    bool large;
    unsigned colour;
  };
  for (auto row : {AmmoRow{0, false, 0xffffff}, AmmoRow{12, false, 0x33ee00},
                   AmmoRow{24, true, 0xeeeeee}, AmmoRow{42, true, 0x33dd00}}) {
    int h = row.large ? 14 : 12;
    for (int n = 0; n < 10; ++n)
      cell(Numbers, 12 * n, row.y, 12, h,
           [=](cairo_t *c) { VitalPen{c}.ammo(n, row.colour, row.large); });
    cell(Numbers, 120, row.y, row.large ? 28 : 24, h,
         [=](cairo_t *c) { VitalPen{c}.fraction(row.colour, row.large); });
  }

  struct CounterRow {
    int x, y;
    unsigned colour;
  };
  for (auto row : {CounterRow{0, 63, 0xffffff}, CounterRow{128, 63, 0xff0000},
                   CounterRow{0, 87, 0x00ff00}, CounterRow{0, 111, 0xffff00}}) {
    for (int n = 0; n < 10; ++n)
      cell(Numbers, row.x + 12 * n, row.y, 12, 15,
           [=](cairo_t *c) { VitalPen{c}.numeral(n, row.colour); });
    cell(Numbers, row.x + 120, row.y, 8, 15,
         [=](cairo_t *c) { VitalPen{c}.colon(row.colour); });
  }
}
} // namespace hud_art
