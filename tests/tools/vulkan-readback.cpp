#define OKARINA_VK_DISPLAY
#include "panel-state.h"
#include "transfer.h"
#include "texture.h"
#include <cassert>
#include <vector>

PanelSizes panel_sizes = DEFAULT_PANEL_SIZES;

static void panels() {
  constexpr unsigned base = pica::kVramPhysical;
  uint32_t screens[] = {1, 200, 1, 300};
  boss::PanelState state;
  state.count[0] = 2;
  state.count[1] = 1;
  state.address[0][0] = 100;
  state.address[0][1] = 200;
  state.address[1][0] = 300;
  state.crop[0][0] = true;
  state.ranges = {{{base, 480, 400, false}, base, base + 64, 0, 1},
                  {{base, 240, 320, true}, base + 80, base + 128, 1, -1}};
  assert(state.valid(screens));
  FILE *f = tmpfile();
  assert(f);
  auto pattern = [](int i, int j, unsigned n) {
    return std::vector<uint8_t>(n, 8 * i + j);
  };
  assert(state.write(f, [&](int i, int j, unsigned n) {
    return fwrite(pattern(i, j, n).data(), 1, n, f) == n;
  }));
  assert(ftell(f) == long(8 + state.size()));
  auto read = [&]() {
    rewind(f);
    unsigned head[2];
    assert(fread(head, 4, 2, f) == 2 && head[0] == 5);
    boss::PanelState copy;
    bool ok = copy.read(f, head[1], screens,
      [](unsigned a, unsigned n) { return a && n <= 240 * 400 * 3; },
      [&](int i, int j, unsigned n) {
        std::vector<uint8_t> data(n);
        return fread(data.data(), 1, n, f) == n && data == pattern(i, j, n);
      });
    if (ok) {
      assert(copy.crop[0][0] && !copy.crop[0][1] && copy.address[0][1] == 200);
      assert(copy.ranges.size() == 2 && copy.ranges[0].slot == 1 &&
             copy.ranges[1].image.unknown && copy.ranges[1].slot == -1);
    }
    return ok;
  };
  assert(read());
  auto reject = [&](long offset, unsigned value) {
    unsigned old;
    assert(!fseek(f, offset, SEEK_SET) && fread(&old, 4, 1, f) == 1);
    assert(!fseek(f, offset, SEEK_SET) && fwrite(&value, 4, 1, f) == 1);
    assert(!read());
    assert(!fseek(f, offset, SEEK_SET) && fwrite(&old, 4, 1, f) == 1);
  };
  reject(4, state.size() - 1);
  reject(8, 5);
  reject(16, UINT32_MAX);
  const int first = state.explicit_size() ? 40 : 20;
  if (state.explicit_size()) {
    std::swap(PanelWidth(0), PanelHeight(0));
    assert(!read()); // same payload size, different orientation
    std::swap(PanelWidth(0), PanelHeight(0));
    reject(20, 0);
    reject(36, 2);
  }
  reject(first, 0);
  reject(first, 200);
  reject(first + 4, boss::panel_halves(0) ? 3 : 2);
  reject(first + 8 + state.bytes(0), 400); // selected address missing
  const auto range = 8 + state.size() - 56;
  reject(range, UINT32_MAX);
  reject(range + 4, 0);
  reject(range + 24, 3);
  reject(range + 28 + 12, base + 48); // overlap
  assert(read());
  fclose(f);
}

int main() {
  const int dds_w[] = {1200, 960}, dds_h[] = {720, 720};
  const int mixed_w[] = {1024, 640}, mixed_h[] = {576, 480};
  const int empty[] = {0, 0};
  boss::configure_panels(-1, dds_w, dds_h);
  assert(!boss::PanelState::explicit_size() && PanelHeight(0) == 800);
  panels();
  boss::configure_panels(1, dds_w, dds_h);
  assert(!boss::PanelState::explicit_size() && PanelHeight(0) == 1200);
  panels();
  boss::configure_panels(1, empty, empty);
  assert(PanelWidth(0) == 384 && PanelWidth(1) == 480);
  panels();
  boss::configure_panels(1, mixed_w, mixed_h);
  assert(PanelWidth(0) == 576 && PanelHeight(0) == 1024 &&
         PanelWidth(1) == 480 && PanelHeight(1) == 640);
  int a[4], b[4];
  boss::panel_viewport(a, 0, 480, -3, -1, 106, 52);
  boss::panel_viewport(b, 0, 480, 103, 51, 377, 349);
  assert(a[0] == -4 && a[1] == -3 && a[0] + a[2] == b[0] && a[1] + a[3] == b[1]);
  assert(b[0] + b[2] == 576 && b[1] + b[3] == 1024);
  panels();
  boss::configure_panels(0, empty, empty);
  boss::panel_viewport(a, 0, 240, 0, 0, 240, 400);
  boss::panel_viewport(b, 0, 480, 0, 0, 480, 400);
  assert(PanelUnscaled && a[2] == 240 && b[2] == 480 && a[3] == 400 && b[3] == 400);
  panels();
  constexpr unsigned base = pica::kVramPhysical;
  std::vector<boss::Debt> owed{{{base, 240, 320, false}, base, base + 307200, 1, 0}};
  boss::replace_range(owed, base + 32, 16);
  assert(owed.size() == 2 && owed[0].end == base + 32 && owed[1].begin == base + 48);
  boss::replace_range(owed, base + 16, 48);
  assert(owed.size() == 2 && owed[0].end == base + 16 && owed[1].begin == base + 64);
  boss::replace_range(owed, base + 307200, 16);
  assert(owed.size() == 2 && owed[1].end == base + 307200);
  boss::replace_range(owed, base, 307200);
  assert(owed.empty());

  for (unsigned w : {240u, 480u}) for (unsigned h : {320u, 400u}) {
    struct Size { unsigned stride, rows; bool unscaled; };
    for (Size s : {Size{480, h, true}, Size{480, h * 2, false}, Size{720, h * 3, false},
                   Size{576, 1024, false}, Size{385, 641, false}}) {
      const unsigned stride = s.stride;
      std::vector<uint32_t> pixels(stride * s.rows);
      for (unsigned i = 0; i < pixels.size(); ++i)
        pixels[i] = 0x13572468u + i * 31337;
      std::vector<uint8_t> vram(w * h * 4);
      boss::tile_colour(vram.data(), pixels.data(), w, h, stride, s.rows, s.unscaled);
      for (unsigned i = 0; i < w * h; ++i) {
        unsigned x = i / 64 % (w / 8) * 8 + (i & 1) + (i >> 1 & 2) + (i >> 2 & 4);
        unsigned y = i / (w * 8) * 8 + (i >> 1 & 1) + (i >> 2 & 2) + (i >> 3 & 4);
        unsigned col = s.unscaled ? x : unsigned((x + 0.5) * stride / w);
        unsigned row = unsigned((h - y - 0.5) * s.rows / h);
        unsigned value = pixels[row * stride + col];
        for (unsigned j = 0; j < 4; ++j)
          assert(vram[i * 4 + j] == uint8_t(value >> (24 - 8 * j)));
      }
      pica::TextureCopy part{192, 3 + (1 << 16), 4 + (2 << 16), 12};
      uint32_t src_size, dst_size;
      assert(pica::texture_copy_sizes(part, &src_size, &dst_size));
      assert(src_size == 240 && dst_size == 256);
      std::vector<uint8_t> slice(dst_size, 23);
      pica::texture_copy(part, vram.data() + 16, slice.data());
      for (unsigned i = 0; i < dst_size; ++i) {
        unsigned byte = i / 96 * 64 + i % 96;
        assert(slice[i] == (i % 96 < 64 ? vram[16 + byte + byte / 48 * 16] : 23));
      }
      std::vector<uint8_t> dst(512 * 512 * 4, 17);
      pica::TextureCopy c{w * h * 4, w * 2, w * 2 + ((512 - w) * 2 << 16), 12};
      uint32_t in, out;
      assert(pica::texture_copy_sizes(c, &in, &out));
      assert(in == vram.size() && out == ((h / 8 - 1) * 512 + w) * 32);
      // Ending recording 20261219-154903-card-played at GX 4, frame 91200:
      // destination 0x183e3300 in the texture starting at 0x183ab300.
      const unsigned offset = (512 - h) * 512 * 4;
      pica::texture_copy(c, vram.data(), dst.data() + offset);
      std::vector<uint8_t> expected(dst.size()), actual(dst.size());
      assert(pica::texture_decode(pica::kTexRGBA8, 512, 512, dst.data(), dst.size(),
                                  expected.data(), true) == pica::TexResult::kOk);
      boss::decode_colour(actual.data(), dst.data(), 512, 512);
      assert(actual == expected);
      for (unsigned i = 0; i < dst.size(); ++i) {
        unsigned row = (i - offset) / (512 * 32), col = i % (512 * 32);
        assert(dst[i] == (row < h / 8 && col < w * 32 ? vram[row * w * 32 + col] : 17));
      }
    }
  }
}
