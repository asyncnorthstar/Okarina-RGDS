// Synthetic RomFS, QBF and A4 cells. No game data.
#include <unistd.h>

#include <vector>

#include "dialog-atlas.h"
#include "pica_test.h"

namespace {

constexpr unsigned dirs = 0x28, file = 0x90, data = 0xd0, table = data + 16;
constexpr unsigned masks = table + 4 * 8, end = masks + 5 * 128;

struct Image {
  uint8_t bytes[end] = {};
  void put(unsigned at, uint32_t v, unsigned n = 4) {
    for (unsigned i = 0; i < n; ++i) bytes[at + i] = uint8_t(v >> (8 * i));
  }
  void name(unsigned at, const char* s) {
    put(at, strlen(s) * 2);
    for (unsigned i = 0; s[i]; ++i) put(at + 4 + 2 * i, s[i], 2);
  }
  explicit Image(const char* region) {
    put(0, 0x28);
    put(0xc, dirs);
    put(0x10, file - dirs);
    put(0x1c, file);
    put(0x20, data - file);
    put(0x24, data);
    // Root, message, region, then one file.
    put(dirs + 8, 24);
    put(dirs + 12, ~0u);
    put(dirs + 24 + 4, ~0u);
    put(dirs + 24 + 8, 64);
    put(dirs + 24 + 12, ~0u);
    name(dirs + 24 + 20, "message");
    put(dirs + 64, 24);
    put(dirs + 64 + 4, ~0u);
    put(dirs + 64 + 8, ~0u);
    name(dirs + 64 + 20, region);
    put(file, 64);
    put(file + 4, ~0u);
    put(file + 16, end - data);
    name(file + 28, !strcmp(region, "jp") ? "std16.qbf" : "ltn16.qbf");

    memcpy(bytes + data, "QBF1", 4);
    put(data + 4, 4, 2);
    put(data + 6, 5, 2);
    bytes[data + 12] = 4;
    bytes[data + 13] = bytes[data + 14] = 16;
    // A blank, two code points with identical shapes, and a distinct
    // character. Indices differ from entry positions. One mask is padding.
    put(table, ' ', 2);
    put(table + 8, 'A', 2);
    put(table + 10, 3, 2);
    put(table + 16, 'B', 2);
    put(table + 18, 1, 2);
    put(table + 24, 0x3042, 2);
    put(table + 26, 4, 2);
    for (unsigned i : {1u, 3u}) {
      auto* g = bytes + masks + i * 128;
      g[0] = 0x2c;
      g[63] = 0x73;
      g[64] = 0x9e;
      g[127] = 0x5d;
    }
    bytes[masks + 4 * 128 + 127] = 0x08;
  }
  shaderlist::RomFs write(int fd) const {
    // A non-zero base, as when reading from an APK.
    CHECK(pwrite(fd, bytes, end, 19) == end);
    return {fd, 19, end};
  }
};

void check_atlas(const dialogue::Font& font, const uint16_t* codes) {
  dialogue::Atlas atlas;
  std::vector<uint8_t> mono(1024 * 1024, 0xff), rgba(4 * mono.size(), 0xff);
  atlas.render(font, codes, mono.data(), 1);
  atlas.render(font, codes, rgba.data(), 4);
  uint8_t letter[64 * 64];
  CHECK(lettering::rasterize('A', letter));
  for (unsigned y = 0; y < 1024; ++y) {
    for (unsigned x = 0; x < 1024; ++x) {
      const unsigned i = (1023 - y) * 1024 + x;
      CHECK(!rgba[i * 4] && !rgba[i * 4 + 1] && !rgba[i * 4 + 2]);
      CHECK(rgba[i * 4 + 3] == mono[i]);
      const auto code = codes[(y / 64) * 16 + x / 64];
      if (code == 'A') CHECK(mono[i] == letter[(y % 64) * 64 + x % 64]);
      else if (!code || x < 1018 || y < 1018) CHECK(!mono[i]);
      else CHECK(mono[i] <= 8 * 17);
    }
  }
  // The unlettered shape has one nonzero pixel in its bottom right
  // corner. Both edges increase smoothly and reach the original opacity.
  CHECK(mono[1023] == 8 * 17);
  for (int step : {-1, 1024})
    for (int j = 1; j <= 5; ++j)
      CHECK(mono[1023 + j * step] > mono[1023 + (j + 1) * step]);
  uint16_t empty[256] = {};
  atlas.render(font, empty, mono.data(), 1);
  CHECK(std::all_of(mono.begin(), mono.end(), [](uint8_t v) { return !v; }));
}

}  // namespace

int main() {
  FILE* f = tmpfile();
  CHECK(f);
  const int fd = fileno(f);
  char err[160] = {};
  dialogue::Font font;
  uint8_t atlas[32768] = {};
  uint16_t codes[256] = {};
  CHECK(!font.glyph('A') && !font.identify(atlas, codes));
  for (const char* region : {"us", "eu", "jp"}) {
    const Image image(region);
    CHECK(font.load(image.write(fd), err, sizeof err));
    CHECK(!font.glyph(0) && !font.glyph('Z') && !font.glyph(0xffff));
    CHECK(font.glyph(' ') && font.glyph('A') && font.glyph('B') && font.glyph(0x3042));
    CHECK(!memcmp(font.glyph('A'), image.bytes + masks + 3 * 128, 128));
    CHECK(!memcmp(font.glyph('B'), font.glyph('A'), 128));
    memset(atlas, 0, sizeof atlas);
    CHECK(!font.identify(atlas, codes));
    // Four tiles. Low nibble first and a 1024-byte step to the next tile row.
    for (unsigned at : {0u, 7 * 2048u + 12 * 64u}) {
      atlas[at] = 0xc2;
      atlas[at + 63] = 0x37;
      atlas[at + 1024] = 0xe9;
      atlas[at + 1087] = 0xd5;
    }
    atlas[32767] = 0x80;
    CHECK(font.identify(atlas, codes));
    for (unsigned i = 0; i < 256; ++i)
      CHECK(codes[i] == (i == 0 || i == 7 * 16 + 12 ? 'A' : i == 255 ? 0x3042 : 0));
    if (!strcmp(region, "jp")) check_atlas(font, codes);
    // A single unknown pixel in the very last cell rejects the entire atlas.
    atlas[32767] ^= 1;
    codes[0] = 123;
    CHECK(!font.identify(atlas, codes) && codes[0] == 123);
  }

  auto reject = [&](shaderlist::RomFs fs) {
    err[0] = 0;
    CHECK(!font.load(fs, err, sizeof err) && err[0]);
    CHECK(!font.glyph('A') && !font.identify(atlas, codes));
  };
  reject(Image("xx").write(fd));
  Image image("us");
  auto fs = image.write(fd);
  reject({fd, fs.base, fs.size - 1});
  reject({fd, UINT64_MAX - 1, fs.size});
  for (unsigned at : {data, data + 4, data + 6, data + 12, data + 13, data + 14,
                      table + 8, table + 10, file + 16}) {
    auto bad = image;
    bad.bytes[at] = 0xff;
    reject(bad.write(fd));
  }
  for (unsigned at : {0x10u, 0x20u}) {
    auto bad = image;
    bad.put(at, ~0u);
    reject(bad.write(fd));
  }
  image.put(file + 8, ~0u);
  image.put(file + 12, ~0u);
  reject(image.write(fd));
  fclose(f);
  return pass("dialog_font");
}
