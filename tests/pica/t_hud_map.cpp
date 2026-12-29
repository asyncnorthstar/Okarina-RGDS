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

// Count bright runs in an upright scanline through a landmark.
int crossings(int x0, int x1, int y) {
  int n = 0;
  bool inside = false;
  for (int x = x0; x < x1; ++x) {
    bool bright = at(x, 511 - y)[0] > 140;
    if (bright && !inside) ++n;
    inside = bright;
  }
  return n;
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

  // An isolated path marker has no segment to trace. A broad water
  // feature keeps its interior, including maps with no land colour.
  constexpr Pixel pool{2, 191, 167, 119}, dot{70, 206, 189, 119};
  box(32, 32, 40, 40, pool);
  box(41, 47, 1, 1, dot);
  hud_map::render(src.data(), dst.data());
  CHECK(at(180, 190) == pool && at(166, 190) == dot);

  // Give the tracer a synthetic palette. The same image without a
  // landmark must have no extra lines. The tree has two separate rings.
  box(0, 0, 128, 128, land);
  box(0, 0, 8, 8, rim);
  box(8, 0, 8, 8, water);
  box(16, 0, 8, 8, pool);
  hud_map::render(src.data(), dst.data());
  CHECK(crossings(248, 368, 58) == 0);
  hud_map::render(src.data(), dst.data(), hud_map::FieldStyle::Kokiri);
  CHECK(crossings(248, 368, 58) == 4);
  CHECK(at(313, 453) == land);
  // The straight pier reaches the rectangular platform at both water
  // levels. Its centre and the step in the house stay open.
  for (auto map : {hud_map::FieldStyle::Lake, hud_map::FieldStyle::DrainedLake}) {
    hud_map::render(src.data(), dst.data(), map);
    for (int y = 150; y <= 206; ++y) CHECK(at(116, 511 - y) == rim);
    CHECK(crossings(102, 140, 214) == 2);
    CHECK(crossings(120, 144, 142) == 2);
    CHECK(at(116, 511 - 214)[0] < 140);
    CHECK(at(130, 511 - 136) == rim);
    for (int y = 132; y <= 246; ++y) CHECK(at(116, 511 - y)[3] == land[3]);
  }

  // Area 17 has dark green on both sides of the usual shadow threshold.
  // Both light interiors must reach the outline even across darker texels.
  constexpr Pixel dark{1, 47, 40, 137}, darker{1, 35, 40, 137};
  box(0, 0, 128, 128, clear);
  box(12, 72, 60, 44, shadow);
  box(14, 74, 56, 40, rim);
  box(15, 75, 54, 38, dark);
  box(15, 75, 27, 38, darker);
  for (int x : {36, 57}) {
    box(x - 6, 83, 13, 13, rim);
    box(x - 5, 84, 11, 11, road);
    box(x - 5, 84, 1, 11, land);
    box(x, 89, 1, 1, shadow);
  }
  hud_map::render(src.data(), dst.data(), hud_map::FieldStyle::Area17);
  CHECK(at(52, 360) == shadow && at(44, 360) == clear);
  CHECK(at(120, 415) == Pixel({1, 41, 40, 137}));
  CHECK(at(240, 415) == at(120, 415));
  for (int x : {36, 57}) {
    for (int i = (x - 5) * 4 + 1; i < (x + 6) * 4 - 1; ++i) CHECK(at(i, 358) == road);
    CHECK(at((x - 6) * 4 + 2, 358) == rim);
    CHECK(at((x + 7) * 4 + 2, 358) == at(120, 415));
  }

  // The same colours that form a path on the standard map fill an entire
  // building on a dark sheet. Mixed blocks near the rim remain filled.
  box(0, 0, 128, 128, clear);
  box(0, 0, 128, 18, shadow);
  box(3, 3, 122, 12, water);
  box(6, 5, 14, 8, rim);
  box(7, 6, 12, 6, road);
  box(7, 6, 1, 6, {53, 161, 151, 137});
  box(22, 7, 1, 1, {0, 38, 38, 137});
  box(2, 1, 1, 1, {0, 68, 64, 137});
  hud_map::render(src.data(), dst.data());
  const auto baseline = dst;
  hud_map::render(src.data(), dst.data(), hud_map::FieldStyle::Dark);
  for (size_t j = 3; j < dst.size(); j += 4) CHECK(dst[j] == baseline[j]);
  const auto fill = at(50, 34);
  CHECK(fill[1] > 190 && at(26, 34) == rim);
  for (int x = 29; x < 75; ++x) CHECK(at(x, 34) == fill);
  CHECK(at(90, 30) == at(110, 30) && at(10, 6)[1] < 30);

  // A dim part of the spiral on field 18 must join the brighter stroke.
  box(6, 5, 14, 8, water);
  box(6, 8, 14, 1, rim);
  box(12, 8, 2, 1, {120, 209, 195, 137});
  hud_map::render(src.data(), dst.data(), hud_map::FieldStyle::Area18);
  for (int x = 27; x < 77; ++x) CHECK(at(x, 34) == at(27, 34));
  CHECK(at(50, 34)[0] > 190);

  // A room has a translucent backdrop and an independent wall opacity.
  // Include a hole, a doorway and an opaque mark at the texture boundary.
  constexpr Pixel frame{0, 0, 0, 68}, floor{17, 68, 51, 85}, glow{68, 119, 102, 119};
  constexpr Pixel wall{170, 170, 170, 153}, mark{255, 0, 0, 255};
  box(0, 0, 128, 128, {255, 255, 255, 0});
  box(4, 4, 80, 84, frame);
  box(14, 14, 52, 52, glow);
  box(15, 15, 50, 50, wall);
  box(16, 16, 48, 48, floor);
  box(26, 26, 18, 18, frame);
  box(60, 35, 10, 4, floor);
  box(127, 0, 1, 1, mark);
  const auto room = src;
  hud_map::room(src.data(), dst.data());
  CHECK(src == room && at(0, 0)[3] == 0 && at(510, 2) == mark);
  CHECK(at(32, 32) == frame && at(132, 132) == frame);
  CHECK(at(58, 140) == glow && at(62, 140) == wall);
  CHECK(at(82, 140) == floor && at(258, 146) == floor);
  CHECK(at(15, 80)[3] > 0 && at(15, 80)[3] < frame[3]);

  // Glow in a narrow recess has the same alpha as a wall on DDAN 04.
  constexpr Pixel dim{119, 153, 136, 136}, pale{255, 255, 221, 102};
  box(0, 0, 128, 128, frame);
  box(25, 30, 3, 14, wall);
  box(26, 30, 1, 13, dim);
  box(60, 30, 2, 3, pale);
  hud_map::room(src.data(), dst.data());
  CHECK(at(102, 150) == wall && at(110, 150) == wall);
  CHECK(at(106, 150) == dim && at(243, 125) == pale);
  constexpr Pixel faint_wall{170, 170, 170, 136};
  box(25, 30, 3, 14, frame);
  box(26, 30, 1, 14, faint_wall);
  hud_map::room(src.data(), dst.data());
  CHECK(at(106, 150) == faint_wall);

  // A shallow step has a short flat top between two straight walls.
  box(0, 0, 128, 128, frame);
  box(19, 47, 22, 7, glow);
  box(20, 48, 20, 2, floor);
  box(20, 50, 20, 1, wall);
  box(29, 50, 2, 1, glow);
  box(28, 51, 4, 1, wall);
  hud_map::room(src.data(), dst.data());
  CHECK(at(120, 206) == wall && at(120, 202) == glow);
  return pass("hud_map");
}
