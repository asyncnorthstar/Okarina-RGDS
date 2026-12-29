// The hand-drawn alphabet can be tested independently of a game image.
#include <array>

#include "pica_test.h"
#include "replay/lettering.h"

namespace {
using Cell = std::array<uint8_t, 64 * 64>;

Cell draw(uint32_t c) {
  Cell a, b;
  a.fill(0x55);
  b.fill(0xaa);
  CHECK(lettering::rasterize(c, a.data()));
  CHECK(lettering::rasterize(c, b.data()));
  CHECK(a == b);
  CHECK((a == Cell{}) == (c == ' ' || c == 0xa0));
  return a;
}

bool ink(const Cell& cell, int left, int top, int right, int bottom) {
  for (int y = top; y < bottom; ++y)
    for (int x = left; x < right; ++x)
      if (cell[64 * y + x]) return true;
  return false;
}
}  // namespace

int main() {
  // Printable ASCII and Latin-1, plus ligatures, punctuation and the fill.
  for (unsigned i = 32; i <= 126; ++i) draw(i);
  for (unsigned i = 160; i <= 255; ++i) draw(i);
  for (char32_t c : {U'Œ', U'œ', U'Ÿ', U'—', U'“', U'„', U'€', U'◆'}) draw(c);
  Cell scratch;
  for (uint32_t c : {0u, 31u, 127u, 159u, 0x3042u, 0xd800u, 0xffffffffu})
    CHECK(!lettering::rasterize(c, scratch.data()));

  // A rounded counter, fractional edges, and no ink in the centre.
  Cell ring = draw('O');
  CHECK(ink(ring, 8, 24, 16, 40));
  CHECK(!ink(ring, 22, 24, 34, 40));
  CHECK(std::any_of(ring.begin(), ring.end(), [](uint8_t v) { return v && v != 255; }));

  // Upright, including the accent above the base and the descender below it.
  Cell plain = draw('A'), marked = draw(U'Ä');
  CHECK(!ink(plain, 0, 0, 64, 13));
  CHECK(ink(marked, 0, 0, 32, 13) && ink(marked, 32, 0, 64, 13));
  CHECK(!ink(marked, 30, 0, 34, 13));
  CHECK(std::equal(marked.begin() + 14 * 64, marked.end(), plain.begin() + 14 * 64));
  CHECK(!ink(draw('o'), 0, 54, 64, 64) && ink(draw('g'), 0, 54, 64, 64));
  CHECK(draw('I') == draw('l'));
  CHECK(draw(U'ß') != draw('B'));
  return pass("lettering");
}
