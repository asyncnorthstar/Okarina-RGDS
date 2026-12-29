#pragma once
#include "hud-time.h"

// Additional lettering on the US Rev 1 action, file and options sheets.
namespace hud_art {

static void extra_labels() {
  // The date uses narrower characters than the file sheet's own digits.
  // The dynamic page supplies all spacing and repeats.
  for (int i = 0; time_symbols[i]; ++i) {
    cell<time_scale>(Time, i * 8, 0, 8, 16, [i](cairo_t *c) {
      const char text[] = {time_symbols[i], 0};
      Ink pen{c};
      switch (*text) {
        case '/': pen.label_path(text, 1.65, 4.8, 3.65, 7.3, true); break;
        case ':': pen.label_path(text, 2.85, 6.8, 1.3, 5.2, true); break;
        case '1': pen.label_path(text, 1.8, 4, 2.45, 8, false); break;
        default: pen.label_path(text, 1, 4, *text >= 'A' || *text == '4' ? 5 : 4, 8, false);
      }
      pen.outline(2.84, 0x888888, .33);
      pen.outline(2.14, 0x333333);
      pen.outline(.18, 0xffffff);
      pen.paint(0xffffff);
      cairo_fill(c);
    });
  }

  cell(Actions, 0, 56, 192, 32, [](cairo_t *c) {
    // Fit GAME OVER to its own capital widths. The A and M have less
    // overlap at the foot than in the mixed-case area captions.
    constexpr double h = 18.9 / 24;
    const serif::Line title = {
        {'G', 6.8, 20.95, 6, h}, {'A', 28.1, 21.95, 6, h},
        {'M', 50.55, 26.9, 6, h}, {'E', 78.9, 15.45, 6, h},
        {'O', 105, 22.35, 6, h}, {'V', 127.35, 20.7, 6, h},
        {'E', 149.4, 15.25, 6, h}, {'R', 166.45, 19.65, 6, h},
    };
    serif::draw_line(c, title, 3.75, 0xffffff);
  });
  // The fourth action column follows the same 64 by 18 grid as the verbs.
  for (int i = 0; i < 8; ++i)
    cell(Actions, 192, 94 + i * 18, 64, 18, [i](cairo_t *c) {
      const char digit[] = {char('1' + i), 0};
      Ink{c}.type(digit, i ? 26 : 27.6, 2.15, i ? 10.9 : 5.3, 11.9);
    });

  // One strip keeps neighbouring digits contiguous under linear filtering.
  cell<3>(FileMenu, 0, 16, 96, 16, [](cairo_t *c) {
    Ink pen{c};
    for (int i = 0; i < 10; ++i) {
      const char digit[] = {char('0' + i), 0};
      pen.label_path(digit, i * 8 + (i == 1 ? 2.55 : 1.71), 2.9,
                     i == 1 ? 2.78 : 4.65, 7.72, true);
      pen.outline(3.55, 0, 8. / 15);
      pen.paint(0xffffff);
      cairo_fill(c);
    }
    for (int x : {82, 90}) {
      pen.label_path(x == 82 ? "." : ":", x - .8, x == 82 ? 9.16 : 5,
                     1.67, x == 82 ? 1.6 : 5.76, true);
      pen.outline(3.6, 0, 8. / 15);
      pen.paint(0xffffff);
      cairo_fill(c);
    }
  });

  // The three slot numbers have separate rings baked into their cells.
  for (int i = 0; i < 3; ++i) {
    Box ink{6, 5, i ? 14 : 12, 15, Fill::Slot};
    Box end = i == 0 ? Box{9, 4, 11, 5, Fill::Slot}
            : i == 2 ? Box{7, 15, 13, 16, Fill::Slot} : Box{};
    over(FileMenu, 152 + i * 24, 0, 20, 20, ink, [i](cairo_t *c) {
      const char digit[] = {char('1' + i), 0};
      Ink pen{c};
      pen.label_path(digit, i ? 6.13 : 7, 5.05, i ? 7.68 : 4.23, i == 2 ? 10.4 : 9.9, true);
      pen.paint(0xffffff);
      cairo_fill(c);
    }, end);
  }

  struct Option {
    const char *label;
    int x, y, w, h;
    double left, top, width, height;
  };
  constexpr Option options[] = {
      {"L-TARGETING", 120, 0, 136, 24, 4.8, 5.1, 126.9, 13.8},
      {"CAMERA CONTROL", 120, 48, 136, 24, 2.96, 5.1, 130.9, 13.8},
      {"MOTION CONTROL", 120, 72, 136, 24, 3.85, 5.1, 130, 13.8},
      {"Hold", 0, 0, 88, 32, 24.9, 9.5, 39, 13.2},
      {"Switch", 0, 32, 88, 32, 16.4, 9.5, 60.2, 13.2},
      {"On", 0, 64, 80, 32, 30.1, 9.5, 23.8, 13.2},
      {"Normal", 0, 96, 88, 32, 13.65, 8.95, 62, 13.35},
      {"Invert Y-axis", 88, 96, 88, 32, 2.45, 10.1, 83.1, 11.85},
      {"Off", 176, 96, 80, 32, 29.8, 9.5, 25.7, 13.2},
  };
  for (const auto &t : options)
    cell<3>(OptionMenu, t.x, t.y, t.w, t.h, [&](cairo_t *c) {
      Ink{c}.type(t.label, t.left, t.top, t.width, t.height);
    });
}
} // namespace hud_art
