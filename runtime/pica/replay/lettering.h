// Original lettering for the Latin dialogue font. All coordinates are in a
// 16-unit square with y increasing downwards. The game places the letters.
#pragma once

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <cmath>

namespace lettering {
namespace detail {

// Stroke short chords of a cubic with flat ends and round joins. The distance
// from a pixel centre to a stroke edge gives a one-pixel antialiasing ramp.
// Unite overlapping strokes by maximum coverage, independent of drawing order.
class Pen {
  uint8_t* const ink;
  double x = 0, y = 0, radius = 0;
  bool join = false;

 public:
  explicit Pen(uint8_t* alpha) : ink(alpha) {}

  void move(double a, double b, double width = 1.36) {
    x = a;
    y = b;
    radius = width / 2;
    join = false;
  }

  void line(double a, double b) {
    const double dx = a - x, dy = b - y;
    const double length = std::sqrt(dx * dx + dy * dy);
    if (length == 0) return;
    const double u = dx / length, v = dy / length;
    const int left = std::max(0, int(4 * (std::min(x, a) - radius)));
    const int top = std::max(0, int(4 * (std::min(y, b) - radius)));
    const int right = std::min(64, int(4 * (std::max(x, a) + radius)) + 1);
    const int bottom = std::min(64, int(4 * (std::max(y, b) + radius)) + 1);
    for (int j = top; j < bottom; ++j) {
      const double q = (j + .5) / 4 - y;
      for (int i = left; i < right; ++i) {
        const double p = (i + .5) / 4 - x;
        const double along = p * u + q * v;
        double inside = radius - std::abs(p * v - q * u);
        if (along < 0 && join)
          inside = radius - std::sqrt(p * p + q * q);
        else if (join)
          inside = std::min(inside, length - along);
        else
          inside = std::min({inside, along, length - along});
        uint8_t& dst = ink[64 * j + i];
        dst = std::max(dst, uint8_t(std::clamp(4 * inside + .5, 0., 1.) * 255 + .5));
      }
    }
    join = true;
    x = a;
    y = b;
  }

  void curve(double a, double b, double c, double d, double e, double f) {
    const double x0 = x, y0 = y;
    for (int step = 1; step <= 8; ++step) {
      const double t = step / 8., s = 1 - t;
      line(x0 * s * s * s + 3 * a * s * s * t + 3 * c * s * t * t + e * t * t * t,
           y0 * s * s * s + 3 * b * s * s * t + 3 * d * s * t * t + f * t * t * t);
    }
  }

  void bar(double left, double top, double w, double h) {
    if (w < h) {
      move(left + w / 2, top, w);
      line(left + w / 2, top + h);
    } else {
      move(left, top + h / 2, h);
      line(left + w, top + h / 2);
    }
  }

  void bowl(double cx, double cy, double rx, double ry, double width = 1.36) {
    const double hx = .57 * rx, hy = .57 * ry;
    move(cx, cy - ry, width);
    join = true;
    curve(cx + hx, cy - ry, cx + rx, cy - hy, cx + rx, cy);
    curve(cx + rx, cy + hy, cx + hx, cy + ry, cx, cy + ry);
    curve(cx - hx, cy + ry, cx - rx, cy + hy, cx - rx, cy);
    curve(cx - rx, cy - hy, cx - hx, cy - ry, cx, cy - ry);
  }

  enum Mark { Grave, Acute, Circumflex, Tilde, Ring, Umlaut };

  void accent(Mark mark, double cx, double cy) {
    switch (mark) {
      case Grave:
      case Acute: {
        const double direction = mark == Grave ? 1 : -1;
        move(cx - 1.10 * direction, cy - .84, 1.26);
        line(cx + .72 * direction, cy + .72);
        break;
      }
      case Circumflex:
        move(cx - 1.79, cy + .69, 1.08);
        line(cx, cy - .72);
        line(cx + 1.79, cy + .69);
        break;
      case Tilde:
        move(cx - 2.26, cy + .56, 1.03);
        curve(cx - 1.46, cy - 2, cx + 1.11, cy + 2, cx + 2.18, cy - .65);
        break;
      case Ring: bowl(cx, cy - .31, 1.02, 1.02, .92); break;
      case Umlaut:
        bar(cx - 2.02, cy - .65, 1.32, 1.40);
        bar(cx + .70, cy - .65, 1.32, 1.40);
        break;
    }
  }

  // Keep the baseline of the plain letter. Accented i loses its dot.
  bool accented(char base, Mark mark) {
    double cx = 7.94;
    switch (base) {
      case 'O': cx = 6.96; break;
      case 'o': cx = 6.82; break;
      case 'I': cx = 7.8; break;
      case 'i': cx = mark == Circumflex ? 7 : 7.78; break;
      case 'E':
      case 'Y':
      case 'a':
      case 'y': cx = 7.48; break;
      case 'u':
        if (mark == Umlaut) cx = 7;
        break;
    }
    accent(mark, cx, base >= 'a' ? 4.02 : 2.08);
    if (base == 'i')
      bar(cx - .68, 6.03, 1.37, 6.87);
    else if (base == 'u' && mark == Umlaut)
      lower_u(4.14);
    else
      return draw(base);
    return true;
  }

  void lower_u(double left) {
    bar(left + 4.36, 6, 1.36, 6.90);
    move(left + .70, 6, 1.39);
    line(left + .70, 10.09);
    curve(left + .70, 11.64, left + 1.35, 12.39, left + 2.77, 12.39);
    curve(left + 4.11, 12.39, left + 5.05, 11.26, left + 5.05, 9.85);
  }

  void capital_e(double left, double w) {
    bar(left, 3.8, 1.43, 9.1);
    bar(left, 3.8, w - .1, 1.3);
    bar(left, 7.51, w - .75, 1.27);
    bar(left, 11.60, w, 1.30);
  }

  void comma(double cx, double cy) {
    bar(cx - .76, cy - .84, 1.56, 1.67);
    move(cx + .28, cy + .56, .91);
    curve(cx + .28, cy + 1.15, cx, cy + 1.77, cx - .69, cy + 2.03);
  }

  // Small figures for superscripts and fractions.
  void mini(int digit, double cx, double top) {
    switch (digit) {
      case 1:
        move(cx - 1.27, top + 1.68, 1.09);
        line(cx + .22, top + .42);
        line(cx + .22, top + 4.92);
        break;
      case 2:
        move(cx - 1.42, top + 1.6, .97);
        curve(cx - 1.18, top - .24, cx + 1.34, top - .09, cx + 1.34, top + 1.42);
        curve(cx + 1.34, top + 2.76, cx - 1.12, top + 2.85, cx - 1.35, top + 4.52);
        line(cx + 1.65, top + 4.52);
        break;
      case 3:
        move(cx - 1.32, top + 1.31, 1.07);
        curve(cx - .9, top - .3, cx + 2.95, top + .44, cx + .33, top + 2.4);
        curve(cx + 2.86, top + 3.4, cx + .07, top + 5.73, cx - 1.29, top + 3.7);
        break;
      case 4:
        move(cx + .53, top + 5, .99);
        line(cx + .53, top + .4);
        line(cx - 1.53, top + 3.5);
        line(cx + 1.6, top + 3.5);
        break;
    }
  }
  bool draw(uint32_t letter) {
    switch (letter) {
      case ' ':
      case 0xa0: break;

      case 'T':
        bar(4, 3.8, 7.88, 1.30);
        bar(7.23, 4.7, 1.46, 8.2);
        break;
      case 'I':
      case 'l': bar(7.10, 4, 1.4, 8.9); break;
      case '.': bar(7.04, 11.22, 1.76, 1.68); break;
      case 'a':
        move(5.1, 7.99, 1.34);
        curve(5.24, 6.98, 6.12, 6.4, 7.36, 6.4);
        curve(8.97, 6.4, 9.69, 7, 9.69, 8.36);
        line(9.69, 11.38);
        curve(9.69, 11.96, 9.81, 12.41, 10.05, 12.87);
        move(9.64, 8.25, 1.29);
        curve(9.21, 8.91, 8.07, 8.91, 6.89, 9.07);
        curve(5.5, 9.29, 4.89, 9.75, 4.89, 10.85);
        curve(4.89, 11.79, 5.63, 12.46, 6.90, 12.46);
        curve(8.39, 12.46, 9.63, 11.55, 9.63, 10.13);
        break;
      case 'b':
        bar(5.1, 4, 1.37, 8.9);
        bowl(8.39, 9.39, 2.50, 3.02, 1.34);
        break;
      case 'c':
        move(10.24, 8.04, 1.37);
        curve(9.97, 6.9, 9.05, 6.4, 7.83, 6.4);
        curve(6, 6.4, 4.94, 7.61, 4.94, 9.37);
        curve(4.94, 11.19, 6, 12.45, 7.83, 12.45);
        curve(9.16, 12.45, 9.98, 11.71, 10.31, 10.58);
        break;
      case 'e':
        move(4.96, 9.32, 1.31);
        line(10.64, 9.32);
        curve(10.64, 7.42, 9.51, 6.37, 7.90, 6.37);
        curve(6.11, 6.37, 4.96, 7.62, 4.96, 9.39);
        curve(4.96, 11.26, 6.13, 12.45, 7.93, 12.45);
        curve(9.28, 12.45, 10.1, 11.82, 10.49, 10.82);
        break;
      case 'f':
        move(7.3, 12.9, 1.38);
        line(7.3, 6.04);
        curve(7.3, 4.68, 7.89, 4.1, 9.63, 4.48);
        bar(5.64, 6.15, 4, 1.16);
        break;
      case 'g':
        bowl(7.55, 9.04, 2.66, 2.71, 1.30);
        move(10.26, 5.91, 1.34);
        line(10.26, 11.4);
        curve(10.26, 13.43, 9.54, 14.33, 7.6, 14.33);
        curve(6.26, 14.33, 5.54, 13.89, 5.18, 13.03);
        break;
      case 'n':
      case 'h':
        bar(5.1, letter == 'n' ? 5.91 : 4, 1.35, letter == 'n' ? 6.99 : 8.9);
        move(5.8, 9.07, 1.39);
        curve(5.8, 7.48, 6.75, 6.4, 8.14, 6.4);
        curve(9.58, 6.4, 10.17, 7.27, 10.17, 8.73);
        line(10.17, 12.9);
        break;
      case 'i':
        bar(6.1, 3.81, 1.45, 1.51);
        bar(6.12, 6.03, 1.37, 6.87);
        break;
      case 'j':
        bar(7.08, 3.81, 1.47, 1.51);
        move(7.8, 6.03, 1.39);
        line(7.8, 12.57);
        curve(7.8, 14.02, 7.4, 14.46, 6.02, 14.24);
        break;
      case 'm':
        bar(3.08, 5.91, 1.35, 6.99);
        move(3.75, 8.92, 1.34);
        curve(3.75, 7.44, 4.54, 6.4, 5.77, 6.4);
        curve(7.09, 6.4, 7.46, 7.33, 7.46, 8.55);
        line(7.46, 12.9);
        move(7.46, 8.92, 1.34);
        curve(7.46, 7.44, 8.25, 6.4, 9.48, 6.4);
        curve(10.8, 6.4, 11.17, 7.33, 11.17, 8.55);
        line(11.17, 12.9);
        break;
      case 'o': bowl(6.82, 9.4, 3, 3.01, 1.38); break;
      case 'r':
        bar(6.08, 5.91, 1.36, 6.99);
        move(6.76, 9.22, 1.39);
        curve(6.76, 7.17, 7.97, 6.06, 9.97, 6.57);
        break;
      case 's':
        move(9.90, 7.88, 1.32);
        curve(9.69, 6.89, 8.87, 6.39, 7.79, 6.39);
        curve(6.51, 6.39, 5.73, 6.98, 5.73, 7.85);
        curve(5.73, 8.66, 6.64, 8.93, 8.01, 9.22);
        curve(9.56, 9.55, 10.08, 9.94, 10.08, 10.85);
        curve(10.08, 11.76, 9.22, 12.45, 7.81, 12.45);
        curve(6.53, 12.45, 5.6, 11.90, 5.41, 10.90);
        break;
      case 't':
        move(7.3, 4.1, 1.38);
        line(7.3, 10.75);
        curve(7.3, 12.25, 7.77, 12.56, 9.45, 12.19);
        bar(5.62, 6.15, 3.85, 1.16);
        break;
      case 'u': lower_u(5.1); break;
      case 'w':
        move(3.84, 6.06, 1.40);
        line(5.76, 12.26);
        line(7.90, 6.66);
        line(9.99, 12.26);
        line(11.83, 6.06);
        break;
      case 'y':
        move(4.82, 6.07, 1.40);
        line(7.53, 12.02);
        move(10.19, 6.07, 1.40);
        line(7.44, 12.58);
        curve(6.82, 14.04, 6.23, 14.59, 4.42, 14.08);
        break;
      case 'A':
        move(4.11, 12.85, 1.57);
        line(7.71, 4.55);
        line(8.36, 4.55);
        line(11.83, 12.85);
        bar(5.64, 9.20, 4.9, 1.22);
        break;
      case 'B':
        bar(4.19, 3.8, 1.42, 9.1);
        move(5.1, 4.44, 1.30);
        line(8.15, 4.44);
        curve(9.92, 4.44, 10.60, 5.1, 10.60, 6.17);
        curve(10.60, 7.23, 9.8, 8.05, 8.33, 8.05);
        line(5.13, 8.05);
        line(8.36, 8.05);
        curve(9.94, 8.05, 11, 8.72, 11, 10.12);
        curve(11, 11.56, 10.1, 12.25, 8.29, 12.25);
        line(5.1, 12.25);
        break;
      case 'C':
      case 'G':
        move(11.04, 6.66, 1.43);
        curve(10.69, 5.05, 9.34, 4.26, 7.65, 4.26);
        curve(5.38, 4.26, 3.77, 5.75, 3.77, 8.29);
        curve(3.77, 10.93, 5.18, 12.43, 7.64, 12.43);
        curve(9.61, 12.43, 10.62, 11.37, 11.05, 9.82);
        if (letter == 'G') {
          bar(7.52, 8.12, 4.28, 1.28);
          bar(10.53, 8.12, 1.27, 4.78);
        }
        break;
      case 'D':
      case U'Ð':
        bar(4.12, 3.8, 1.41, 9.10);
        move(5.3, 4.46, 1.34);
        line(7.54, 4.46);
        curve(10.07, 4.46, 11.28, 5.84, 11.28, 8.35);
        curve(11.28, 10.94, 10.08, 12.24, 7.46, 12.24);
        line(5.24, 12.24);
        if (letter == U'Ð') bar(3.07, 7.57, 4.8, 1.24);
        break;
      case 'E': capital_e(4.14, 6.99); break;
      case 'F':
        bar(5.03, 3.8, 1.43, 9.1);
        bar(5.03, 3.8, 6.87, 1.3);
        bar(5.03, 7.51, 6.09, 1.27);
        break;
      case 'H':
        bar(4.11, 4, 1.46, 8.9);
        bar(10.28, 4, 1.46, 8.9);
        bar(5.10, 7.6, 5.6, 1.29);
        break;
      case 'J':
        move(9.89, 4, 1.47);
        line(9.89, 9.75);
        curve(9.89, 11.65, 9.2, 12.42, 7.47, 12.42);
        curve(5.69, 12.42, 4.98, 11.59, 4.98, 9.70);
        break;
      case 'K':
        bar(4.16, 4, 1.42, 8.9);
        move(5.15, 9.40, 1.47);
        line(11.12, 4.01);
        move(7.5, 7.55, 1.54);
        line(11.43, 12.75);
        break;
      case 'L':
        bar(5.13, 4, 1.45, 8.9);
        bar(5.13, 11.59, 6.47, 1.31);
        break;
      case 'M':
        bar(3.09, 4, 1.4, 8.90);
        bar(11.37, 4, 1.4, 8.90);
        move(4.1, 4.3, 1.44);
        line(7.92, 12.22);
        line(11.75, 4.3);
        break;
      case 'N':
        bar(4.02, 4, 1.40, 8.90);
        bar(10.35, 4, 1.40, 8.90);
        move(4.85, 4.4, 1.45);
        line(10.93, 12.50);
        break;
      case 'O':
      case U'Ø':
        bowl(6.96, 8.36, 4, 4.04, 1.46);
        if (letter == U'Ø') {
          move(3.05, 12.91, 1.10);
          line(10.93, 3.78);
        }
        break;
      case 'P':
      case 'R':
      case U'Þ': {
        double top = letter == U'Þ' ? 6.15 : 4.48;
        bar(4.15, 3.8, 1.46, 9.10);
        move(5.06, top, 1.36);
        line(8.24, top);
        curve(10.25, top, 10.92, top + .73, 10.92, top + 2.03);
        curve(10.92, top + 3.46, 10.04, top + 4.18, 8.31, top + 4.18);
        line(5.10, top + 4.18);
        if (letter == 'R') {
          move(8.31, 8.43, 1.5);
          line(11.32, 12.69);
        }
        break;
      }
      case 'Q':
        bowl(6.9, 8.36, 3.85, 4.04, 1.44);
        move(8.03, 10.29, 1.29);
        line(11.11, 13.50);
        break;
      case 'S':
      case '$':
        move(10.48, 6.37, 1.39);
        curve(10.22, 4.99, 9.13, 4.33, 7.36, 4.33);
        curve(5.38, 4.33, 4.26, 5.13, 4.26, 6.34);
        curve(4.26, 7.55, 5.66, 7.89, 7.79, 8.28);
        curve(9.92, 8.69, 10.65, 9.27, 10.65, 10.45);
        curve(10.65, 11.69, 9.45, 12.41, 7.44, 12.41);
        curve(5.43, 12.41, 4.03, 11.69, 3.89, 10.08);
        if (letter == '$') bar(7.04, 2.95, .89, 11.16);
        break;
      case 'U':
        move(4.91, 3.92, 1.47);
        line(4.91, 9.26);
        curve(4.91, 11.36, 5.88, 12.39, 7.96, 12.39);
        curve(10, 12.39, 10.93, 11.35, 10.93, 9.26);
        line(10.93, 3.92);
        break;
      case 'V':
        move(3.98, 4.06, 1.54);
        line(7.48, 12.41);
        line(10.96, 4.06);
        break;
      case 'W':
        move(2.56, 4.04, 1.47);
        line(5.12, 12.40);
        line(7.88, 4.98);
        line(10.65, 12.4);
        line(13.13, 4.04);
        break;
      case 'X':
        move(4.49, 4.05, 1.57);
        line(11.3, 12.76);
        move(11.26, 4.04, 1.57);
        line(4.45, 12.76);
        break;
      case 'Y':
        move(3.67, 4.10, 1.52);
        line(7.46, 9.08);
        line(11.21, 4.10);
        bar(6.72, 8.82, 1.47, 4.08);
        break;
      case 'Z':
        bar(4.24, 3.8, 7.18, 1.28);
        bar(4.13, 11.60, 7.42, 1.30);
        move(10.94, 4.48, 1.5);
        line(4.61, 12.26);
        break;
      case 'd':
      case 'q':
        bar(9.42, letter == 'd' ? 4 : 5.91, 1.37, letter == 'd' ? 8.9 : 9.12);
        bowl(7.5, 9.39, 2.56, 3.02, 1.34);
        break;
      case 'k':
        bar(5.1, 4, 1.37, 8.9);
        move(6.05, 10.35);
        line(10.51, 6.17);
        move(7.67, 8.72, 1.46);
        line(10.72, 12.79);
        break;
      case 'p':
      case U'þ':
        bar(5.1, letter == 'p' ? 5.91 : 4, 1.37, letter == 'p' ? 9.12 : 11.03);
        bowl(8.39, 9.39, 2.50, 3.02, 1.34);
        break;
      case 'v':
        move(4.83, 6.03, 1.42);
        line(7.54, 12.28);
        line(10.07, 6.03);
        break;
      case 'x':
        move(4.51, 6.14, 1.42);
        line(9.70, 12.72);
        move(9.66, 6.14, 1.42);
        line(4.49, 12.72);
        break;
      case 'z':
        bar(4.53, 5.99, 6.02, 1.20);
        bar(4.39, 11.7, 6.25, 1.20);
        move(10.07, 6.55);
        line(4.86, 12.29);
        break;
      case U'ß':
        move(5.78, 12.9, 1.35);
        line(5.78, 6.54);
        curve(5.78, 4.97, 6.67, 4.24, 8.2, 4.24);
        curve(9.57, 4.24, 10.46, 5.08, 10.46, 6.12);
        curve(10.46, 7.14, 9.67, 7.9, 8.04, 7.9);
        curve(10.27, 7.9, 11.03, 8.93, 11.03, 10.25);
        curve(11.03, 12.2, 9.65, 12.82, 7.55, 12.21);
        break;
      case '0': bowl(7.44, 8.35, 2.94, 4.03, 1.42); break;
      case '1':
        move(5.32, 6.61, 1.36);
        curve(6.66, 6.42, 7.68, 5.52, 7.97, 4.53);
        line(7.97, 12.9);
        break;
      case '2':
        move(4.71, 6.98, 1.39);
        curve(4.81, 5.24, 5.91, 4.34, 7.60, 4.34);
        curve(9.35, 4.34, 10.28, 5.23, 10.28, 6.65);
        curve(10.28, 8.15, 9.04, 8.77, 7.67, 9.43);
        curve(6.10, 10.15, 4.78, 11.06, 4.58, 12.26);
        line(10.93, 12.26);
        break;
      case '3':
        move(4.78, 6.45, 1.37);
        curve(4.98, 5.17, 5.92, 4.34, 7.57, 4.34);
        curve(9.23, 4.34, 10.12, 5.16, 10.12, 6.3);
        curve(10.12, 7.61, 9.04, 8.07, 7.84, 8.07);
        line(6.74, 8.07);
        line(7.83, 8.07);
        curve(9.76, 8.07, 10.44, 9.05, 10.44, 10.14);
        curve(10.44, 11.4, 9.4, 12.42, 7.61, 12.42);
        curve(5.88, 12.42, 4.73, 11.81, 4.49, 10.07);
        break;
      case '4':
        move(8.77, 12.9, 1.37);
        line(8.77, 4.34);
        line(4.21, 9.97);
        line(11.22, 9.97);
        break;
      case '5':
        move(10.60, 4.47, 1.37);
        line(5.35, 4.47);
        line(4.95, 8.46);
        curve(5.6, 7.89, 6.56, 7.56, 7.53, 7.56);
        curve(9.28, 7.56, 10.42, 8.36, 10.42, 9.94);
        curve(10.42, 11.40, 9.39, 12.42, 7.45, 12.42);
        curve(5.87, 12.42, 4.87, 11.77, 4.54, 10.52);
        break;
      case '6':
        move(10.11, 6.06, 1.36);
        curve(9.78, 4.94, 8.83, 4.34, 7.64, 4.34);
        curve(5.12, 4.34, 4.52, 6.55, 4.52, 9.12);
        curve(4.52, 11.19, 5.47, 12.42, 7.51, 12.42);
        curve(9.28, 12.42, 10.35, 11.41, 10.35, 9.87);
        curve(10.35, 8.49, 9.26, 7.49, 7.57, 7.49);
        curve(6.02, 7.49, 5.1, 8.28, 4.64, 9.36);
        break;
      case '7':
        move(4.27, 4.48, 1.43);
        line(10.48, 4.48);
        curve(8.18, 7.11, 6.75, 9.96, 6.57, 12.9);
        break;
      case '8':
        bowl(7.42, 6.17, 2.6, 1.87, 1.31);
        bowl(7.42, 10.24, 2.98, 2.19, 1.34);
        break;
      case '9':
        move(4.84, 10.72, 1.36);
        curve(5.17, 11.84, 6.12, 12.43, 7.31, 12.43);
        curve(9.83, 12.43, 10.43, 10.23, 10.43, 7.66);
        curve(10.43, 5.59, 9.48, 4.36, 7.44, 4.36);
        curve(5.67, 4.36, 4.60, 5.37, 4.60, 6.91);
        curve(4.60, 8.29, 5.69, 9.29, 7.38, 9.29);
        curve(8.93, 9.29, 9.85, 8.5, 10.31, 7.42);
        break;
      case '!':
        bar(6.23, 3.98, 1.44, 6.03);
        bar(6.12, 11.21, 1.68, 1.69);
        break;
      case U'¡':
        bar(6.23, 8.85, 1.44, 6.63);
        bar(6.12, 5.97, 1.68, 1.69);
        break;
      case '\'': bar(6.26, 3.85, 1.35, 2.77); break;
      case '"':
        bar(4.81, 3.85, 1.31, 2.77);
        bar(7.70, 3.85, 1.31, 2.77);
        break;
      case '#':
        move(7.54, 3.94, 1.1);
        line(5.37, 12.95);
        move(10.73, 3.94, 1.1);
        line(8.56, 12.95);
        bar(4.5, 6.27, 7.53, 1.14);
        bar(3.92, 9.52, 7.57, 1.14);
        break;
      case '%':
        move(11.39, 3.8, 1.05);
        line(4.53, 13.1);
        bowl(5.05, 6.01, 1.55, 2.07, 1.10);
        bowl(10.82, 10.64, 1.56, 2.07, 1.1);
        break;
      case '&':
        move(11.03, 12.56, 1.37);
        line(6.02, 7.42);
        curve(4.03, 5.39, 5.66, 4.14, 7.04, 4.14);
        curve(8.38, 4.14, 9.82, 5.66, 7.76, 7.14);
        line(5.32, 8.71);
        curve(2.56, 10.48, 4.51, 12.5, 6.62, 12.5);
        curve(8.88, 12.5, 10.07, 10.71, 10.28, 8.57);
        break;
      case '(':
        move(9.42, 3.42);
        curve(6.28, 6.06, 5.9, 11.57, 9.43, 14.61);
        break;
      case ')':
        move(5.58, 3.42);
        curve(8.72, 6.06, 9.1, 11.57, 5.57, 14.61);
        break;
      case '*':
        move(5.45, 4.48, 1.03);
        line(9.51, 6.82);
        move(5.45, 6.82, 1.03);
        line(9.51, 4.48);
        bar(6.98, 3.25, 1.02, 4.77);
        break;
      case '+':
        bar(4.29, 8.73, 7.24, 1.37);
        bar(7.22, 5.84, 1.37, 7.11);
        break;
      case ',': comma(7.52, 12.04); break;
      case '-': bar(5.03, 8.8, 4.92, 1.46); break;
      case '/':
        move(9.63, 3.85, 1.21);
        line(5.4, 14.51);
        break;
      case ':':
      case ';':
        bar(6.22, 6.21, 1.68, 1.68);
        if (letter == ':')
          bar(6.22, 11.19, 1.68, 1.68);
        else
          comma(7.12, 12.05);
        break;
      case '<':
        move(10.64, 6.35, 1.28);
        line(4.79, 9.45);
        line(10.64, 12.54);
        break;
      case '=':
        bar(4.21, 7.21, 7.32, 1.34);
        bar(4.21, 10.28, 7.32, 1.34);
        break;
      case '>':
        move(4.31, 6.35, 1.28);
        line(10.16, 9.45);
        line(4.31, 12.54);
        break;
      case '?':
        move(5.47, 6.34, 1.35);
        curve(5.54, 5.02, 6.38, 4.25, 7.83, 4.25);
        curve(9.42, 4.25, 10.39, 5.1, 10.39, 6.29);
        curve(10.39, 8.07, 7.91, 8.14, 7.91, 9.71);
        line(7.91, 10.12);
        bar(7.07, 11.21, 1.67, 1.69);
        break;
      case U'¿':
        move(10.53, 12.63, 1.35);
        curve(10.46, 13.95, 9.62, 14.72, 8.17, 14.72);
        curve(6.58, 14.72, 5.61, 13.87, 5.61, 12.68);
        curve(5.61, 10.9, 8.09, 10.83, 8.09, 9.26);
        line(8.09, 8.85);
        bar(7.25, 6.07, 1.67, 1.69);
        break;
      case '@':
        bowl(7.01, 8.45, 1.97, 2.32, 1.02);
        move(9.56, 6.02, 1.02);
        line(8.67, 9.57);
        curve(8.11, 11.75, 11.82, 10.57, 11.82, 7.74);
        curve(11.82, 2.49, 2.64, 2.46, 2.64, 8.62);
        curve(2.64, 12.64, 7.22, 13.77, 10.23, 11.95);
        break;
      case '[':
        move(9.61, 3.61, 1.22);
        line(6.92, 3.61);
        line(6.92, 14.38);
        line(9.61, 14.38);
        break;
      case '\\':
        move(5.34, 3.85, 1.21);
        line(9.57, 14.51);
        break;
      case ']':
        move(5.39, 3.61, 1.22);
        line(8.08, 3.61);
        line(8.08, 14.38);
        line(5.39, 14.38);
        break;
      case '^':
        move(5.41, 8.61, 1.19);
        line(8, 3.88);
        line(10.59, 8.61);
        break;
      case '_': bar(4.05, 13.92, 6.98, 1.08); break;
      case '`':
        move(6.49, 3.54, 1.14);
        line(8.42, 5.35);
        break;
      case '{':
      case '}': {
        double d = letter == '{' ? 1 : -1;
        move(7.09 + 1.94 * d, 3.58, 1.23);
        curve(7, 3.58, 7, 4.29, 7, 6.5);
        curve(7, 8.03, 7, 8.86, 7 - 1.6 * d, 9.01);
        curve(7, 9.21, 7, 9.99, 7, 11.5);
        curve(7, 13.68, 7, 14.43, 7.09 + 1.94 * d, 14.43);
        break;
      }
      case '|': bar(7.28, 3.01, 1.14, 11.94); break;
      case '~':
        move(5.33, 4.75, 1.1);
        curve(6.61, 2.01, 8.49, 6.39, 9.83, 3.56);
        break;
      case U'¢':
        move(9.62, 7.68, 1.22);
        curve(8.83, 5.02, 4.67, 5.22, 4.67, 9.19);
        curve(4.67, 12.89, 8.83, 13.37, 9.61, 10.62);
        bar(6.79, 4.81, .94, 9.02);
        break;
      case U'£':
        move(10.31, 6.28, 1.31);
        curve(9.68, 3.58, 5.66, 3.57, 5.66, 6.47);
        curve(5.66, 8.29, 7.4, 10.1, 4.59, 12.36);
        curve(6.12, 11.54, 9.73, 13.54, 10.73, 11.76);
        bar(4.14, 7.67, 5.23, 1.08);
        break;
      case U'¤':
        bowl(7.22, 8.92, 2.41, 2.43, 1.15);
        for (double d : {-1., 1.})
          for (double e : {-1., 1.}) {
            move(7.22 + 1.75 * d, 8.92 + 1.75 * e, 1.1);
            line(7.22 + 3.1 * d, 8.92 + 3.1 * e);
          }
        break;
      case U'¥':
        move(4.29, 4.01, 1.39);
        line(7.48, 8.48);
        line(10.68, 4.01);
        bar(6.84, 8.07, 1.28, 4.83);
        bar(4.25, 7.97, 6.42, 1.04);
        bar(4.25, 10.02, 6.42, 1.04);
        break;
      case U'¦':
        bar(7.28, 3.01, 1.35, 4.93);
        bar(7.28, 10, 1.35, 4.95);
        break;
      case U'§':
        move(9.91, 5.62, 1.17);
        curve(9.64, 3.35, 5.8, 3.34, 5.8, 5.38);
        curve(5.8, 7.6, 12.86, 7.53, 9.21, 10.65);
        move(6.26, 11.88, 1.17);
        curve(6.47, 14.13, 10.19, 14.11, 10.19, 12.12);
        curve(10.19, 9.86, 3.08, 9.9, 6.89, 6.73);
        break;
      case U'¨': accent(Umlaut, 7.54, 4); break;
      case U'©':
      case U'®':
        bowl(7.52, 8.55, 4.12, 4.12, .96);
        if (letter == U'©') {
          move(9.32, 7.44, 1.06);
          curve(8.51, 5.29, 5.58, 5.68, 5.58, 8.55);
          curve(5.58, 11.31, 8.57, 11.94, 9.32, 9.54);
        } else {
          move(6.12, 11.07, 1.01);
          line(6.12, 6.39);
          line(7.94, 6.39);
          curve(9.91, 6.39, 9.91, 8.68, 7.94, 8.68);
          line(6.15, 8.68);
          move(7.64, 8.61, 1.02);
          line(9.46, 11.04);
        }
        break;
      case U'ª':
        bowl(7.01, 5.59, 1.71, 1.91, .99);
        bar(8.30, 3.49, .97, 4.31);
        break;
      case U'«':
      case U'»': {
        double d = letter == U'«' ? 1 : -1;
        for (double cx : {6.01, 9.84}) {
          move(cx + 1.3 * d, 6.31, 1.27);
          line(cx - 1.3 * d, 9.36);
          line(cx + 1.3 * d, 12.41);
        }
        break;
      }
      case U'¬':
        bar(4.03, 8.3, 6.04, 1.29);
        bar(8.78, 8.3, 1.29, 3.51);
        break;
      case 0xad: bar(5.06, 9.17, 5.75, 1.39); break;
      case U'¯': bar(5.85, 3.04, 4.15, 1.04); break;
      case U'°': bowl(4.45, 4.55, 1.25, 1.25, .84); break;
      case U'±':
        bar(4.3, 7.03, 8.2, 1.28);
        bar(7.74, 4.07, 1.30, 6.76);
        bar(4.3, 11.67, 8.2, 1.23);
        break;
      case U'¹':
      case U'²':
      case U'³': mini(letter == U'¹' ? 1 : letter == U'²' ? 2 : 3, 7.77, 3.78); break;
      case U'´': accent(Acute, 7.47, 4.16); break;
      case U'µ':
        bar(5.12, 5.84, 1.28, 9.28);
        lower_u(5.1);
        break;
      case U'¶':
        bar(6.95, 3.63, 1.22, 10.31);
        bar(9.53, 3.63, 1.22, 10.31);
        bar(6.79, 3.63, 4.29, 1.01);
        move(7.46, 5.1, 2.89);
        line(6.71, 5.1);
        curve(4.64, 5.1, 4.64, 7.11, 6.71, 7.11);
        line(7.46, 7.11);
        break;
      case U'·': bar(6.18, 7.64, 1.77, 1.78); break;
      case U'º': bowl(6.87, 5.59, 1.59, 1.80, .87); break;
      case U'¼':
      case U'½':
      case U'¾':
        move(10.29, 3.62, .92);
        line(4.83, 13.52);
        mini(letter == U'¾' ? 3 : 1, 4.29, 3.75);
        mini(letter == U'½' ? 2 : 4, 9.72, 8.16);
        break;
      case U'×':
        move(3.88, 4.77, 1.47);
        line(10.98, 11.87);
        move(10.98, 4.77, 1.47);
        line(3.88, 11.87);
        break;
      case U'÷':
        bar(3.36, 7.68, 9.10, 1.48);
        bar(7.02, 4.03, 1.78, 1.83);
        bar(7.02, 11.02, 1.78, 1.83);
        break;
      case U'—': bar(2.17, 9.38, 11.67, 1.43); break;
      case U'“':
        for (double cx : {9.14, 11.84}) {
          bar(cx - .74, 4.57, 1.51, 1.53);
          move(cx - .26, 4.93, .89);
          curve(cx - .26, 4.22, cx - .1, 3.63, cx + .69, 3.35);
        }
        break;
      case U'„':
        comma(6.76, 12.04);
        comma(9.26, 12.04);
        break;
      case U'€':
        move(11.89, 5.56, 1.52);
        curve(9.25, 3.01, 5.53, 4.43, 5.53, 8.29);
        curve(5.53, 12.30, 9.6, 13.56, 11.85, 11.06);
        bar(3.53, 6.87, 6.51, 1.14);
        bar(3.53, 9.01, 6.28, 1.14);
        break;
      // In both Latin QBFs, this zero-advance cell is a translucent fill.
      case U'◆': memset(ink, 255 / 3, 64 * 64); break;
      case U'À': return accented('A', Grave);
      case U'Á': return accented('A', Acute);
      case U'Â': return accented('A', Circumflex);
      case U'Ã': return accented('A', Tilde);
      case U'Ä': return accented('A', Umlaut);
      case U'Å': return accented('A', Ring);
      case U'à': return accented('a', Grave);
      case U'á': return accented('a', Acute);
      case U'â': return accented('a', Circumflex);
      case U'ã': return accented('a', Tilde);
      case U'ä': return accented('a', Umlaut);
      case U'å': return accented('a', Ring);
      case U'È': return accented('E', Grave);
      case U'É': return accented('E', Acute);
      case U'Ê': return accented('E', Circumflex);
      case U'Ë': return accented('E', Umlaut);
      case U'è': return accented('e', Grave);
      case U'é': return accented('e', Acute);
      case U'ê': return accented('e', Circumflex);
      case U'ë': return accented('e', Umlaut);
      case U'Ì': return accented('I', Grave);
      case U'Í': return accented('I', Acute);
      case U'Î': return accented('I', Circumflex);
      case U'Ï': return accented('I', Umlaut);
      case U'ì': return accented('i', Grave);
      case U'í': return accented('i', Acute);
      case U'î': return accented('i', Circumflex);
      case U'ï': return accented('i', Umlaut);
      case U'Ñ': return accented('N', Tilde);
      case U'ñ': return accented('n', Tilde);
      case U'Ò': return accented('O', Grave);
      case U'Ó': return accented('O', Acute);
      case U'Ô': return accented('O', Circumflex);
      case U'Õ': return accented('O', Tilde);
      case U'Ö': return accented('O', Umlaut);
      case U'ò': return accented('o', Grave);
      case U'ó': return accented('o', Acute);
      case U'ô': return accented('o', Circumflex);
      case U'õ': return accented('o', Tilde);
      case U'ö': return accented('o', Umlaut);
      case U'Ù': return accented('U', Grave);
      case U'Ú': return accented('U', Acute);
      case U'Û': return accented('U', Circumflex);
      case U'Ü': return accented('U', Umlaut);
      case U'ù': return accented('u', Grave);
      case U'ú': return accented('u', Acute);
      case U'û': return accented('u', Circumflex);
      case U'ü': return accented('u', Umlaut);
      case U'Ý': return accented('Y', Acute);
      case U'Ÿ': return accented('Y', Umlaut);
      case U'ý': return accented('y', Acute);
      case U'ÿ': return accented('y', Umlaut);
      case U'Ç':
      case U'ç':
      case U'¸':
        move(7.91, 12.72, .92);
        line(7.52, 13.85);
        curve(9.46, 13.60, 9.42, 15.92, 6.34, 15.13);
        if (letter == U'¸') break;
        return draw(letter == U'Ç' ? 'C' : 'c');
      case U'ø':
        move(3.71, 12.91, 1.02);
        line(10.03, 5.91);
        return draw('o');
      case U'ð':
        bowl(6.91, 9.83, 2.7, 2.62, 1.36);
        move(4.65, 3.54, 1.26);
        curve(8.43, 4.81, 9.57, 7.05, 9.6, 9.8);
        move(4.42, 6.16, 1.10);
        line(9.05, 3.45);
        break;
      case U'Æ':
        move(2.42, 12.78, 1.39);
        line(7.1, 4.43);
        line(7.64, 4.43);
        bar(4.26, 9.19, 3.71, 1.22);
        capital_e(7.36, 5.58);
        break;
      case U'Œ':
        move(8.03, 4.47, 1.33);
        line(6.44, 4.47);
        curve(4.24, 4.47, 2.79, 5.98, 2.79, 8.35);
        curve(2.79, 10.89, 4.17, 12.22, 6.32, 12.22);
        line(8.03, 12.22);
        capital_e(7.29, 5.57);
        break;
      case U'æ':
      case U'œ':
        if (letter == U'œ')
          bowl(4.67, 9.42, 2.13, 3.03, 1.26);
        else {
          move(2.69, 7.99, 1.21);
          curve(2.89, 6.81, 3.67, 6.39, 4.74, 6.39);
          curve(6.18, 6.39, 6.94, 7.13, 6.94, 8.38);
          line(6.94, 10.27);
          curve(6.94, 11.38, 6.03, 12.47, 4.62, 12.47);
          curve(3.37, 12.47, 2.54, 11.95, 2.54, 10.84);
          curve(2.54, 8.57, 5.85, 9.77, 6.88, 8.58);
        }
        move(6.9, 9.32, 1.21);
        line(11.62, 9.32);
        curve(11.62, 7.47, 10.72, 6.34, 9.39, 6.34);
        curve(7.88, 6.34, 6.9, 7.54, 6.9, 9.38);
        curve(6.9, 11.27, 7.90, 12.48, 9.34, 12.48);
        curve(10.55, 12.48, 11.15, 11.79, 11.49, 10.93);
        break;
      default: return false;
    }
    return true;
  }
};
}  // namespace detail

// Write one upright, tightly packed 64x64 A8 cell. Unsupported characters
// return false so the caller can keep the game's original lettering.
inline bool rasterize(uint32_t codepoint, uint8_t* alpha) {
  memset(alpha, 0, 64 * 64);
  return detail::Pen(alpha).draw(codepoint);
}
}  // namespace lettering
