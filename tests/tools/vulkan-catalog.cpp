// Device predictions for the synthetic materials in rom-recipes-check.py.
#include "live-catalog.cpp"
#include <cassert>

static void check_intensity() {
  uint8_t rgba[] = {255,255,255,0, 255,255,255,127, 255,255,255,255};
  assert(intensity::white(rgba));
  assert(!intensity::white({}) && !intensity::white({rgba, sizeof rgba - 1}));
  for (size_t i = 0; i < sizeof rgba; ++i) {
    if (i % 4 == 3) continue;
    rgba[i] = 254;
    assert(!intensity::white(rgba));
    rgba[i] = 255;
  }

  pica::Combiner c{};
  c.sources = (1u << pica::kSrcTexture0) | (1u << pica::kSrcConstant) | (1u << pica::kSrcPrevious);
  for (int h = 0; h < 2; ++h) {
    for (auto &s : c.stage) {
      s.src[h][0] = pica::kSrcPrevious;
      s.scale[h] = 1;
    }
    c.stage[0].src[h][0] = pica::kSrcTexture0;
    c.stage[0].src[h][1] = c.stage[1].src[h][1] = pica::kSrcConstant;
    c.stage[0].combine[h] = 1;
    c.stage[1].combine[h] = h ? 1 : 5;
  }
  c.stage[0].scale[0] = 2;
  assert(intensity::matches(c));
  for (auto *field : {&c.stage[0].op[0][1], &c.stage[1].op[1][0], &c.stage[1].scale[0],
                      &c.stage[2].combine[1], &c.stage[5].src[0][0], &c.buffer_input[0]}) {
    *field ^= 1;
    assert(!intensity::matches(c));
    *field ^= 1;
  }
  auto folded = c;
  intensity::specialize(folded);
  const float primary[4] = {};
  float sample[3][4] = {{1,1,1,1}}, expected[4], actual[4];
  for (int i = 0; i < 256; ++i)
    for (int j = 0; j < 256; ++j) {
      for (int k = 0; k < 4; ++k) {
        float a = c.constant[0][k] = ((i + k) & 255) / 255.f;
        float b = c.constant[1][k] = ((j + k) & 255) / 255.f;
        folded.constant[0][k] = k == 3 ? a : intensity::channel(a, b);
        folded.constant[1][k] = b;
      }
      sample[0][3] = ((i + j) & 255) / 255.f;
      pica::combiner_run(c, primary, sample, expected);
      pica::combiner_run(folded, primary, sample, actual);
      assert(!memcmp(expected, actual, sizeof expected));
    }
}

int main() {
  check_intensity();
  // Walk the material permutation once, as the module allocator does.
  // Jobs 3, 5 and 1 introduce vertices. The extra learned job stays put.
  uint16_t order[] = {3, 0, 5, 2, 1, 4, 6};
  const unsigned vertex[] = {0, 2, 1, 0, 2, 1};
  unsigned vertices = 0, prefix = 0;
  for (unsigned i = 0; i < 6; ++i) {
    unsigned bit = 1u << vertex[order[i]];
    if (!(vertices & bit)) promote_boot_vertex(order, prefix++, i);
    vertices |= bit;
  }
  const uint16_t expected[] = {3, 5, 1, 0, 2, 4, 6};
  assert(!memcmp(order, expected, sizeof order));

  // Six catalogue jobs followed by two learned jobs. For every choice of
  // first encounters the result must be a stable permutation of the prefix.
  for (unsigned mask = 0; mask < 64; ++mask) {
    uint16_t jobs[] = {0, 0, 0, 0, 0, 0, 6, 7};
    unsigned first = 0;
    for (unsigned i = 0; i < 6; ++i)
      if (mask & (1u << i)) jobs[first++] = i;
    complete_boot_order(jobs, first, 6);
    unsigned seen = 0;
    for (unsigned i = 0; i < 6; ++i) {
      assert(jobs[i] < 6 && bool(mask & (1u << jobs[i])) == (i < first));
      if (i && i != first) assert(jobs[i] > jobs[i - 1]);
      seen |= 1u << jobs[i];
    }
    assert(seen == 63 && jobs[6] == 6 && jobs[7] == 7);
  }
  shaderlist::Word word{0x101, 0x01010000};
  shaderlist::Row row{"/actor/a", "model", 0, false, &word, 1, nullptr, 1, 1, 1, 513};
  row.layouts = 2;
  observe(row, 1, false, false);
  row.override = true;
  word.value = 0x01760000;
  observe(row, 1, false, false);
  assert(ranks.size() == 3);
  assert(ranks.at({Fixed{4,1,513,1,0,1,0,1,0,32774,32774,15},1,1}) == 16);
  for (int w : {0, 1})
    assert(ranks.at({Fixed{4,1,513,w,1,770,771,1,0,32774,32774,15},1,1}) == 4);
  release_catalog();
  assert(ranks.empty());

  row.archive = "";
  row.template_va = 0x1000;
  uint8_t config[8] = {0x24,0,0,0,1,0,2,0};
  uint8_t table[16] = {};
  uint16_t blends[72] = {};
  uint16_t factors[] = {770,771,32774,0,770,771,32774};
  memcpy(blends + 20, factors, sizeof factors);
  row.config = config;
  row.compares = row.writes = table;
  row.blends = reinterpret_cast<const uint8_t *>(blends);
  observe(row, 2, false, true);
  assert(ranks.size() == 1);
  assert(ranks.count({Fixed{4,0,519,0,1,770,771,770,771,32774,32774,15},0,2}));
  observe(row, 3, false, false);
  assert(ranks.size() == 14);
}
