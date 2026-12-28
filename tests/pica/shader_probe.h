#pragma once
#include <math.h>
#include <string>
#include "vsh_test.h"
#include "shader_random.h"

namespace vt {
inline uint32_t translate(const pica::Gpu& g, const pica::VshConfig& v,
                          std::string* text, uint32_t* inputs) {
  char* src = nullptr;
  const auto stop = pica::vsh_glsl(g, v, &src, inputs);
  if (src) *text = src;
  free(src);
  return stop;
}

inline constexpr float kNoSquash[] = {0, 0};
void run_vk(const std::string& text, const pica::VshConfig& v, float scale, float offset,
            uint32_t n, const float (*in)[16][4], float (*got)[8][4],
            const float squash[2] = kNoSquash);

// Vulkan's value equals the interpreter's: both NaN, the same infinity, or within 1e-4 relative.
inline bool same(float got, float want) {
  if (isnan(want)) return isnan(got);
  if (isinf(want)) return got == want;
  return fabsf(got - want) <= 1e-4f * (1.0f + fabsf(want));
}

// The interpreter's outputs of `n` vertices, mapped as Vulkan writes them: output k = o(out_reg[k]),
// gl_Position = the position components with the depth map applied (vsh.cpp, ledger A135) and x
// as (1 + squash[0]) x + squash[1] w when `squash` is not (0, 0) (vsh.h).
// True when Vulkan's `got` matches them; else prints the first difference.
inline bool matches(const pica::Gpu& g, const pica::VshConfig& v, float scale, float offset,
                    uint32_t n, const float (*in)[16][4], const float (*got)[8][4],
                    const float squash[2] = kNoSquash) {
  for (uint32_t i = 0; i < n; ++i) {
    float o[16][4];
    CHECK(pica::vsh_run(g, v, in[i], o) == pica::kNumRegs);
    float want[8][4] = {};
    for (uint32_t k = 0; k < v.outputs; ++k) memcpy(want[k], o[v.out_reg[k]], 16);
    float p[4];
    for (uint32_t c = 0; c < 4; ++c) p[c] = want[v.position[c] / 4][v.position[c] % 4];
    const bool squashed = squash[0] != 0 || squash[1] != 0;
    const float x = squashed ? (1 + squash[0]) * p[0] + squash[1] * p[3] : p[0];
    const float pos[4] = {x, p[1], 0.5f * (2 * scale * p[2] + (2 * offset - 1) * p[3] + p[3]), p[3]};
    memcpy(want[7], pos, 16);
    for (uint32_t k = 0; k < 8; ++k) {
      if (k < 7 && k >= v.outputs) continue;
      for (uint32_t c = 0; c < 4; ++c)
        if (!same(got[i][k][c], want[k][c])) {
          printf("vertex %u output %u.%u: Vulkan %.9g, interpreter %.9g\n", i, k, c, got[i][k][c],
                 want[k][c]);
          return false;
        }
    }
  }
  return true;
}

}  // namespace vt
