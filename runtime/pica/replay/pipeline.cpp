// The replay's renderer (pipeline.h).
#include "pipeline.h"

#include "profile.h"
#ifdef BOSS_REPLAY
#include "replay-native.h"
#endif

namespace pipeline {

uint32_t levers = 0;

#ifdef BOSS_REPLAY

bool Pipeline::draw(const pica::Gpu& gpu, const pica::Draw& d, uint32_t* stop) {
  profile::Scope scope(profile::kDraw);
  pica::Framebuffer fb;
  *stop = pica::framebuffer(gpu, &fb);
  if (*stop != pica::kNumRegs) return false;
  auto result = boss::draw(gpu, d, fb, vram_, linear_, hud_, scene_format::kDepthFuncs,
                           scene_format::kBlendFactors, scene_format::kBlendEquations);
  failure_ = result.failure;
  *stop = result.stop;
  return !failure_ && *stop == pica::kNumRegs;
}
#endif
}  // namespace pipeline
