#pragma once
#include "pipeline.h"
#include "native.h"

namespace boss {
extern ReplayBuffers *buffers;
extern bool dual;
const char *copy_colour(uint8_t *vram, uint32_t src, uint32_t bytes,
                        uint32_t dst, uint32_t out_bytes, bool gaps);
// Only guest MEMORY and TextureCopy writes. A DisplayTransfer already
// owns the destination attachment even when guest BGR bytes are stale.
void framebuffer_written(uint8_t *vram, const uint8_t *dst, uint32_t bytes,
                         const pica::TextureCopy *copy);
void display_transfer(const pica::Transfer &t, uint32_t src,
                      uint8_t *vram, uint8_t *dst);
// Only guest state can be omitted. A backend failure ends the session.
struct DrawResult {
  uint32_t stop = pica::kNumRegs;
  const char *failure = nullptr;
};
DrawResult draw(const pica::Gpu &gpu, const pica::Draw &d,
                const pica::Framebuffer &fb, const uint8_t *vram,
                const uint8_t *linear,
                hud::Classifier &hud, const uint32_t *depth,
                const uint32_t *factors, const uint32_t *eq);
} // namespace boss
