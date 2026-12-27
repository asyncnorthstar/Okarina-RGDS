// Optional frame queue encoding. Capture files always carry complete LIST records.
#pragma once
#include <stdint.h>

namespace live_list {
constexpr uint32_t kReference = 5, kMinBytes = 4096;

// The last large MEMORY before a LIST in this frame. Keep an offset
// because a local frame can grow and move. Never read the renderer's
// copy of the heap, which may have changed since that MEMORY.
struct Source {
  uint32_t addr = 0, bytes = 0, offset = 0;

  void memory(uint32_t start, uint32_t n, uint32_t payload) {
    if (n >= kMinBytes) {
      addr = start;
      bytes = n;
      offset = payload;
    } else if (n && uint64_t(start) < uint64_t(addr) + bytes &&
               uint64_t(addr) < uint64_t(start) + n) {
      bytes = 0;
    }
  }

  bool matches(uint32_t start, uint32_t n) const {
    return n >= kMinBytes && !((start | n) & 7) && start >= 0x14000000 &&
           start < 0x1C000000 && n <= 0x1C000000 - start && addr == start && bytes == n;
  }
};
}  // namespace live_list
