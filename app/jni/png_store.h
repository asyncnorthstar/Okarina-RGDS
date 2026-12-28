// A PNG file of RGB pixels without a compressor (the in-game menu's screenshot, app.cpp): the
// image data goes into deflate's stored blocks ("non-compressed blocks", BTYPE 00) inside a zlib
// stream, so the file is as large as its pixels and any viewer opens it. The formats are the
// PNG specification's (signature, IHDR, IDAT, IEND, the CRC of each chunk, filter type 0 per
// scanline), RFC 1950 (the zlib header and the Adler-32 of the data) and RFC 1951 (a stored
// block: one header byte, LEN and its one's complement as 16-bit little-endian, the bytes).
// Pure but for the file it writes; tests/app/t_menu.cpp reads one back.
#ifndef APP_JNI_PNG_STORE_H
#define APP_JNI_PNG_STORE_H

#include <array>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace png_store {

inline uint32_t crc32(uint32_t crc, const uint8_t* p, size_t n) {
  // Table j applies one byte followed by j zero bytes.
  static constexpr auto table = [] {
    std::array<std::array<uint32_t, 256>, 4> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (auto& row : t) {
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320u : 0u);
        row[i] = c;
      }
    }
    return t;
  }();
  crc = ~crc;
  while (n >= 4) {
    crc ^= uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    crc = table[3][crc & 255] ^ table[2][crc >> 8 & 255] ^
          table[1][crc >> 16 & 255] ^ table[0][crc >> 24];
    p += 4;
    n -= 4;
  }
  for (size_t i = 0; i < n; ++i) crc = (crc >> 8) ^ table[0][(crc ^ p[i]) & 255];
  return ~crc;
}
inline uint32_t adler32(uint32_t adler, const uint8_t* p, size_t n) {
  uint32_t a = adler & 0xFFFF, b = adler >> 16;
  for (size_t i = 0; i < n; ++i) {
    a = (a + p[i]) % 65521;
    b = (b + a) % 65521;
  }
  return b << 16 | a;
}
inline void be32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}
inline bool chunk(FILE* f, const char type[4], const uint8_t* data, uint32_t n) {
  uint8_t head[8], tail[4];
  be32(head, n);
  memcpy(head + 4, type, 4);
  be32(tail, crc32(crc32(0, head + 4, 4), data, n));
  return fwrite(head, 1, 8, f) == 8 && (n == 0 || fwrite(data, 1, n, f) == n) &&
         fwrite(tail, 1, 4, f) == 4;
}

// Surface readback is tightly packed RGBA, bottom row first.
struct Panel {
  const uint8_t* rgba;
  int w, h;
};

inline bool put(FILE* f, Panel top, Panel bottom, uint32_t width, uint32_t height,
                uint32_t zsize, uint8_t* row) {
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  uint8_t ihdr[13] = {};
  be32(ihdr, width), be32(ihdr + 4, height);
  ihdr[8] = 8, ihdr[9] = 2;  // 8 bits, RGB
  uint8_t head[8] = {0, 0, 0, 0, 'I', 'D', 'A', 'T'};
  be32(head, zsize);
  if (fwrite(sig, 1, 8, f) != 8 || !chunk(f, "IHDR", ihdr, 13) || fwrite(head, 1, 8, f) != 8)
    return false;

  uint32_t crc = crc32(0, head + 4, 4), adler = 1;
  auto emit = [&](const uint8_t* p, size_t n) {
    crc = crc32(crc, p, n);
    return fwrite(p, 1, n, f) == n;
  };
  const uint8_t zlib[] = {0x78, 0x01};
  if (!emit(zlib, sizeof zlib)) return false;

  const uint32_t line = 1 + width * 3;
  uint32_t remaining = line * height, in_block = 0;
  for (const Panel& panel : {top, bottom}) {
    const uint32_t left = (width - panel.w) / 2;
    memset(row, 0, line);  // filter type 0 and black margins
    for (int y = panel.h - 1; y >= 0; --y) {
      const uint8_t* src = panel.rgba + size_t(y) * panel.w * 4;
      uint8_t* dst = row + 1 + left * 3;
      for (int x = 0; x < panel.w; ++x, src += 4, dst += 3) memcpy(dst, src, 3);

      adler = adler32(adler, row, line);
      // A stored block can end anywhere, even in the middle of a pixel.
      for (uint32_t at = 0; at < line;) {
        if (in_block == 0) {
          in_block = remaining > 65535 ? 65535 : remaining;
          const uint8_t block[] = {uint8_t(in_block == remaining), uint8_t(in_block),
                                   uint8_t(in_block >> 8), uint8_t(~in_block), uint8_t(~in_block >> 8)};
          if (!emit(block, sizeof block)) return false;
        }
        const uint32_t n = line - at < in_block ? line - at : in_block;
        if (!emit(row + at, n)) return false;
        at += n;
        in_block -= n;
        remaining -= n;
      }
    }
  }
  uint8_t tail[4];
  be32(tail, adler);
  if (!emit(tail, 4)) return false;
  be32(tail, crc);
  return fwrite(tail, 1, 4, f) == 4 && chunk(f, "IEND", nullptr, 0);
}

// Write one IDAT with one scanline of scratch space. Publish only a closed file.
inline bool write(const char* path, Panel top, Panel bottom) {
  for (const Panel& p : {top, bottom})
    if (!p.rgba || p.w <= 0 || p.h <= 0 || uint64_t(p.w) * p.h > SIZE_MAX / 4) return false;
  const uint32_t width = top.w > bottom.w ? top.w : bottom.w;
  const uint32_t height = uint32_t(top.h) + uint32_t(bottom.h);
  const uint64_t line = 1 + uint64_t(width) * 3;
  if (line > 0x7FFFFFFFu / height) return false;
  const uint64_t raw = line * height;
  const uint64_t zsize = 2 + raw + 5 * ((raw + 65534) / 65535) + 4;
  if (zsize > 0x7FFFFFFFu) return false;

  // Match fopen's creation mode under the caller's umask. A second capture
  // in the same second must not widen the first file's permissions.
  struct stat st;
  mode_t mode = 0666;
  if (lstat(path, &st) == 0) {
    if (!S_ISREG(st.st_mode)) return false;
    mode &= st.st_mode;
  } else if (errno != ENOENT) {
    return false;
  }
  char part[PATH_MAX];
  if (size_t(snprintf(part, sizeof part, "%s.%ld.part", path, long(getpid()))) >= sizeof part)
    return false;
  const int fd = open(part, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode);
  if (fd < 0) return false;
  FILE* f = fdopen(fd, "wb");
  if (!f) {
    close(fd);
    unlink(part);
    return false;
  }
  uint8_t* row = static_cast<uint8_t*>(malloc(size_t(line)));
  const bool ok = row && put(f, top, bottom, width, height, uint32_t(zsize), row) && !ferror(f);
  free(row);
  if (fclose(f) == 0 && ok && rename(part, path) == 0) return true;
  unlink(part);
  return false;
}

}  // namespace png_store

#endif  // APP_JNI_PNG_STORE_H
