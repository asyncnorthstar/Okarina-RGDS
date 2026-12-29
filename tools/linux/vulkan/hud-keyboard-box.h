#pragma once
// The US game draws an entire keyboard as one 324x166 quad.
// These are the key centres and lettering bounds within each layout.
namespace hud_art {
inline Box keyboard_box(bool plain, int layout, int x, int y, const uint8_t *texel = nullptr) {
  if (y < 30) {
    if (x >= 50 && x < 142 && y >= 9 && y < 26) return {50, 9, 142, 26, Fill::Across};
    if (x >= 204 && x < 251 && y >= 7 && y < 27) return {204, 7, 251, 27, Fill::Across};
    return {};
  }
  if (y < 32 || y >= 160) return {};
  const int row = (y - 32) / 26;
  if (plain) {
    if (row == 2 && x >= 8 && x < 30 && y >= 90 && y < 104) return {8, 90, 30, 104};
    if (row == 3 && x >= 10 && x < 42 && y >= 116 && y < 129) return {10, 116, 42, 129};
    if (row == 4 && x >= 147 && x < 202 && y >= 140 && y < 157)
      return {147, 140, 202, 157, Fill::Across};
  }
  // The Shift layout has symbols where the digits would be. The last
  // row of the accented layout ends in punctuation and currency signs.
  constexpr int counts[] = {10, 10, 9, 7, 0};
  int count = plain ? (row == 0 && layout == 2 ? 0 : counts[row]) : (row == 4 ? 5 : 11);
  int first = 19 + (plain ? 13 * row : 0);
  if (x < first - 12) return {};
  int column = (x - first + 12) / 26;
  if (column >= count) return {};
  int cx = first + column * 26, cy = 44 + row * 26;
  int half = plain && row == 0 ? 7 : 9;
  int top = cy - (!plain && row >= 2 ? 11 : 9);
  if (x < cx - half || x >= cx + half || y < top || y >= cy + 9) return {};
  // Opaque beige texels belong to the key. Its printed ink is grey
  // or darker than the stone even on the edge of a letter.
  if (texel && texel[3] == 255 && texel[0] >= 170 && texel[0] > texel[2]) return {};
  return {cx - half, top, cx + half, cy + 9, Fill::Across};
}
} // namespace hud_art
