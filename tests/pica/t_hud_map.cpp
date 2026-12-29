// Synthetic map layers in Vulkan row order. No game data.
#include <array>
#include <vector>

#include "pica_test.h"
#include "replay/hud-map.h"

namespace {
using Pixel = std::array<uint8_t, 4>;
constexpr Pixel clear{}, shadow{5, 16, 23, 137}, land{15, 141, 130, 137};
constexpr Pixel water{7, 86, 89, 137}, road{54, 206, 196, 137}, rim{220, 230, 245, 137};
std::vector<uint8_t> src(128 * 128 * 4), dst(512 * 512 * 4, 0xff);

void box(int x, int y, int w, int h, Pixel ink) {
  for (int j = y; j < y + h; ++j)
    for (int i = x; i < x + w; ++i) memcpy(src.data() + 4 * (128 * j + i), ink.data(), 4);
}

Pixel at(int x, int y) {
  Pixel p;
  memcpy(p.data(), dst.data() + 4 * (512 * y + x), 4);
  return p;
}
}  // namespace

int main() {
  box(0, 0, 67, 42, shadow);
  box(3, 3, 61, 36, land);
  box(6, 6, 12, 12, water);
  box(8, 8, 8, 8, clear);
  // A diagonal road crosses a horizontal road, next to a closed outline.
  box(22, 14, 14, 1, road);
  for (int i = 0; i < 13; ++i) box(23 + i, 8 + i, 1, 1, road);
  box(43, 7, 14, 14, rim);
  box(44, 8, 12, 12, land);
  box(127, 110, 1, 18, rim);
  const auto original = src;
  hud_map::render(src.data(), dst.data());
  CHECK(src == original);
  CHECK(at(4, 40) == shadow && at(80, 90) == land);
  CHECK(at(27, 44) == water && at(44, 44) == clear);
  CHECK(at(117, 58) == road && at(102, 42) == road && at(136, 58) == road);
  CHECK(at(174, 54) == rim && at(226, 54) == rim && at(196, 54) == land);
  CHECK(at(510, 490) == rim && at(510, 24) == clear);
  bool antialiased = false;
  for (size_t j = 3; j < dst.size(); j += 4) {
    CHECK(dst[j] <= shadow[3]);
    if (dst[j] && dst[j] < shadow[3]) antialiased = true;
  }
  CHECK(antialiased);
  box(0, 0, 128, 128, {255, 255, 255, 0});
  hud_map::render(src.data(), dst.data());
  CHECK(std::all_of(dst.begin(), dst.end(), [](uint8_t v) { return !v; }));
  return pass("hud_map");
}
