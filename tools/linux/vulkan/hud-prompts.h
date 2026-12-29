#pragma once
// English prompt lettering on the original coloured buttons.
namespace hud_art {

static void prompts() {
  // The face bounds exclude the three texels around the old glyphs
  // that contain the outline and its antialiased edge. The shallow
  // buttons have a bevel directly above and below the lettering.
  auto key = [](Page page, int x, int y, int w, int h, const char *text, Box face) {
    Box ink{face.left - 3, face.top - 3, face.right + 3, face.bottom + 3,
            h == 32 ? Fill::Across : Fill::Down};
    over(page, x, y, w, h, ink, [=](cairo_t *c) {
      legend(c, text, face.left, face.top, face.right - face.left, face.bottom - face.top);
    });
  };
  key(GearMenu, 392, 0, 120, 48, "Continue", {19, 17, 102, 31});
  key(GearMenu, 392, 48, 120, 48, "Quit", {41, 17, 79, 32});

  key(FileMenu, 256, 0, 80, 32, "Erase", {23, 11, 57, 21});
  key(FileMenu, 144, 24, 80, 32, "Copy", {24, 10, 59, 22});
  key(FileMenu, 392, 0, 120, 48, "Erase", {33, 17, 86, 31});
  key(FileMenu, 392, 48, 120, 48, "Cancel", {29, 17, 91, 31});
  key(FileMenu, 392, 96, 120, 48, "Overwrite", {18, 17, 101, 31});
  key(FileMenu, 80, 56, 120, 48, "Yes", {43, 17, 78, 31});
  key(FileMenu, 80, 104, 120, 48, "No", {48, 17, 72, 31});
  // The file selector draws a 160-wide rectangle including both margins.
  key(FileMenu, 0, 200, 160, 48, "Start", {56, 17, 105, 31});
  key(FileMenu, 160, 200, 96, 32, "Options", {22, 10, 75, 22});

  key(OptionMenu, 0, 128, 120, 48, "Save", {38, 17, 83, 31});
  key(OptionMenu, 136, 128, 120, 48, "Don't save", {17, 17, 102, 31});
  key(OptionMenu, 0, 176, 96, 32, "Options", {22, 10, 75, 22});
  key(OptionMenu, 160, 192, 96, 32, "OK", {38, 11, 58, 22});
  key(OptionMenu, 160, 224, 96, 32, "Cancel", {24, 11, 72, 22});

  key(GuideMenu, 392, 0, 120, 48, "No", {48, 17, 72, 30});
  key(GuideMenu, 392, 48, 120, 48, "Yes", {41, 17, 76, 31});
  key(GuideMenu, 392, 96, 120, 48, "Cancel", {29, 17, 91, 31});
  key(GuideMenu, 392, 144, 120, 48, "Erase", {34, 17, 86, 31});
  for (auto page : {NameMenu, NameMenuPlain}) {
    key(page, 360, 168, 120, 48, "Yes", {43, 17, 78, 31});
    key(page, 360, 224, 120, 48, "No", {49, 17, 73, 31});
    key(page, 416, 336, 96, 32, "OK", {38, 11, 58, 22});
    key(page, 416, 368, 96, 32, "Cancel", {24, 11, 72, 22});
  }
  key(HintMenu, 0, 96, 176, 32, "Visions", {49, 9, 127, 23});

  // Two tilted words occupy a transparent strip above the hint arrows.
  cell(HintMenu, 392, 0, 120, 48, [](cairo_t *c) {
    Ink pen{c};
    cairo_select_font_face(c, "Nimbus Sans", 0, 1);
    cairo_set_font_size(c, 128);
    auto flag = [&](const char *text, double x, double y, double w, unsigned colour) {
      // Measure before rotating so the axis-aligned bounds do not squash the glyphs.
      double l, t, r, b;
      pen.move(0, 0);
      cairo_text_path(c, text);
      cairo_path_extents(c, &l, &t, &r, &b);
      cairo_new_path(c);
      auto path = [&](double offset) {
        cairo_save(c);
        cairo_translate(c, x, y + offset);
        cairo_rotate(c, -.5235987755982988);
        cairo_scale(c, w / (r - l), 8.5 / (b - t));
        pen.move(-.5 * (l + r), -.5 * (t + b));
        cairo_text_path(c, text);
        cairo_restore(c);
      };
      path(2.6);
      for (int i = 9; i > 0; --i) pen.outline(i, 0, .012 * (10 - i));
      cairo_fill(c);
      path(0);
      pen.outline(4, 0xffffff);
      pen.paint(colour);
      cairo_fill(c);
    };
    flag("Clear", 29.5, 15.1, 30, 0x009900);
    flag("NEW", 87.5, 16, 26.4, 0xff0000);
  });
}
} // namespace hud_art
