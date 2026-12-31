// Local preflight only. The cached object is the compiler output. Vulkan
// still runs each shader and the tests still compare every result.
#pragma once
#include "../../../romtool/src/sha256.h"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include <unistd.h>

namespace reference {
namespace cache {
using File = std::unique_ptr<FILE, int (*)(FILE*)>;
using Digest = std::array<uint8_t, 32>;

inline std::string hex(const Digest& bytes) {
  std::string out;
  for (uint8_t b : bytes) {
    constexpr char digits[] = "0123456789abcdef";
    out += digits[b >> 4];
    out += digits[b & 15];
  }
  return out;
}

// Include the exact execv arguments (including stage), with NUL separators.
inline std::string key(const std::string& id, const char* const argv[], const std::string& source) {
  Sha256 sha;
  sha.update(reinterpret_cast<const uint8_t*>(id.data()), id.size());
  for (; *argv; ++argv)
    sha.update(reinterpret_cast<const uint8_t*>(*argv), strlen(*argv) + 1);
  sha.update(reinterpret_cast<const uint8_t*>(source.data()), source.size());
  return hex(sha.digest());
}

// A digest over the key and the words also detects swapped entries.
inline Digest checksum(const std::string& name, const std::vector<uint32_t>& words) {
  Sha256 sha;
  sha.update(reinterpret_cast<const uint8_t*>(name.data()), name.size());
  sha.update(reinterpret_cast<const uint8_t*>(words.data()), words.size() * sizeof(uint32_t));
  return sha.digest();
}

struct Entry {
  std::string name, path;
  // Bound allocation on a corrupt file. Larger modules still compile normally.
  static constexpr size_t max_bytes = 16 * 1024 * 1024;

  Entry(const char* const argv[], const std::string& source) {
    const char* dir = getenv("PREFLIGHT_SHADER_CACHE");
    const char* ci = getenv("CI");
    if (!dir || !*dir || !strcmp(dir, "0") || (ci && *ci)) return;
    const char* id = getenv("PREFLIGHT_GLSLANG_ID");
    if (!id || !*id) return;
    name = key(id, argv, source);
    path = std::string(dir) + "/" + name + ".spv";
  }

  std::vector<uint32_t> read() const {
    if (path.empty()) return {};
    File f(fopen(path.c_str(), "rb"), fclose);
    if (!f || fseek(f.get(), 0, SEEK_END)) return {};
    Digest saved;
    long len = ftell(f.get());
    if (len <= long(saved.size()) || len > long(saved.size() + max_bytes) || len % 4) return {};
    rewind(f.get());
    std::vector<uint32_t> words((len - saved.size()) / 4);
    if (fread(saved.data(), 1, saved.size(), f.get()) != saved.size() ||
        fread(words.data(), 4, words.size(), f.get()) != words.size() ||
        words[0] != 0x07230203 || saved != checksum(name, words)) return {};
    return words;
  }

  void write(const std::vector<uint32_t>& words) const {
    if (path.empty() || words.empty() || words.size() > max_bytes / 4) return;
    std::string tmp = path + ".XXXXXX";
    int fd = mkstemp(tmp.data());
    if (fd < 0) return;
    FILE* f = fdopen(fd, "wb");
    if (f) {
      auto sum = checksum(name, words);
      bool ok = fwrite(sum.data(), 1, sum.size(), f) == sum.size() &&
                fwrite(words.data(), 4, words.size(), f) == words.size();
      // Readers see one whole file even when several tests compile the same input.
      if (!fclose(f) && ok && !rename(tmp.c_str(), path.c_str())) return;
    } else {
      close(fd);
    }
    unlink(tmp.c_str());
  }
};
}  // namespace cache
}  // namespace reference
