#pragma once

// Host lettering for the counters. All coordinates are
// relative to the upper left of one cell in the original atlas.
namespace hud_art {
namespace {
struct NumberPen {
  cairo_t *c;

  void move(double x, double y) const { cairo_move_to(c, x, y); }
  void line(double x, double y) const { cairo_line_to(c, x, y); }
  void curve(double a, double b, double d, double e, double x, double y) const {
    cairo_curve_to(c, a, b, d, e, x, y);
  }

  void solid(unsigned rgb) const { Ink{c}.paint(rgb); }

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

static void numbers() {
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
           [=](cairo_t *c) { NumberPen{c}.ammo(n, row.colour, row.large); });
    cell(Numbers, 120, row.y, row.large ? 28 : 24, h,
         [=](cairo_t *c) { NumberPen{c}.fraction(row.colour, row.large); });
  }

  struct CounterRow {
    int x, y;
    unsigned colour;
  };
  for (auto row : {CounterRow{0, 63, 0xffffff}, CounterRow{128, 63, 0xff0000},
                   CounterRow{0, 87, 0x00ff00}, CounterRow{0, 111, 0xffff00}}) {
    for (int n = 0; n < 10; ++n)
      cell(Numbers, row.x + 12 * n, row.y, 12, 15,
           [=](cairo_t *c) { NumberPen{c}.numeral(n, row.colour); });
    cell(Numbers, row.x + 120, row.y, 8, 15,
         [=](cairo_t *c) { NumberPen{c}.colon(row.colour); });
  }
}
} // namespace hud_art
