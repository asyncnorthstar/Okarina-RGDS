// Draw into the synthetic 16x16 RGBA8 target and inspect the PICA memory write-back.
#pragma once
#include "pipeline.h"
#include "reference.h"
#include "vsh_test.h"

namespace vt {
inline uint32_t fragments, vertices;
inline void count_modules() {
  reference::link_log = [](const char* stage, uint64_t, uint64_t, double) {
    if (!strcmp(stage, "frag")) ++fragments;
    if (!strcmp(stage, "vert")) ++vertices;
  };
}

inline void go(pica::Gpu& g, pipeline::Pipeline& p) {
  put(g, 0x25F, 1);
  put(g, 0x22F, 1);
  if (p.failure()) printf("Vulkan draw failed: %s\n", p.failure());
  CHECK(!p.failure());
  if (g.status().stop != pica::Stop::kNone) return;
  uint32_t stop;
  CHECK(p.flush(g, &stop));
  p.finish();
}

inline void read_pixels(const uint8_t* vram, uint8_t (&px)[16 * 16 * 4]) {
  const auto* colour = vram + (0x18020000 - pica::kVramPhysical);
  for (uint32_t y = 0; y < 16; ++y)
    for (uint32_t x = 0; x < 16; ++x)
      for (uint32_t i = 0; i < 4; ++i)
        px[4 * (16 * y + x) + i] = colour[4 * pica::tiled_index(x, 15 - y, 16) + 3 - i];
}
}  // namespace vt
