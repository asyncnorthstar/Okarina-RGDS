#pragma once
// Host-side lettering for the four US name-entry layouts.
namespace hud_art {
static void keyboard() {
  for (int layout = 0; layout < 4; ++layout) {
    bool plain = layout < 3;
    int y = plain ? layout * 166 : 0;
    over(plain ? NameMenuPlain : NameMenu, 0, y, 324, 166, {0, 0, 324, 166, Fill::Keyboard},
         [=](cairo_t *c) {
      Ink p{c};
      auto label = [&](const char *text, double x, double y, double w, double h, bool dim) {
        p.label_path(text, x, y, w, h, true);
        p.outline(2.55, 0);
        p.paint(dim ? 0x666666 : 0xffffff);
        cairo_fill(c);
      };
      label("ABC/123", 52.3, 11.4, 87.6, 12.35, plain);
      label("à / À", 206, 8.5, 42.8, 16, !plain);
      if (plain) {
        label("Caps", 9.4, 92, 19.2, 9, layout == 1);
        label("Shift", 12, 118.4, 28.1, 8.3, layout == 2);
        label("Space", 149.4, 142.1, 50.1, 12.7, false);
      }
      // Widths follow the original ink, including the narrow I and the
      // wider ligatures. The signs to the right of each row remain intact.
      struct Key {
        const char *text;
        double width;
        double height = 12.1;
        double shift = 0;
      };
      auto row = [&](int index, std::initializer_list<Key> keys) {
        double x = 19 + (plain ? 13 * index : 0), y = 44 + 26 * index;
        for (auto [text, w, h, shift] : keys) {
          p.label_path(text, x - w / 2, y + shift - h / 2, w, h, false);
          p.outline(2.42, 0);
          p.outline(.2, 0xffffff);
          p.paint(0xffffff);
          cairo_fill(c);
          x += 26;
        }
      };
      if (!plain) {
        auto small = [](const char *s, double w = 8) { return Key{s, w, 12.8, -.55}; };
        auto capital = [](const char *s, double w) { return Key{s, w, 15.55, -.95}; };
        row(0, {small("à"), small("á"), small("â"), small("ä"), {"æ", 13, 9.2, 1},
                small("è"), small("é"), small("ê"), small("ë"), small("ì", 3.8), small("í", 3.8)});
        row(1, {small("î", 5), small("ï", 4.7), small("ò"), small("ó"), small("ô"),
                small("ö"), {"œ", 13, 9.2, 1}, small("ù"), small("ú"), small("û"), small("ü")});
        row(2, {{"ç", 8, 12.5, 1}, {"ñ", 8}, {"ß", 8}, capital("À", 12), capital("Á", 12),
                capital("Â", 12), capital("Ä", 12), {"Æ", 14}, capital("È", 9),
                capital("É", 9), capital("Ê", 9)});
        row(3, {capital("Ë", 9), capital("Ì", 3.8), capital("Í", 3.8), capital("Î", 5),
                capital("Ï", 4.8), capital("Ò", 12), capital("Ó", 12), capital("Ô", 12),
                capital("Ö", 12), {"Œ", 15}, capital("Ù", 10)});
        row(4, {capital("Ú", 10), capital("Û", 10), capital("Ü", 10),
                {"Ç", 11, 14.5, .2}, capital("Ñ", 10)});
      } else {
        if (layout != 2)
          row(0, {{"1", 4.7}, {"2", 8}, {"3", 8}, {"4", 8}, {"5", 8},
                  {"6", 8}, {"7", 8}, {"8", 8}, {"9", 8}, {"0", 8}});
        if (!layout) {
          row(1, {{"q", 8, 12, 1}, {"w", 12, 9.2, .65}, {"e", 9, 9.2, .65},
                  {"r", 5, 9.2, .65}, {"t", 5}, {"y", 8, 12, 1}, {"u", 7.5, 9.2, .65},
                  {"i", 1.65}, {"o", 9, 9.2, .65}, {"p", 8, 12, 1}});
          row(2, {{"a", 8, 9.2}, {"s", 8, 9.2}, {"d", 8}, {"f", 5}, {"g", 8, 12, 1},
                  {"h", 8}, {"j", 3, 14.6}, {"k", 8}, {"l", 1.65}});
          row(3, {{"z", 7, 9.2}, {"x", 8, 9.2}, {"c", 8, 9.2}, {"v", 9, 9.2},
                  {"b", 8}, {"n", 8, 9.2}, {"m", 13, 9.2}});
        } else {
          row(1, {{"Q", 12}, {"W", 14}, {"E", 9}, {"R", 10}, {"T", 10},
                  {"Y", 10}, {"U", 10}, {"I", 1.65}, {"O", 12}, {"P", 9}});
          row(2, {{"A", 12}, {"S", 10}, {"D", 10}, {"F", 9}, {"G", 11},
                  {"H", 10}, {"J", 8}, {"K", 10}, {"L", 9}});
          row(3, {{"Z", 9}, {"X", 10}, {"C", 11}, {"V", 11}, {"B", 10},
                  {"N", 11}, {"M", 12}});
        }
      }
    });
  }
}
} // namespace hud_art
