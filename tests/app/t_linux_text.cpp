// okarina-linux's text on a panel on the host (app/linux/text.cpp): the font (every printable
// ASCII glyph its own, not empty but the space, anything else '?'), the normalising of a player's
// text (UTF-8 as one '?', controls dropped), the wrap (at spaces, a long word cut, '\n' kept) and
// the drawing (cleared, the glyphs' pixels at their scale and margin, an overflow ending "...").
// Usage: t_linux_text; prints "PASS linux_text" last.
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "launcher.h"
#include "text.h"

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    ++g_fail;
  }
}
constexpr uint32_t kFg = 0x00F0F0F0, kBg = 0x00101018;

// Count the separated lines of ink outside the animated part of the panel.
// Small gaps between an accent and the letter belong to the same line.
int label_lines(const text::Canvas& c, int begin, int end) {
  int lines = 0, last = -10;
  for (int y = begin * c.height / 768; y < end * c.height / 768; ++y) {
    const auto* row = c.px + y * c.stride;
    int left = 0, right = c.width;
    while (left < right && (row[left] >> 16) < 100) ++left;
    if (left == right) continue;
    while ((row[right - 1] >> 16) < 100) --right;
    check(left >= c.width / 40 && c.width - right >= c.width / 40, "startup text fits both margins");
    if (y - last > 5) ++lines;
    last = y;
  }
  return lines;
}

// Measure a launcher label against the dark gradient in a band of the design grid.
int label_width(const text::Canvas& c, int begin, int end) {
  int left = c.width, right = 0;
  for (int y = begin * c.height / 768; y < end * c.height / 768; ++y) {
    for (int x = 0; x < c.width; ++x) {
      if ((c.px[y * c.stride + x] >> 16) < 100) continue;
      if (x < left) left = x;
      if (x >= right) right = x + 1;
    }
  }
  check(left >= c.width / 28 && right <= c.width - c.width / 28, "launcher text fits both margins");
  return right ? right - left : 0;
}
}  // namespace

int main() {
  // The font.
  int same = 0, empty = 0;
  for (int a = 0x20; a <= 0x7e; ++a) {
    const uint8_t* ga = text::glyph(static_cast<unsigned char>(a));
    bool any = false;
    for (int r = 0; r < text::kGlyphH; ++r) {
      any = any || ga[r] != 0;
      if ((ga[r] & ~0x1Fu) != 0) ++same;  // a pixel outside the 5 columns
    }
    if (!any && a != ' ') ++empty;
    for (int b = a + 1; b <= 0x7e; ++b)
      if (memcmp(ga, text::glyph(static_cast<unsigned char>(b)), text::kGlyphH) == 0) ++same;
  }
  check(same == 0, "every printable glyph differs from every other and stays in 5 columns");
  check(empty == 0, "every printable glyph but the space has pixels");
  check(text::glyph(0x80) == text::glyph('?') && text::glyph(0x07) == text::glyph('?') &&
            text::glyph(0xff) == text::glyph('?'),
        "a byte outside printable ASCII draws as '?'");
  const uint8_t a_rows[9] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0, 0};
  check(memcmp(text::glyph('A'), a_rows, 9) == 0, "A's rows");
  check(text::glyph('g')[8] != 0 && text::glyph('y')[7] != 0 && text::glyph('a')[7] == 0 &&
            text::glyph('9')[7] == 0,
        "g and y descend below the line, a and 9 do not");

  // normalise.
  char n[64];
  text::normalise("Zelda \xc3\xa9t\xc3\xa9\tx\x01y\nz\x7f", n, sizeof n);
  check(strcmp(n, "Zelda ?t? xy\nz") == 0, "UTF-8 as one '?', a tab a space, controls dropped");
  text::normalise("abcdef", n, 4);
  check(strcmp(n, "abc") == 0, "normalise stops at the buffer");

  // wrap.
  static char l[text::kMaxLines][text::kMaxCols + 1];
  int k = text::wrap("hello world foo", 11, l);
  check(k == 2 && strcmp(l[0], "hello world") == 0 && strcmp(l[1], "foo") == 0, "wrap at a space");
  k = text::wrap("hello world foo", 10, l);
  check(k == 2 && strcmp(l[0], "hello") == 0 && strcmp(l[1], "world foo") == 0,
        "wrap at the last space that fits");
  k = text::wrap("/data/roms/3ds/a-very-long-name.cci", 10, l);
  check(k == 4 && strcmp(l[0], "/data/roms") == 0 && strcmp(l[3], "e.cci") == 0,
        "a word longer than a line is cut");
  k = text::wrap("a\n\nb c", 3, l);
  check(k == 3 && strcmp(l[0], "a") == 0 && strcmp(l[1], "") == 0 && strcmp(l[2], "b c") == 0,
        "'\\n' ends a line, an empty one kept");
  check(text::wrap("", 10, l) == 0, "an empty text has no line");
  static char many[2000];
  for (int i = 0; i < 100; ++i) memcpy(many + 2 * i, "x\n", 2);
  many[200] = '\0';
  check(text::wrap(many, 10, l) == text::kMaxLines, "at most kMaxLines lines");

  // draw: 'A' at scale 2, margin 3 on a 40 x 40 canvas.
  static uint32_t px[40 * 40];
  for (uint32_t& p : px) p = 0x12345678;
  text::Canvas c{px, 40, 40, 40};
  k = text::draw(c, "A", 2, 3, kFg, kBg);
  // A's row 0 is .###.: columns 1-3 lit, each 2 x 2 pixels from (3, 3).
  check(k == 1 && px[3 * 40 + 3] == kBg && px[3 * 40 + 5] == kFg && px[4 * 40 + 6] == kFg &&
            px[3 * 40 + 11] == kBg && px[3 * 40 + 9] == kFg && px[0] == kBg && px[39 * 40 + 39] == kBg,
        "a glyph's pixels at its scale and margin, the rest cleared");
  // Row 3 (y 3 + 6) is ##### : x 3..12 lit.
  check(px[9 * 40 + 3] == kFg && px[9 * 40 + 12] == kFg && px[9 * 40 + 13] == kBg, "A's bar");
  // An overflow: a 40 x 40 canvas at scale 1, margin 1 has 6 columns and 3 rows.
  k = text::draw(c, "aaa bbb ccc ddd", 1, 1, kFg, kBg);
  check(k == 3, "lines past the bottom are left out");
  // The third line ends in "..." : its last cell (column 5) holds '.', whose pixel is row 6, col 2.
  const int y = 1 + 2 * text::kCellH + 6, x = 1 + 5 * text::kCellW + 2;
  check(px[y * 40 + x] == kFg && px[(y - 6) * 40 + x] == kBg, "the last line drawn ends in ...");
  // A canvas too small for one glyph draws nothing (and clears).
  text::Canvas tiny{px, 4, 4, 40};
  check(text::draw(tiny, "A", 1, 0, kFg, kBg) == 0 && px[0] == kBg, "too small: nothing drawn");

  check(!strcmp(text::model(1024, 768, 1024, 768), "RG DS Plus"), "Plus panels");
  check(!strcmp(text::model(640, 480, 640, 480), "RG DS"), "RG DS panels");
  check(!*text::model(640, 480, 1024, 768) && !*text::model(800, 600, 800, 600),
        "unknown or mixed modes do not invent a model");
  static uint32_t first[1201 * 768], second[1201 * 768];
  // The gradient is centred above the middle of the screen. Check both
  // sides of the centre pixel, the unmatched bottom rows and row padding.
  for (int w : {640, 641}) {
    constexpr int h = 480, cy = 355 * h / 768;
    const int pitch = w + 1;
    memset(first, 0, sizeof first);
    launcher::draw({first, w, h, pitch}, "", true, nullptr, 0, -1);
    bool intact = true;
    for (int j = 0; j < h; ++j) {
      const auto* row = first + j * pitch;
      intact &= row[w] == 0 && row[0] != 0;
      for (int i = w / 2; i < w; ++i)
        intact &= row[i] != 0 && row[i] == row[2 * (w / 2) - i];
      if (j < cy)
        intact &= !memcmp(row, first + (2 * cy - j) * pitch, w * sizeof(*row));
    }
    check(intact, "the gradient fills even and odd widths without touching the padding");
  }
  // The Android upper screen can be wider than its touch panel.
  for (int w : {640, 1024, 1200}) {
    const int h = w == 1200 ? 720 : w * 3 / 4, pitch = w + 1;
    const int bw = w == 1200 ? 960 : w;
    const text::Canvas top{first, w, h, pitch}, other{second, w, h, pitch};
    launcher::Home info{w == 1200 ? "RG DDS" : text::model(w, h, w, h), "v0.0.7", "USA", 1};
    const size_t bytes = size_t(pitch) * h * sizeof(*first);
    memset(first, 0, bytes);
    memset(second, 0, bytes);
    launcher::draw(top, "", true, &info, 0, -1);
    launcher::draw(other, "", true, &info, 2800, 1000);
    const size_t header = size_t(pitch) * (h / 7) * sizeof(*first);
    check(!memcmp(first, second, header), "model and version stay still");
    check(memcmp(first, second, bytes), "the lights move after automatic start is paused");
    int blue = 0, glow = 0;
    for (int y0 = h / 3; y0 < h * 3 / 5; ++y0) {
      for (int x0 = 0; x0 < w; ++x0) {
        uint32_t p = second[y0 * pitch + x0];
        int r = p >> 16, green = (p >> 8) & 255, b = p & 255;
        if (b > 140 && b > r + 30 && b > green) ++blue;
        if (green > 165 && green > b + 40 && r > 110) ++glow;
      }
    }
    check(blue > w * h / 50, "the wordmark has a filled steel-blue face");
    check(glow > 0, "yellow-green fireflies are visible around the letters");
    if (w == 1024) {
      // On the Plus the first moving light passes behind the O. Its rim
      // still catches the light, even where the letter hides the halo.
      const int rim = 377 * pitch + 173;
      check((first[rim] >> 16) < 100 && (second[rim] >> 16) > 180,
            "a passing light illuminates the rim of the O");
    }
    info.version = "v0.0.8";
    info.region = "JPN";
    launcher::draw(other, "", true, &info, 0, -1);
    check(memcmp(first, second, header), "the installed version is dynamic");
    const int footer = (h * 4 / 5) * pitch;
    check(memcmp(first + footer, second + footer, bytes - footer * sizeof(*first)),
          "the selected game region is dynamic");
    for (int language = 0; language < 5; ++language) {
      launcher::Home status{info.model, info.version, "USA", language, false, "2026-12-30 09:41"};
      launcher::draw(top, "", true, &status, 0, -1);
      status.card = true;
      launcher::draw(other, "", true, &status, 0, -1);
      const int stamp = (h * 675 / 768) * pitch;
      check(label_width(top, 620, 675) && label_width(other, 620, 675) && label_width(top, 675, 768),
            "region and storage fit above the save time");
      check(memcmp(first + footer, second + footer, (stamp - footer) * sizeof(*first)) &&
                !memcmp(first + stamp, second + stamp, bytes - stamp * sizeof(*first)),
            "the storage label changes independently of the save time");
      status.last_save = "2026-12-30 09:42";
      launcher::draw(top, "", true, &status, 0, -1);
      check(memcmp(first + stamp, second + stamp, bytes - stamp * sizeof(*first)),
            "the in-game save time is dynamic");
      status.last_save = "";
      launcher::draw(other, "", true, &status, 0, -1);
      check(!label_width(other, 620, 675) && label_width(other, 675, 768),
            "a game without a save has only one status line");
    }
    launcher::guide(other, "OKARINA v0.0.7", "Copy your game.", "SD / Okarina-RGDS/",
                    "Return to Okarina.", "USA / EUR / JPN");
    launcher::draw(other, "Checking installation", true, nullptr, 0, -1, 50);
    const auto* bar = second + (420 * h / 768) * pitch;
    check(bar[w / 3] == 0x8db5d7 && bar[w * 2 / 3] == 0x33465a,
          "an unnumbered maintenance dialog keeps its own progress bar");
    for (int j = 0; j < h; ++j)
      check(!first[j * pitch + w] && !second[j * pitch + w], "upper panel stride");

    const text::Canvas a{first, bw, h, pitch}, b{second, bw, h, pitch};
    const char* actions = "Spielen\nOptionen\nZurück";
    memset(first, 0, bytes);
    memset(second, 0, bytes);
    const auto rows = launcher::draw(a, actions, false, &info, 0, -1);
    launcher::draw(b, actions, false, &info, 1200, -1);
    check(rows.height > 0 && rows.y > 0 && rows.y + 3 * rows.height < h * 4 / 5,
          "all three hit targets fit above the countdown");
    for (int i = 0; i < 3; ++i) {
      int white = 0;
      for (int j = rows.y + i * rows.height; j < rows.y + (i + 1) * rows.height; ++j)
        for (int col = rows.left; col < bw; ++col)
          white += (first[j * pitch + col] >> 16) > 140;
      check(white > 0, "a visible action label inside each hit target");
    }
    check(!memcmp(first, second, footer * sizeof(*first)) && memcmp(first, second, bytes),
          "the countdown changes independently of the selection");
    launcher::draw(a, actions, false, &info, 1200, 0);
    check(!memcmp(first, second, bytes), "the pause transition starts at the last countdown frame");
    launcher::draw(b, actions, false, &info, 2400, 1200);
    check(memcmp(first, second, bytes), "the pause message replaces the countdown");
    for (int language = 0; language < 5; ++language) {
      auto status = info;
      status.language = language;
      launcher::draw(a, actions, false, &status, 1200, -1);
      launcher::draw(b, actions, false, &status, 1200, 800);
      check(label_width(a, 635, 682) > label_width(b, 635, 682) && label_width(b, 635, 682),
            "the SELECT hint and countdown give way to the pause message");
      status.autostart = false;
      launcher::draw(a, actions, false, &status, 1200, -1);
      launcher::draw(b, actions, false, &status, 1200, 800);
      check(!memcmp(first, second, bytes) && !label_width(a, 600, 682) && label_width(a, 682, 768),
            "disabling automatic start keeps the buttons without a countdown or pause message");
    }
    launcher::draw(a, actions, false, &info, 4800, 3600);
    launcher::draw(b, actions, false, &info, 5400, 4200);
    auto tip = [&](const uint32_t* pixels, int row, int dy = 0) {
      const auto* line = pixels + (rows.y + row * rows.height + rows.height / 2 + dy) * pitch;
      for (int col = rows.left - 1; col >= 0; --col)
        if ((line[col] >> 16) > 150) return col;
      return -1;
    };
    check(tip(first, 0) > 0 && tip(first, 0) < tip(second, 0) &&
              tip(first, 0, h / 80) < tip(first, 0) && tip(first, 0, -h / 80) < tip(first, 0),
          "the triangle points right and moves toward the first label");
    const auto area = launcher::animate_pointer(a, rows, 0, 5400);
    check(area.width < bw / 8 && area.height < rows.height && !memcmp(first, second, bytes),
          "a partial redraw matches the full frame without a cursor trail");
    launcher::draw(b, "Spielen\nOptionen\nZur?ck", false, &info, 5400, 4200);
    check(memcmp(first, second, bytes), "the umlaut is a separate glyph");
    for (int row = 1; row < 3; ++row) {
      const auto moved = launcher::draw(b, actions, false, &info, 5400, 4200, -1, row);
      check(moved.left == rows.left && tip(second, 0) == -1 && tip(second, row) == tip(first, 0),
            "the pointer follows the selected row without moving the label column");
    }
    const char* options = "Spielen\nSpiel  3/7\nROM auswählen\nSpeicherort\nSprache\nAutostart  Aus\n"
                          "Installation prüfen\nUpdates suchen\nZurück";
    for (int count : {8, 9}) {
      const auto more = launcher::draw(b, count == 9 ? options : strchr(options, '\n') + 1,
                                       false, nullptr, 0, -1, -1, count - 1);
      check(more.y > 0 && more.height < rows.height && more.y + count * more.height < h,
            "all option rows fit on the touch panel");
      for (int i = 0; i < count; ++i) {
        const int y = more.y + i * more.height;
        check(label_width(b, y * 768 / h, (y + more.height) * 768 / h) > 0,
              "each option has a visible label inside its touch row");
      }
    }
    const auto keep = launcher::draw(a, "Keep and play\nDelete ROM...", false, nullptr, 0, -1);
    const auto confirm = launcher::draw(b, "Keep and play\nBack\nDelete and play",
                                        false, nullptr, 0, -1, -1, 1);
    check(keep.y == confirm.y && keep.height == confirm.height,
          "a second tap on Delete ROM hits Back when the confirmation adds a third row");
    for (int j = 0; j < h; ++j)
      check(!first[j * pitch + bw] && !second[j * pitch + bw], "lower panel stride");
  }
  for (int w : {640, 960, 1024}) {
    const int h = w * 3 / 4, pitch = w + 1;
    const char* name = w == 960 ? "RG DDS" : text::model(w, h, w, h);
    const char* header = "OKARINA v0.0.10   /   BananaOS";
    const int row = text::draw_panel({first, w, h, pitch}, header, true);
    check(row > 0 && int(strlen(header)) * text::kCellW * (row / text::kCellH) <= w - 2 * (h / 16),
          "the launcher version and platform fit on one line");
    memset(first, 0, sizeof first);
    memset(second, 0, sizeof second);
    const text::Canvas a{first, w, h, pitch}, b{second, w, h, pitch};
    using launcher::Step;
    launcher::startup_title(a, name, "v0.0.10", 0, {}, Step::Graphics);
    launcher::startup_title(b, name, "v0.0.10", 1700, {}, Step::Graphics);
    check(memcmp(first, second, pitch * h * sizeof(*first)), "launcher title stays animated");
    const launcher::Home home{name, "v0.0.10", "USA", 0};
    launcher::draw(b, "", true, &home, 0, 0);
    check(!memcmp(first, second, pitch * (h * 3 / 4) * sizeof(*first)),
          "graphics preparation keeps the launcher title, model and version");
    launcher::startup_title(b, name, "v0.0.10", 0, {0, true}, Step::Graphics);
    check(memcmp(first, second, pitch * h * sizeof(*first)), "step number depends on platform");
    for (auto step : {Step::Package, Step::Game, Step::Install, Step::Start}) {
      launcher::startup_title(b, name, "v0.0.10", 0, {1, true}, step);
      check(!memcmp(first, second, pitch * (h * 4 / 5) * sizeof(*first)) &&
                label_lines(b, 640, 768) == 1, "only the numbered step changes above");
    }
  }

  for (int w : {640, 960, 1024, 1200}) {
    const int h = w == 1200 ? 720 : w * 3 / 4, pitch = w + 1;
    const text::Canvas a{first, w, h, pitch}, b{second, w, h, pitch};
    memset(first, 0, sizeof first);
    memset(second, 0, sizeof second);
    const int bar = (232 * h / 768) * pitch + w / 2;
    launcher::graphics_progress(a, {}, 0, {}, -1);
    launcher::graphics_progress(b, {}, 900, {}, -1);
    check(first[bar - h / 3] != second[bar - h / 3], "segment moves without a total");
    const text::Progress half{text::Stage::Pipelines, 50, 100};
    launcher::graphics_progress(a, half, 900, {}, -1);
    check(first[bar - 10] == 0x8db5d7 && first[bar + 10] == 0x33465a, "half the bar is filled");
    for (int language = 0; language < 5; ++language) {
      using launcher::Step;
      const auto cancel = launcher::import_progress(a, Step::Game, 50, 900, {language});
      const auto hint = launcher::import_progress(b, Step::Game, 50, 900, {language, true});
      check(cancel.height > 0 && cancel.y > h / 2 && cancel.y + cancel.height <= h && !hint.height,
            "only Android has a Cancel touch row below the game check");
      check(!memcmp(first, second, pitch * (h / 2) * sizeof(*first)) &&
                first[bar - 10] == 0x8db5d7 && first[bar + 10] == 0x33465a,
            "the game check uses the graphics bar position on both platforms");
      const auto waiting = launcher::import_progress(a, Step::Game, -1, 0, {language});
      check(waiting.y == cancel.y && waiting.height == cancel.height && waiting.left == cancel.left,
            "the first percentage does not move Cancel");
      for (auto step : {Step::Package, Step::Install}) {
        const auto passive = launcher::import_progress(b, step, -1, 900, {language, true});
        check(!passive.height && first[bar - h / 3] != second[bar - h / 3],
              "unknown totals share the moving segment without a Cancel row");
        check(label_lines(b, 70, 200) == 1 && label_lines(b, 265, 400) == 1 &&
                  label_lines(b, 420, 768) == 1, "task, wait and power hint fit on the lower panel");
      }
      const auto install = launcher::import_progress(b, Step::Install, -1, 900, {language},
                                                    "SD card 1234-ABCD");
      check(!install.height && label_lines(b, 265, 400) == 2 && label_lines(b, 420, 768) == 1,
            "Android shows the installation destination instead of a byte count");
      for (auto stage : {text::Stage::Materials, text::Stage::Shaders, text::Stage::Pipelines,
                         text::Stage::Links, text::Stage::Vertices}) {
        const auto progress = stage == text::Stage::Materials ? text::Progress{} :
                              text::Progress{stage, 1197, 3005};
        launcher::graphics_progress(a, progress, 900, {language, false}, -1);
        launcher::graphics_progress(b, progress, 900, {language, true}, -1);
        check(label_lines(a, 70, 200) == 1, "graphics phase fits");
        check(label_lines(a, 265, 400) == (progress.total ? 2 : 1),
              "show percentage and count only with a measured total");
        check(label_lines(a, 420, 768) == 3, "Android explains the cache without a HOME prompt");
        check(label_lines(b, 420, 768) == 5, "BananaOS adds cancellation and retry instructions");
      }
      launcher::graphics_progress(a, {}, 900, {language, true}, 0);
      launcher::graphics_progress(b, half, 900, {language, true}, 0);
      check(!memcmp(first, second, pitch * h * sizeof(*first)), "ignore stale progress on start");
      check(label_lines(a, 70, 200) == 1 && first[bar + h / 3] == 0xe4eff7 &&
                label_lines(a, 265, 325) == 1 && !label_lines(a, 330, 768),
            "the last step flashes a full bar in place and hides the counters and HOME");
    }
    for (int row = 0; row < h; ++row)
      check(!first[row * pitch + w] && !second[row * pitch + w], "graphics leaves padding alone");
  }

  if (g_fail != 0) {
    printf("FAIL linux_text (%d)\n", g_fail);
    return 1;
  }
  printf("PASS linux_text\n");
  return 0;
}
