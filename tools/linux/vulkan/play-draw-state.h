#pragma once
#include "combiner.h"
#include "fog.h"
#include "texunit.h"
#include <string.h>

namespace boss {
// Compare the input registers of vsh_config, combiner_config,
// fragment_ops and texunit_config. The transfer ports require separate
// comparisons of the shader program and active fog table. Float uniforms
// are always live, including specialization guards and HUD classification.
struct DrawState {
  // Keep SCISSORTEST_MODE (0x065) for fragment_ops. The decoders
  // above read no registers between it and TEXUNIT_CONFIG (0x080).
  // draw_config still checks the viewport and target on every draw.
  uint32_t raster[0x066 - 0x047], texture_ops[0x119 - 0x080];
  uint32_t light, shader[16], lut[pica::kFogEntries];
  uint64_t program;
  pica::VshConfig v;
  pica::Combiner c;
  pica::Fog fog;
  pica::Fragment f;
  pica::TexUnit tex[3];
  uint32_t inputs;
  int id;
  size_t source[3];
  int material;
  bool valid;
  bool same(const pica::Gpu &gpu) const {
    // Light uniforms and the D0 table can change outside the cached register ranges.
    return valid && !c.lit &&
           !memcmp(raster, gpu.regs() + 0x047, sizeof raster) &&
           !memcmp(texture_ops, gpu.regs() + 0x080, sizeof texture_ops) &&
           light == gpu.reg(0x1C6) &&
           !memcmp(shader, gpu.regs() + 0x2B0, sizeof shader) &&
           program == gpu.vsh_program_hash() &&
           (!fog.on || (gpu.fog_table_complete() &&
                        !memcmp(lut, gpu.fog_table(), sizeof lut)));
  }
  void remember(const pica::Gpu &gpu) {
    memcpy(raster, gpu.regs() + 0x047, sizeof raster);
    memcpy(texture_ops, gpu.regs() + 0x080, sizeof texture_ops);
    light = gpu.reg(0x1C6);
    memcpy(shader, gpu.regs() + 0x2B0, sizeof shader);
    program = gpu.vsh_program_hash();
    if (fog.on)
      memcpy(lut, gpu.fog_table(), sizeof lut);
    valid = true;
  }
};
} // namespace boss
