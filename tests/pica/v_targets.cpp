// Exercise PICA attachment ownership using real draws and independent VRAM sentinels.
#include "pipeline.h"
#include "session_test.h"

namespace {
using namespace st;
using vt::put;

uint8_t vram[pica::kVramBytes];
constexpr uint32_t bytes = kDrawW * kDrawH * 4;
uint8_t* const colour = vram + (kColourPhys - pica::kVramPhysical);
uint8_t* const depth = vram + (kDepthPhys - pica::kVramPhysical);

void paint(pica::Gpu& g) {
  put(g, 0x25F, 1);
  put(g, 0x22F, 1);
  CHECK(g.status().stop == pica::Stop::kNone);
}

void exercise(bool rgb, bool z) {
  memset(colour, 0x35, bytes);
  memset(depth, 0xCA, bytes);
  pipeline::Pipeline p(vram, nullptr);
  pica::Gpu g;
  g.set_renderer(&p);
  List list;
  list.w = draw_setup();
  list.uniform(20, 0, 0);
  list.put(0x113, rgb ? 15 : 0);
  list.put(0x115, z ? 2 : 0);
  list.put(0x107, 0x1F00);
  g.submit(list.w.data(), list.w.size());
  paint(g);
  CHECK(p.save_refusal() && strstr(p.save_refusal(), rgb ? "colour buffer" : "depth buffer"));
  CHECK(!p.sync(kColourPhys + bytes - 1, 1, true));
  CHECK(p.sync(kColourPhys + bytes, 1, true));
  CHECK(!p.sync(kDepthPhys - 1, 2, true));
  CHECK(p.sync(kDepthPhys - 1, 1, true));

  // Moving either attachment before the flush names its exact register.
  uint32_t stop;
  for (auto id : {0x11Cu, 0x11Du}) {
    const auto saved = g.reg(id);
    put(g, id, 0x18200000 >> 3);
    CHECK(!p.flush(g, &stop) && stop == id);
    put(g, id, saved);
  }
  CHECK(p.flush(g, &stop) && !p.save_refusal());
  CHECK(colour[0] == 0x35 && depth[0] == 0xCA);
  if (!rgb) memset(colour, 0xDA, bytes);
  if (!z) memset(depth, 0xB1, bytes);
  CHECK(p.sync(kColourPhys, 1, false));
  // Reading one attachment does not copy the other one.
  CHECK(depth[0] == (z ? 0xCA : 0xB1));
  CHECK(colour[0] == (rgb ? 0xFF : 0xDA));
  p.finish();
  CHECK(!p.failure());
  for (unsigned i = 0; i < bytes; ++i) {
    constexpr uint8_t red[] = {255, 0, 0, 255};
    constexpr uint8_t half[] = {0, 0, 128, 0xCA};  // D24 at 0.5, stencil unchanged
    CHECK(colour[i] == (rgb ? red[i % 4] : 0xDA));
    CHECK(depth[i] == (z ? half[i % 4] : 0xB1));
  }

  // An invalidate without a flush discards the next draw.
  memset(colour, 0, bytes);
  p.written(kColourPhys, bytes);
  paint(g);
  CHECK(p.invalidate(g, &stop) && !p.save_refusal());
  p.finish();
  for (unsigned i = 0; i < bytes; ++i) CHECK(colour[i] == 0);
}
}  // namespace

int main() {
  const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
  const float vertices[][8] = {{-1, -1, -0.5f, 1, 1, 0, 0, 1}, {1, -1, -0.5f, 1, 1, 0, 0, 1},
                               {1, 1, -0.5f, 1, 1, 0, 0, 1}, {-1, 1, -0.5f, 1, 1, 0, 0, 1}};
  memcpy(vram + 0x10100, indices, sizeof indices);
  memcpy(vram + 0x10200, vertices, sizeof vertices);
  exercise(true, true);
  exercise(true, false);
  exercise(false, true);
  return pass("targets");
}
