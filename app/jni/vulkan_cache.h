// Android Vulkan cache identity. A missing or empty file disables reuse.
// The APK version alone does not identify a build or imported game.
#pragma once

#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>

namespace vulkan_cache {
inline int64_t build_id(const char* path) {
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  uint64_t h = 0xCBF29CE484222325u;
  uint8_t buf[1 << 14];
  ssize_t n;
  bool any = false;
  while ((n = read(fd, buf, sizeof buf)) > 0) {
    any = true;
    for (ssize_t i = 0; i < n; ++i) h = (h ^ buf[i]) * 0x100000001B3u;
  }
  close(fd);
  if (n < 0 || !any) return 0;
  const int64_t id = int64_t(h & 0x7FFFFFFFFFFFFFFFu);
  return id != 0 ? id : 1;
}

}  // namespace vulkan_cache
