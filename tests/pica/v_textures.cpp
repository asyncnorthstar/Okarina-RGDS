// Sample the guest's tiled textures through the reference Vulkan pipeline.
#include "pipeline.h"
#include "texture.h"
#include "vsh_test.h"
#include <initializer_list>

using namespace vt;

namespace {

uint8_t vram[pica::kVramBytes];
uint8_t fcram[targets::kFcramBytes];

uint8_t* mem(uint32_t pa) { return vram + (pa - pica::kVramPhysical); }
// An 8x8 RGBA8 texture at `pa`: texel (x, y), y the row in memory, is R = 16x + y, G = 32y,
// B = 7, A = 0xFF, stored as the bytes A, B, G, R at the tiled index.
void rgba8(uint32_t pa) {
  for (uint32_t y = 0; y < 8; ++y)
    for (uint32_t x = 0; x < 8; ++x) {
      uint8_t* p = mem(pa) + 4 * pica::tiled_index(x, y, 8);
      p[0] = 0xFF, p[1] = 7, p[2] = uint8_t(32 * y), p[3] = uint8_t(16 * x + y);
    }
}

// A draw (a quad over a 16x16 target, o0 the position, o1 the colour) with the
// game's output map, so texcoord0 is o2.xy, and stage 0 replacing with texture 0.
const uint32_t kSetup[][2] = {
    {0x117, 0x2}, {0x116, 0x3}, {0x11B, 0}, {0x11E, 1u << 24 | 15 << 12 | 16},
    {0x06E, 1u << 24 | 15 << 12 | 16}, {0x11D, 0x18020000 >> 3}, {0x11C, 0x18030000 >> 3},
    {0x112, 0xF}, {0x113, 0xF}, {0x114, 0x2}, {0x115, 0x2},
    {0x25E, 0x306}, {0x229, 0x100}, {0x253, 0x100}, {0x227, 0x80000100}, {0x228, 6},
    {0x200, 0x18010000 >> 3}, {0x201, 0xFF}, {0x202, 0x10000000}, {0x242, 1}, {0x2B9, 0xA0000001},
    {0x203, 0x200}, {0x204, 0x10}, {0x205, 0x20200000}, {0x2BB, 0x10},
    {0x041, 0x420000}, {0x043, 0x420000}, {0x04C, 0}, {0x06D, 1}, {0x107, 0x0F00},
    {0x100, 0x00E40100}, {0x101, 0x01010000},
    {0x0C0, 0x00030003}, {0x080, 0x00011001}, {0x064, 1}, {0x082, 8u << 16 | 8}, {0x083, 0},
    {0x084, 0}, {0x085, 0x18040000 >> 3}, {0x08E, pica::kTexRGBA8}};

void draw(pica::Gpu& g, pipeline::Pipeline& p) {
  g.set_renderer(&p);
  for (const auto& r : kSetup) put(g, r[0], r[1]);
  for (uint32_t i = 1; i < 6; ++i) put(g, pica::texenv_reg(i), 0x0FFF0FFF);
  const uint32_t code[] = {f1(kMov, o(0), v(0), 0, 0), f1(kMov, o(1), v(1), 0, 0),
                           f1(kMov, o(2), v(1), 0, 0), kEnd};
  const uint32_t d = desc(kAll);
  load(g, code, 4, &d, 1);
  config(g, 0, 0, 3, kMap);
  put(g, 0x25F, 1);
  put(g, 0x22F, 1);
}

void pixels(pica::Gpu& g, pipeline::Pipeline& p, uint8_t* px) {
  put(g, 0x111, 1);
  CHECK(g.status().stop == pica::Stop::kNone);
  p.finish();
  CHECK(!p.failure());
  for (uint32_t y = 0; y < 16; ++y)
    for (uint32_t x = 0; x < 16; ++x) {
      auto* q = mem(0x18020000) + 4 * pica::tiled_index(x, 15 - y, 16);
      for (int c = 0; c < 4; ++c) px[4 * (16 * y + x) + c] = q[3 - c];
    }
}

}  // namespace

int main() {
  uint8_t px[16 * 16 * 4];
  // Through the pipeline: an 8x8 RGBA8 texture over the 16x16 quad (texcoords 0..1 from the
  // colour attribute's x, y), then each stop of a texture read in its order.
  {
    const uint16_t quad_index[6] = {0, 1, 2, 0, 2, 3};
    memcpy(mem(0x18010100), quad_index, sizeof quad_index);
    const float quad[4][8] = {{-1, -1, -0.5f, 1, 0, 0, 0, 1}, {1, -1, -0.5f, 1, 1, 0, 0, 1},
                              {1, 1, -0.5f, 1, 1, 1, 0, 1}, {-1, 1, -0.5f, 1, 0, 1, 0, 1}};
    memcpy(mem(0x18010200), quad, sizeof quad);
    rgba8(0x18040000);
    pipeline::Pipeline p(vram, fcram);
    pica::Gpu g;
    draw(g, p);
    CHECK(g.status().stop == pica::Stop::kNone);
    // Pixel (x, y) of the buffer, window row y, samples texel (x / 2, 7 - y / 2) of memory.
    pixels(g, p, px);
    for (uint32_t y = 0; y < 16; ++y)
      for (uint32_t x = 0; x < 16; ++x) {
        const uint8_t* q = px + 4 * (16 * y + x);
        CHECK(q[0] == 16 * (x / 2) + (7 - y / 2) && q[1] == 32 * (7 - y / 2) && q[2] == 7);
      }
    // Swapping the U and V outputs changes the sampled texel.
    {
      pica::Gpu h;
      draw(h, p);
      CHECK(h.status().stop == pica::Stop::kNone);
      put(h, 0x052, 0x1F100C0D);  // o2: x texcoord0 v, y texcoord0 u
      put(h, 0x25F, 1);
      put(h, 0x22F, 1);
      CHECK(h.status().stop == pica::Stop::kNone);
      pixels(h, p, px);
      for (uint32_t y = 0; y < 16; ++y)
        for (uint32_t x = 0; x < 16; ++x) {
          const uint8_t* q = px + 4 * (16 * y + x);
          CHECK(q[0] == 16 * (y / 2) + (7 - x / 2) && q[1] == 32 * (7 - x / 2) && q[2] == 7);
        }
      // And back: the first program again, no new one.
      put(h, 0x052, kMap[2]);
      put(h, 0x25F, 1);
      put(h, 0x22F, 1);
      CHECK(h.status().stop == pica::Stop::kNone);
      pixels(h, p, px);
      CHECK(px[4 * (16 * 3 + 12)] == 16 * 6 + 6 && px[4 * (16 * 3 + 12) + 1] == 32 * 6);
    }
    // Wrap values 6 and 7 are repeat, each axis by its own field (ORACLE-NOTE:
    // docs/oracle/texture-wrap-and-dot3.md, section 2): texcoords -1..1 over the 16x16 quad, so
    // pixel (x, y) samples u = (x + 0.5) / 8 - 1, texel index floor(8u) = x - 8, which repeat
    // makes x mod 8. PARAM 0x00007700 (the game's, S = T = 7): pixel (x, y) shows texel
    // (x mod 8, 7 - y mod 8) of memory. PARAM 0x00006000 (S = 6, T = 0 clamp to edge): the rows
    // whose v is below 0 (window rows 0-7) take v's texel row 0, memory row 7.
    {
      const float wide[4][8] = {{-1, -1, -0.5f, 1, -1, -1, 0, 1}, {1, -1, -0.5f, 1, 1, -1, 0, 1},
                                {1, 1, -0.5f, 1, 1, 1, 0, 1}, {-1, 1, -0.5f, 1, -1, 1, 0, 1}};
      memcpy(mem(0x18010200), wide, sizeof wide);
      const uint32_t params[2] = {0x00007700, 0x00006000};
      for (const uint32_t param : params) {
        pica::Gpu h;
        draw(h, p);
        put(h, 0x083, param);
        put(h, 0x25F, 1);
        put(h, 0x22F, 1);
        CHECK(h.status().stop == pica::Stop::kNone);
        pixels(h, p, px);
        uint32_t wrong = 0;
        for (uint32_t y = 0; y < 16; ++y)
          for (uint32_t x = 0; x < 16; ++x) {
            const uint8_t* q = px + 4 * (16 * y + x);
            const uint32_t tx = x % 8, ty = param == 0x00007700 || y >= 8 ? 7 - y % 8 : 7;
            wrong += q[0] != 16 * tx + ty || q[1] != 32 * ty || q[2] != 7;
          }
        if (wrong != 0) printf("PARAM 0x%08X: %u pixels wrong\n", param, wrong);
        CHECK(wrong == 0);
      }
      memcpy(mem(0x18010200), quad, sizeof quad);
    }

    // Change the final texel at the same address.
    mem(0x18040000)[255] = 0x99;
    p.written(0x18040000 + 255, 1);
    put(g, 0x25F, 1);
    put(g, 0x22F, 1);
    pixels(g, p, px);
    CHECK(px[4 * 15] == 0x99);

    // Pack a different pattern per mip level. Min LOD selects the 8x8 level at 2x.
    for (auto format : {pica::kTexIA4, pica::kTexA4}) {
      auto* data = mem(0x18040000);
      for (unsigned level : {0u, 1u}) {
        unsigned w = 16 >> level;
        for (unsigned y = 0; y < w; ++y)
          for (unsigned x = 0; x < w; ++x) {
            unsigned i = pica::tiled_index(x, y, w);
            uint8_t v = uint8_t(x * 37 + y * 11 + level * 5 + 3);
            if (format == pica::kTexIA4) data[i] = v;
            else if (i & 1) data[i / 2] = (data[i / 2] & 15) | (v << 4);
            else data[i / 2] = (data[i / 2] & 240) | (v & 15);
          }
        data += format == pica::kTexIA4 ? w * w : w * w / 2;
      }
      p.written(0x18040000, 320);
      for (unsigned level : {0u, 1u}) {
        put(g, 0x082, 16 << 16 | 16);
        put(g, 0x08E, format);
        put(g, 0x084, level << 24 | 1 << 16);
        put(g, 0x25F, 1);
        put(g, 0x22F, 1);
        pixels(g, p, px);
        for (unsigned y = 0; y < 16; ++y)
          for (unsigned x = 0; x < 16; ++x) {
            uint8_t v = uint8_t((x >> level) * 37 + ((15 - y) >> level) * 11 + level * 5 + 3);
            int grey = format == pica::kTexIA4 ? (v >> 4) * 17 : 0;
            auto* q = px + 4 * (16 * y + x);
            CHECK(q[0] == grey && q[1] == grey && q[2] == grey && q[3] == (v & 15) * 17);
          }
      }
    }

    struct Case {
      uint32_t reg, value;
      const char* line;
    };
    const Case cases[] = {
        // texture 3 on
        {0x080, 0x00011401, "pica: STOP TEXUNIT_CONFIG (0x080) frame 0"},
        {0x08E, 14, "pica: STOP TEXUNIT0_TYPE (0x08E) frame 0"},
        {0x052, 0x1F101F0C, "pica: STOP SH_OUTMAP_O0 (0x050) frame 0"},
        {0x085, 0x18600000 >> 3, "pica: STOP TEXUNIT0_ADDR1 (0x085) frame 0"},
        {0x085, 0x27FFFF80 >> 3, "pica: STOP TEXUNIT0_ADDR1 (0x085) frame 0"},
        {0x101, 0x01010005, "pica: STOP BLEND_FUNC (0x101) frame 0"},  // equation 5
    };
    for (const Case& k : cases) {
      pica::Gpu h;
      draw(h, p);
      CHECK(h.status().stop == pica::Stop::kNone);
      put(h, k.reg, k.value);
      put(h, 0x25F, 1);
      put(h, 0x22F, 1);
      if (!line_is(h.status(), k.line)) printf("register 0x%03X\n", k.reg);
      CHECK(line_is(h.status(), k.line));
    }
  }
  return pass("textures");
}
