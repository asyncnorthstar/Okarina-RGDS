// Exercise the Vulkan Session without a graphics driver. Record the calls made
// to the renderer and round-trip its panel metadata and pixels with renderer.bin.
#include "replay.h"
#include "replay-native.h"
#include "panel-state.h"
#include "session_test.h"

PanelSizes panel_sizes = DEFAULT_PANEL_SIZES;

namespace boss {
bool dual = true;
const uint8_t* panel[2];
int draws, copies, writes, uploads;

DrawResult draw(const pica::Gpu&, const pica::Draw&, const pica::Framebuffer& fb,
                const uint8_t*, const uint8_t*, hud::Classifier&, const uint32_t*,
                const uint32_t*, const uint32_t*) {
  CHECK(fb.colour_addr == st::kColourPhys);
  ++draws;
  return {};
}

void written(uint32_t, uint32_t) { ++writes; }
void framebuffer_written(uint8_t*, const uint8_t* dst, uint32_t bytes,
                         const pica::TextureCopy* copy) {
  CHECK(dst == panel[0] && bytes == 208);
  CHECK(copy ? dst[0] == 0xab && dst[96] == uint8_t(96 * 7 + 3) : dst[0] == 3);
}
void display_transfer(const pica::Transfer& t, uint32_t, uint8_t*, uint8_t* dst) {
  panel[t.in_h == 320] = dst;
}

const char* copy_colour(uint8_t* vram, uint32_t src, uint32_t size,
                        uint32_t dst, uint32_t bytes, bool gaps) {
  CHECK(src == pica::kVramPhysical && dst == 0x20100000);
  CHECK(gaps && size == 192 && bytes == 208);
  if (++copies > 1) return "test refusal";
  memset(vram, 0xab, size);
  return nullptr;
}

const uint8_t* panel_address(int i, int slot) {
  CHECK(slot == 0);
  return panel[i];
}
void describe_panels(PanelState& s) {
  s.count[0] = s.count[1] = 1;
  s.crop[0][0] = true;
}
bool write_panels(FILE* f, const PanelState& s) {
  return s.write(f, [&](int i, int, uint32_t n) {
    std::vector<uint8_t> pixels(n, 12 + i);
    return fwrite(pixels.data(), 1, n, f) == n;
  });
}
void upload_panel(int i, int slot, const uint8_t* rgba) {
  CHECK(slot == 0 && rgba[PanelState::bytes(i) - 1] == 12 + i);
  ++uploads;
}
void load_panels(PanelState& s, const uint8_t* address[2][PanelState::slots]) {
  CHECK(s.crop[0][0] && !s.crop[1][0]);
  for (int i = 0; i < 2; ++i) panel[i] = address[i][0];
}
}  // namespace boss

int main(int argc, char** argv) {
  using namespace st;
  CHECK(argc == 2);
  Session* s = session_open();
  CHECK(s);
  List list;
  list.w = draw_setup();
  list.draw();
  list.put(0x111, 1);
  list.put(0x110, 1);
  list.put(0x010, 0x12345678);
  Frame f;
  f.list(kLinear, list.w);
  for (int h : {400, 320}) {
    uint32_t dim = (uint32_t(h) << 16) | 240;
    f.gx({3, kBottomIn, h == 320 ? kBottomOut : kTopOut, dim, dim, 0x1000});
    f.fbinfo(true);
  }
  f.memory(kTopOut, 208);
  f.gx({4, kVram, kTopOut, 192, 6, 0x10006, 12});
  f.fbinfo(true);
  auto bytes = f.record(0);
  CHECK(session_frame(s, bytes.data(), bytes.size(), 0, nullptr) == 0);
  CHECK(boss::draws == 1 && boss::writes == 4 && boss::copies == 1);
  CHECK(session_save(s, argv[1]));
  session_close(s);
  CHECK(session_check_state(argv[1], 1) && boss::uploads == 0);
  // Launcher checks use the requested layout without a live Vulkan session.
  boss::dual = false;
  const int w[] = {640, 640}, h[] = {384, 480};
  CHECK(session_check_panels(argv[1], 1, 2, w, h));
  CHECK(!session_check_panels(argv[1], 2, 2, w, h));
  CHECK(!session_check_panels(argv[1], 1, 1, w, h));
  CHECK(!session_check_panels(argv[1], 1, 0, w, h));
  CHECK(boss::uploads == 0 && PanelHeight(0) == 800);
  boss::dual = true;
  uint32_t next, rows;
  s = session_open_state(argv[1], &next);
  CHECK(s && next == 1 && boss::uploads == 2);
  const auto* top = session_screen(s, 0, &rows);
  CHECK(top == boss::panel[0] && rows == 400);
  CHECK(session_screen(s, 1, &rows) == boss::panel[1] && rows == 320);
  for (unsigned j = 0; j < 208; ++j)
    CHECK(top[j] == (j >= 96 && j < 112 ? uint8_t(j * 7 + 3) : 0xab));
  bytes = f.record(next);
  CHECK(session_frame(s, bytes.data(), bytes.size(), next, nullptr) == 3);
  CHECK(strstr(session_line(s), "GX TextureCopy test refusal frame 1"));
  session_close(s);
  return pass("vulkan-session");
}
