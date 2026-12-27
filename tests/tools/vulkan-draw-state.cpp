// Changing draw geometry must neither evict the cached decoders nor change their results.
#include "play-draw-state.h"
#include "vsh_test.h"

static void decode(const pica::Gpu &g, boss::DrawState &s) {
  CHECK(g.status().stop == pica::Stop::kNone);
  memset(&s, 0, sizeof s); // Initialize padding for the byte comparison below.
  CHECK(pica::vsh_config(g, &s.v) == pica::kNumRegs);
  CHECK(pica::combiner_config(g, &s.c) == pica::kNumRegs);
  CHECK(pica::fragment_ops(g) == pica::kNumRegs);
  CHECK(pica::fragment_config(g, &s.f) == pica::kNumRegs);
  CHECK(pica::fog_config(g, &s.fog) == pica::kNumRegs);
  for (unsigned j = 0; j < 3; ++j) {
    uint8_t uv[2];
    CHECK(pica::texunit_config(g, j, &s.tex[j]) == pica::kNumRegs);
    CHECK(pica::texunit_coords(s.v, j, uv));
  }
}

int main() {
  pica::Gpu g;
  vt::config(g, 0, 0, 5, vt::kMap);
  vt::put(g, 0x100, 0x00E40100);
  vt::put(g, 0x1C6, 1);
  vt::put(g, 0x064, 1);
  vt::put(g, 0x080, 0x1007);
  for (unsigned j = 0; j < 3; ++j)
    vt::put(g, pica::texunit_reg(j, 1), 8 << 16 | 8);

  vt::put(g, 0x0E0, 5);
  vt::put(g, 0x0E6, 0);
  for (unsigned i = 0; i < pica::kFogEntries; ++i)
    vt::put(g, 0x0E8, i);

  boss::DrawState cached;
  decode(g, cached);
  cached.remember(g);
  CHECK(cached.same(g));

  // Check every omitted register against the real decoders.
  for (unsigned r = 0x066; r < 0x080; ++r) {
    auto changed = g;
    vt::put(changed, r, ~0u);
    if (r >= 0x070) {
      CHECK(changed.status().stop == pica::Stop::kRegister && changed.status().id == r);
      continue;
    }
    CHECK(changed.reg(r) == ~0u && cached.same(changed));
    boss::DrawState fresh;
    decode(changed, fresh);
    fresh.remember(changed);
    CHECK(memcmp(&cached, &fresh, sizeof fresh) == 0);
  }

  // Keep the edges of both ranges, including the scissor mode STOP.
  const unsigned edges[] = {0x047, 0x065, 0x080, 0x118, 0x1C6, 0x2B0, 0x2BF};
  for (unsigned r : edges) {
    auto changed = g;
    vt::put(changed, r, g.reg(r) ^ 1);
    CHECK(changed.status().stop == pica::Stop::kNone);
    CHECK(!cached.same(changed));
  }
  vt::put(g, 0x065, 1);
  CHECK(pica::fragment_ops(g) == 0x065);
}
