#pragma once
// Host-only vector lettering for English titles, menus and boss introductions.
namespace hud_art::serif {
struct Pen {
  cairo_t *ctx;
  double x = 0, y = 0;
  void m(double a, double b) { cairo_move_to(ctx, x = a, y = b); }
  void l(double a, double b) { cairo_line_to(ctx, x = a, y = b); }
  void c(double a, double b, double d, double e, double f, double g) {
    cairo_curve_to(ctx, a, b, d, e, x = f, y = g);
  }
  void q(double a, double b, double d, double e) {
    c((x + 2 * a) / 3, (y + 2 * b) / 3, (d + 2 * a) / 3, (e + 2 * b) / 3, d, e);
  }
  void z() { cairo_close_path(ctx); }
};

#include "hud-capitals.h"
#include "hud-lowercase.h"

#include "hud-boss-layout.h"

struct Metric {
  char ch;
  float bearing, width, advance;
};

// Fitted across the US Rev 1 area captions, in texels before scaling.
static constexpr Metric metrics[] = {
    {' ', 0.00f, 0.00f, 6.75f},
    {'\'', 1.61f, 3.21f, 6.88f},
    {'-', -0.11f, 9.10f, 8.16f},
    {'?', -0.40f, 10.50f, 10.00f},
    {'A', -0.68f, 19.41f, 17.24f},
    {'B', 0.12f, 13.47f, 14.00f},
    {'C', 0.21f, 14.67f, 14.53f},
    {'D', 0.14f, 16.13f, 16.20f},
    {'E', 0.65f, 12.00f, 12.00f},
    {'F', 0.18f, 10.32f, 10.20f},
    {'G', 0.47f, 16.30f, 16.57f},
    {'H', 0.07f, 17.36f, 17.37f},
    {'I', 0.42f, 5.98f, 6.26f},
    {'J', -0.30f, 7.27f, 6.62f},
    {'K', 0.34f, 16.53f, 14.50f},
    {'L', 0.33f, 12.82f, 12.60f},
    {'M', -0.39f, 23.65f, 21.88f},
    {'N', 0.00f, 17.70f, 17.70f},
    {'O', 0.00f, 18.00f, 18.10f},
    {'P', 0.50f, 12.37f, 12.44f},
    {'R', 0.46f, 16.15f, 13.02f},
    {'S', 0.22f, 12.10f, 12.62f},
    {'T', -1.09f, 14.03f, 11.15f},
    {'V', -0.85f, 16.20f, 14.64f},
    {'W', -0.59f, 24.33f, 22.57f},
    {'Z', -0.39f, 15.03f, 14.48f},
    {'a', 0.37f, 12.37f, 11.56f},
    {'b', 0.15f, 12.80f, 13.06f},
    {'c', 0.26f, 12.00f, 11.06f},
    {'d', 0.48f, 13.99f, 14.15f},
    {'e', 0.61f, 12.47f, 12.56f},
    {'f', -0.32f, 9.43f, 6.37f},
    {'g', 0.21f, 14.40f, 14.06f},
    {'h', -0.02f, 13.83f, 13.14f},
    {'i', 0.09f, 5.74f, 5.77f},
    {'k', 0.21f, 12.53f, 11.72f},
    {'l', -0.12f, 5.90f, 5.79f},
    {'m', 0.10f, 21.06f, 20.81f},
    {'n', 0.08f, 13.70f, 13.10f},
    {'o', 0.33f, 13.09f, 13.56f},
    {'p', 0.11f, 13.90f, 13.87f},
    {'q', 0.10f, 14.00f, 14.00f},
    {'r', 0.40f, 8.33f, 7.78f},
    {'s', 0.30f, 10.34f, 10.09f},
    {'t', 0.31f, 8.14f, 7.81f},
    {'u', 0.35f, 13.40f, 13.13f},
    {'v', -1.11f, 14.60f, 12.75f},
    {'w', -0.95f, 21.12f, 18.50f},
    {'y', -1.25f, 14.62f, 12.22f},
    {'z', -0.30f, 12.90f, 11.10f},
};

struct Letter {
  char ch;
  double left, width, top, height_scale;
};

using Line = std::vector<Letter>;

static double kern(const char *s) {
  if (*s == 'T' && s[1] == 'i') return 1.58;
  if (*s == 'r' && s[1] == 't') return 1.25;
  if (*s == 't' && s[1] == 'y') return 1.21;
  if (*s == 'G' && s[1] == 'o') return .5;
  if (*s == 'r' && s[1] == 'i') return .63;
  if (*s == 'r' && s[1] == 'y' && s[2]) return 1.33;
  return 0;
}

static Letter letter(char ch, double left, double width, bool subtitle) {
  // The US area cap runs from y=5.66 to 23.33, the subtitle from 6.64 to 16.
  double sy = subtitle ? 9.36 / 17.67 : 1;
  double top = subtitle ? 16 - 23.33 * sy : 0;
  if (ch >= 'A' && ch <= 'Z') return {ch, left, width, top + 5.66 * sy, 17.67 / 24 * sy};
  return {ch, left, width, top, sy};
}

struct Typeset {
  Line line;
  double advance;
};

static Typeset layout(const char *text, double extra_space = 0) {
  const bool temple = !std::strcmp(text, "Temple of Time");
  Line line;
  double advance = 0;
  for (auto s = text; *s; ++s) {
    auto m = std::find_if(std::begin(metrics), std::end(metrics),
                          [s](auto &v) { return v.ch == *s; });
    if (m == std::end(metrics)) fail("unknown title letter");
    if (*s != ' ') line.push_back(letter(*s, advance + m->bearing, m->width, false));
    advance += m->advance;
    // The US Temple of Time caption uses wider spaces around "of".
    advance += *s == ' ' ? (temple ? 1.71 : extra_space) : kern(s);
  }
  if (line.empty()) fail("empty title");
  return {std::move(line), advance};
}

static Line caption(const char *text) {
  auto [line, advance] = layout(text);
  double left = line.front().left, right = line.back().left + line.back().width;
  // Protect the outer column under filtering on the two longest captions.
  constexpr double margin = 2.5;
  double scale_x = std::min(1., (256 - 2 * margin) / (right - left));
  double origin = std::max(margin - left * scale_x,
                           std::min(128 - advance * scale_x / 2, 256 - margin - right * scale_x));
  for (auto &glyph : line) {
    glyph.left = origin + glyph.left * scale_x;
    glyph.width *= scale_x;
  }
  return line;
}

static void draw_line(cairo_t *c, const Line &line, double outline, unsigned face,
                      unsigned edge = 0) {
  Pen p{c};
  cairo_save(c);
  cairo_set_fill_rule(c, 1);
  // Complete the outline before painting any faces. Adjacent wedge
  // serifs often overlap, so fill each letter separately.
  for (bool fill : {false, true}) {
    Ink{c}.paint(fill ? face : edge);
    cairo_set_line_width(c, 2 * outline);
    for (const auto &glyph : line) {
      auto path = [&]() {
        if (glyph.ch >= 'A' && glyph.ch <= 'Z')
          capital(p, glyph.ch);
        else
          small_letter(p, glyph.ch);
      };
      double x0, y0, x1, y1;
      path();
      cairo_path_extents(c, &x0, &y0, &x1, &y1);
      cairo_new_path(c);
      if (x0 >= x1 || y0 >= y1) fail("missing title outline");
      cairo_save(c);
      cairo_translate(c, glyph.left, glyph.top);
      cairo_scale(c, glyph.width / (x1 - x0), glyph.height_scale);
      cairo_translate(c, -x0, 0);
      path();
      cairo_restore(c);
      if (fill)
        cairo_fill(c);
      else
        cairo_stroke(c);
    }
  }
  cairo_restore(c);
}

static void draw_boss(cairo_t *c, size_t i) {
  const auto &boss = boss_titles[i];
  auto draw = [&](const char *text, const auto &spans, bool subtitle) {
    Line line;
    for (auto s = text; *s; ++s) {
      if (*s == ' ') continue;
      if (line.size() == std::size(spans)) fail("too many boss letters");
      auto [left, width] = spans[line.size()];
      if (width <= 0) fail("missing boss letter bounds");
      if (subtitle)
        line.push_back(letter(*s, left, width, true));
      else
        line.push_back({*s, left, width, boss.subtitle ? 28.36 : 12.36, 1});
    }
    if (line.size() < std::size(spans) && spans[line.size()].width) fail("unused boss span");
    draw_line(c, line, subtitle ? 1.9 : 1.96, 0xfdfdfd);
  };
  if (boss.subtitle) draw(boss.subtitle, boss_layout[i].subtitle, true);
  draw(boss.text, boss_layout[i].name, false);
}

// Store the generated titles bottom-up, one run per constant IA pair.
// The player expands only the title that the game actually requests.
static void write_titles() {
  std::vector<unsigned> offsets{0};
  std::vector<uint16_t> runs;
  auto write = [&](int height, auto draw) {
    std::vector<uint32_t> pixels;
    constexpr int width = 256 * scale;
    pixels.reserve(width * height * scale);
    rasterize(256, height, draw, [&](uint32_t pixel) { pixels.push_back(pixel); });
    for (int y = height * scale - 1; y >= 0; --y)
      for (int x = 0; x < width; ++x) {
        uint32_t pixel = pixels[y * width + x];
        if (pixel && (!x || !y || x == width - 1 || y == height * scale - 1))
          fail("title outside texture margin");
        unsigned alpha = pixel >> 24, intensity = pixel & 255;
        if (alpha < 255 && intensity) fail("translucent title ink");
        unsigned sample = intensity ? title_ink | intensity : alpha;
        if (runs.size() > offsets.back() && runs.back() % title_repeat == sample &&
            runs.back() + title_repeat <= std::numeric_limits<uint16_t>::max())
          runs.back() += title_repeat;
        else
          runs.push_back(sample);
      }
    offsets.push_back(runs.size());
  };
  for (const auto &label : area_titles)
    write(32, [&](cairo_t *c) { draw_line(c, caption(label.text), 2, 0xdcdcdc); });
  for (size_t i = 0; i < std::size(boss_titles); ++i)
    write(64, [&](cairo_t *c) { draw_boss(c, i); });

  puts("static constexpr unsigned title_offsets[] = {");
  for (auto offset : offsets) printf("%u,", offset);
  puts("};\nstatic const uint16_t title_runs[] = {");
  for (size_t i = 0; i < runs.size(); ++i) {
    if (i % 12 == 0) putchar('\n');
    printf("%u,", unsigned(runs[i]));
  }
  puts("\n};");
}
} // namespace hud_art::serif
