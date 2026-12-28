#pragma once
#include <stdint.h>

namespace vt {
inline uint32_t g_seed = 0x070B0001;
inline uint32_t rnd(uint32_t n) {
  g_seed = g_seed * 1664525u + 1013904223u;
  return (g_seed >> 8) % n;
}
inline float rndf() { return (float(rnd(2001)) - 1000.0f) / 400.0f; }
}  // namespace vt
