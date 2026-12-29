// Check indexed fetch, packed and fixed attributes, viewport edges, culling,
// depth and colour masks from Vulkan readback, including the PICA stop order.
#include "shader_draw.h"
#include <math.h>
#include <initializer_list>

using namespace vt;

namespace {
uint8_t vram[pica::kVramBytes], fcram[targets::kFcramBytes];
constexpr uint32_t kBase = 0x18010000, kColour = 0x18020000, kFcram = 0x20000000;

// As tests/pica/t_draw.cpp: attribute 0 float x3 in buffer 0 (VRAM, stride 12), 1 unsigned byte
// x4 and 2 short x2 in buffer 2 (FCRAM, offsets 0 and 4, stride 8), 3 fixed (1, -2, 0.5, 0);
// they feed v0, v3, v1, v2. Six 16-bit indices in VRAM; culling back faces; a 16x16 viewport at
// (-2, 3); DEPTH_COLOR_MASK 0x1F41.
const uint32_t kSetup[][2] = {
    {0x117, 0x2}, {0x116, 0x3}, {0x11B, 0}, {0x11E, 1u << 24 | 15 << 12 | 16},
    {0x06E, 1u << 24 | 15 << 12 | 16}, {0x11D, kColour >> 3}, {0x11C, 0x18030000 >> 3},
    {0x112, 0xF}, {0x113, 0xF}, {0x114, 0x2}, {0x115, 0x2},
    {0x25E, 0x306}, {0x229, 0x100}, {0x253, 0x100}, {0x227, 0x80000100}, {0x228, 6},
    {0x200, kBase >> 3}, {0x201, 0x06DB}, {0x202, 0x30080000}, {0x242, 3}, {0x2B9, 0xA0000003},
    {0x203, 0x10}, {0x204, 0x0}, {0x205, 0x100C0000},
    {0x209, kFcram + 0x100 - kBase}, {0x20A, 0x21}, {0x20B, 0x20080000}, {0x2BB, 0x2130},
    {0x040, 2}, {0x041, 0x420000}, {0x043, 0x420000}, {0x068, 3 << 16 | 0x3FE},
    {0x04C, 1}, {0x04D, 0xBE0000}, {0x04E, 0x3E0000}, {0x06D, 1}, {0x107, 0x1F41},
    {0x232, 3}, {0x233, 0x3E}, {0x234, 0xC000}, {0x235, 0x3F0000}};
const uint16_t kIndices[6] = {3, 5, 4, 6, 5, 3};

void setup(pica::Gpu& g) {
  for (const auto& r : kSetup) put(g, r[0], r[1]);
}

void draw(pica::Gpu& g) {
  put(g, 0x25F, 1);
  put(g, 0x22F, 1);
}

void program(pica::Gpu& g, pipeline::Pipeline& p, unsigned position = 0) {
  g.set_renderer(&p);
  setup(g);
  put(g, 0x2BB, 0x2130 | position);
  put(g, 0x100, 0x00E40100);
  put(g, 0x101, 0x01010000);
  put(g, 0x04C, 0);
  for (uint32_t i = 1; i < 6; ++i) put(g, pica::texenv_reg(i), 0x0FFF0FFF);
  // Colour in byte units = unsigned bytes + signed shorts (default ZW 0,1)
  // plus twice the fixed input. Only the shader scales this to [0,1].
  const uint32_t code[] = {f1(kMov, o(0), v(position), 0, 0),
                           f1(kAdd, r(0), v(3), v(1), 0), f1(kAdd, r(1), v(2), v(2), 0),
                           f1(kAdd, r(2), r(0), r(1), 0), f1(kMul, o(1), c(0), r(2), 0), kEnd};
  const uint32_t d = desc(kAll);
  load(g, code, 6, &d, 1);
  constexpr float k = 1.f / 255;
  uniform(g, 0, k, k, k, k);
  config(g, 0, 0, 2, kMap);
}

void pixels(uint32_t inside) {
  uint8_t rgba[16 * 16 * 4];
  read_pixels(vram, rgba);
  for (unsigned y = 0; y < 16; ++y)
    for (unsigned x = 0; x < 16; ++x) {
      uint32_t value;
      memcpy(&value, rgba + 4 * (16 * y + x), 4);
      const uint32_t expected = x < 14 && y >= 3 ? inside : 0x44332211;
      if (value != expected) printf("pixel %u,%u: %08x expected %08x\n", x, y, value, expected);
      CHECK(value == expected);
    }
}

// Keep depth writes on with the test off. Check coverage independently of
// the stored D24 value, including the interpolated half of each clipped quad.
void clipping(pipeline::Pipeline& p) {
  constexpr float e = 1.f / 1024;
  struct Span { float left, right; };
  constexpr Span spans[] = {{.25f, .25f}, {e, e}, {-e, -e}, {0, 0}, {-e, e},
                            {-1 - e, -1 - e}, {-1 + e, -1 + e}, {-1, -1}, {-1 - e, -1 + e},
                            {-.25f, -.75f}};
  struct Map { uint32_t scale, offset; float a, b; };
  constexpr Map maps[] = {{0xBF0000, 0, -1, 0}, {0xBE0000, 0x3D0000, -.5f, .25f},
                          {0x3E0000, 0x3E8000, .5f, .75f}, {0x3F0000, 0x3F0000, 1, 1},
                          {0xBF0000, 0xB00000, -1, -1.f / 32768},
                          {0xBF0000, 0x3D0000, -1, .25f}, {0x3F0000, 0x3E8000, 1, .75f}};
  for (auto m : maps) for (auto [l, r] : spans) {
    const float quad[4][3] = {{-1, -1, l}, {-1, 1, l}, {1, 1, r}, {1, -1, r}};
    memcpy(vram + (kBase + 0x10 + 3 * 12 - pica::kVramPhysical), quad, sizeof quad);
    memset(vram + 0x20000, 0, 1024);
    memset(vram + 0x30000, 0xAA, 1024);
    p.written(kColour, 1024);
    p.written(0x18030000, 1024);
    pica::Gpu g;
    program(g, p);
    put(g, 0x068, 0);
    put(g, 0x107, 0x1F00);
    put(g, 0x04C, 1);
    put(g, 0x04D, m.scale);
    put(g, 0x04E, m.offset);
    go(g, p);
    CHECK(g.status().stop == pica::Stop::kNone);
    uint8_t rgba[1024];
    read_pixels(vram, rgba);
    for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
      const float z = l + (r - l) * (x + .5f) / 16;
      const bool inside = z >= -1 && z <= 0;
      uint32_t colour, depth;
      memcpy(&colour, rgba + 4 * (16 * y + x), 4);
      memcpy(&depth, vram + 0x30000 + 4 * pica::tiled_index(x, 15 - y, 16), 4);
      if (colour != (inside ? 0x65513E20u : 0u))
        printf("coverage at %u,%u z=%g scale=%g offset=%g colour=%08x\n", x, y, z, m.a, m.b, colour);
      CHECK(colour == (inside ? 0x65513E20u : 0u));
      if (inside) {
        const double expected = fmin(1, fmax(0, m.a * z + m.b)) * 16777215.0;
        CHECK(fabs(double(depth & 0xFFFFFF) - expected) <= 1);
      } else CHECK(depth == 0xAAAAAAAA);
    }
  }
}
}  // namespace

int main() {
  memcpy(vram + (kBase + 0x100 - pica::kVramPhysical), kIndices, sizeof kIndices);
  const float positions[4][3] = {{-1, -1, -.5f}, {-1, 1, -.5f}, {1, 1, -.5f}, {1, -1, -.5f}};
  memcpy(vram + (kBase + 0x10 + 3 * 12 - pica::kVramPhysical), positions, sizeof positions);
  const uint8_t bytes[] = {40, 60, 80, 100};
  const int16_t shorts[] = {-10, 6};
  for (int i = 3; i <= 6; ++i) {
    memcpy(fcram + 0x100 + 8 * i, bytes, 4);
    memcpy(fcram + 0x104 + 8 * i, shorts, 4);
  }
  pipeline::Pipeline p(vram, fcram);
  pica::Gpu g;
  g.set_renderer(&p);
  setup(g);
  draw(g);
  CHECK(line_is(g.status(), "pica: STOP VSH_ENTRYPOINT (0x2BA) frame 0"));

  // Every draw starts with the same VRAM. A counter-clockwise quad
  // covers [0,14) x [3,16) after clipping the viewport to the target.
  struct Case {
    unsigned cull, mask, position, depth;
    uint32_t expected;
  };
  const Case cases[] = {
    {1, 0x1F41, 0, 255, 0x44332211}, {2, 0x1F41, 0, 255, 0x65513E20},
    {1, 0x1F41, 0, 255, 0x44332211}, {0, 0x0C40, 4, 0, 0x65512211},
    {2, 0x1F41, 4, 0, 0x44332211}
  };
  for (auto t : cases) {
    const uint8_t abgr[] = {0x44, 0x33, 0x22, 0x11};
    for (unsigned i = 0; i < 256; ++i)
      memcpy(vram + (kColour - pica::kVramPhysical) + 4 * i, abgr, 4);
    memset(vram + 0x30000, t.depth, 1024);
    p.written(kColour, 1024);
    pica::Gpu h;
    program(h, p, t.position);
    put(h, 0x040, t.cull);
    put(h, 0x107, t.mask);
    go(h, p);
    CHECK(h.status().stop == pica::Stop::kNone);
    pixels(t.expected);
    uint32_t z;
    memcpy(&z, vram + 0x30000 + 4 * pica::tiled_index(4, 6, 16), 4);
    CHECK((z >> 24) == t.depth);
    if (t.expected == 0x65513E20) CHECK((z & 0xFFFFFF) == 0x800000);
    else CHECK((z & 0xFFFFFF) == (t.depth ? 0xFFFFFF : 0));
  }
  clipping(p);
  // A nonfinite map has no defined D24 conversion.
  for (bool offset : {false, true}) {
    pica::Gpu h;
    program(h, p);
    put(h, 0x04C, 1);
    put(h, 0x04D, offset ? 0xBF0000 : 0x7F0000);
    put(h, 0x04E, offset ? 0x7F0001 : 0x3E0000);
    draw(h);
    CHECK(line_is(h.status(), offset ? "pica: STOP DEPTHMAP_OFFSET (0x04E) frame 0"
                                     : "pica: STOP DEPTHMAP_SCALE (0x04D) frame 0"));
  }
  // An accepted draw prevents switching the target before a flush.
  {
    pica::Gpu h;
    program(h, p);
    draw(h);
    CHECK(h.status().stop == pica::Stop::kNone && p.save_refusal());
    put(h, 0x11D, (kColour + 0x4000) >> 3);
    draw(h);
    CHECK(line_is(h.status(), "pica: STOP COLORBUFFER_LOC (0x11D) frame 0"));
  }
  // Out-of-range mesh reads fail before any shader runs.
  {
    pica::Gpu h;
    h.set_renderer(&p);
    setup(h);
    put(h, 0x209, 0x0FFFFFF0);
    draw(h);
    CHECK(line_is(h.status(), "pica: STOP ATTRIBBUFFER2_OFFSET (0x209) frame 0"));
    pica::Gpu i;
    i.set_renderer(&p);
    setup(i);
    put(i, 0x227, 0x80600000);
    draw(i);
    CHECK(line_is(i.status(), "pica: STOP INDEXBUFFER_CONFIG (0x227) frame 0"));
  }

  return pass("pipeline");
}
