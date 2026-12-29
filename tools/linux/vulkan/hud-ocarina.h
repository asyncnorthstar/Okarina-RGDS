#pragma once
// The playing keys use separate letter sprites. The small note prompts
// include the original key cap and a dark letter in one sprite.
namespace hud_art::ocarina {

static void badge(cairo_t *c, int index) {
  Ink p{c};
  const char *letters[] = {"A", "B", "X", "Y", "L", "R"};
  double w = index == 4 ? 6.1 : 7.35;
  p.label_path(letters[index], 7.5 - w / 2, index < 4 ? 3.65 : 3.25, w, 7.6, true);
  p.outline(.3, 0x191719);
  p.paint(0x141215);
  cairo_fill(c);
}

// On the shoulder the R has a straight diagonal leg and a compact bowl.
static void right_key(cairo_t *c) {
  Ink p{c};
  p.move(3.2, 18.9);
  p.line(3.2, 3.55);
  p.line(9.25, 3.55);
  p.curve(15.85, 3.55, 16.4, 10.74, 12.06, 12.14);
  p.line(15.7, 18.9);
  p.line(11.57, 18.9);
  p.line(8.7, 13);
  p.line(6.7, 13);
  p.line(6.7, 18.9);
  cairo_close_path(c);
  p.move(6.7, 6.5);
  p.line(6.7, 10.1);
  p.line(9, 10.1);
  p.curve(11.85, 10.1, 11.85, 6.5, 9, 6.5);
  cairo_close_path(c);
  fill_legend(c, 3.55, 15.35);
}

static void draw() {
  for (int n = 0; n < 6; ++n) {
    Box ink = n < 4 ? Box{4, 3, 11, 12, Fill::Across} : Box{4, 3, 12, 11};
    over(OcarinaMenu, 144 + n * 16, 160, 16, 16, ink, [n](cairo_t *c) { badge(c, n); });
  }
  cell(OcarinaMenu, 416, 232, 19, 22, right_key);
  auto letter = [](int u, const char *text, double x, double w) {
    cell(OcarinaMenu, u, 232, 19, 22, [=](cairo_t *c) {
      legend(c, text, x, 4, w, 14.85);
    });
  };
  letter(392, "L", 4, 10.1);
  letter(440, "X", 3.85, 11.65);
  letter(464, "Y", 3.8, 12);
  letter(488, "A", 2.85, 13.45);
}
} // namespace hud_art::ocarina
