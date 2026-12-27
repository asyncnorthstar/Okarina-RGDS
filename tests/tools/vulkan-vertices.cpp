// Compare the packed stream with independent byte offsets. Exercise
// unaligned arrays, sparse indices, constant inputs and the padded stride.
#include "play-vertices.h"
#include <cassert>

int main() {
  pica::Draw d{};
  d.attributes = 8;
  for (unsigned r = 0; r < 8; ++r) {
    auto &a = d.attr[7 - r];
    a.reg = r;
    a.fixed = true;
    a.value[3] = 1;
  }
  assert(boss::packable(d));
  d.attr[3].value[2] = -0.f;
  assert(!boss::packable(d));
  d.attr[3].value[2] = 0;
  d.attr[3].reg = 3;
  assert(!boss::packable(d));
  d.attr[3].reg = 4;

  const uint16_t indices[] = {303, 300, 303, 301};
  uint8_t bytes[1 + sizeof indices], data[2][4 * 29];
  memcpy(bytes + 1, indices, sizeof indices);
  for (unsigned b = 0; b < 2; ++b)
    for (unsigned i = 0; i < sizeof data[b]; ++i) data[b][i] = 29 + b * 113 + i;
  hud::Vertices m{bytes + 1, 4, 300, 303, {data[0], data[1]}, {116, 116}};
  d.count = m.count;
  d.buffer[0] = d.buffer[1] = {true, 0, 29};
  const unsigned offset[] = {0, 12, 16, 20, 24, 24, 28, 32};
  const unsigned type[] = {3, 0, 1, 2, 0, 0, 1, 1};
  const unsigned source[] = {1, 13, 16, 20, 0, 0, 1, 25};
  for (unsigned n = 0; n <= 4; ++n) {
    for (unsigned r = 0; r < 8; ++r) {
      auto &a = d.attr[7 - r];
      a.type = type[r];
      a.buffer = r >= 6;
      a.offset = source[r];
      a.size = r <= 1 ? 3 : r == 3 ? 2 : n;
      a.fixed = !n || r == 4 || r == 5;
    }
    assert(boss::packable(d));
    for (unsigned stride : {36u, 128u}) {
      uint8_t out[4 * 128];
      memset(out, 0xee, sizeof out);
      boss::pack_vertices(d, m, out, stride);
      for (unsigned j = 0; j < m.count; ++j) {
        uint8_t want[36]{};
        for (int i : {15, 19, 27, 31, 35}) want[i] = 1;
        if (n) {
          const unsigned widths[] = {12, 3, n, 4, 0, 0, n, n};
          for (unsigned r = 0; r < 8; ++r)
            memcpy(want + offset[r], data[r >= 6] + (indices[j] - 300) * 29 + source[r], widths[r]);
        }
        assert(!memcmp(want, out + stride * j, sizeof want));
        for (unsigned i = 36; i < stride; ++i) assert(out[stride * j + i] == 0xee);
      }
    }
  }
  d.attr[7].type = 0;
  assert(!boss::packable(d));
}
