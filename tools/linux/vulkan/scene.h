#pragma once
#include "panel-size.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <android/log.h>
#define VK_LOG(...) __android_log_print(ANDROID_LOG_INFO, "OOT3D", __VA_ARGS__)
#else
#define VK_LOG(...) fprintf(stderr, __VA_ARGS__)
#endif
#define TEST(x)                                                                \
  do {                                                                         \
    if (!(x)) {                                                                \
      VK_LOG("pica: STOP Vulkan %s:%d %s\n", __FILE__, __LINE__, #x);        \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum {
#ifdef PLUS_VULKAN
  ScreenSlots = 4,
  MaxDraws = 1536,
  MaxTextures = 1024,
#else
  ScreenSlots = 2,
  MaxDraws = 640,
  MaxTextures = 256,
#endif
  // A new record can bind a different material for every draw.
#ifdef PLUS_VULKAN
  RetainedMaterials = MaxDraws / 2,
#else
  RetainedMaterials = 0,
#endif
  MaxMaterials = RetainedMaterials + MaxDraws,
  MaxPrograms = 256,
  Stride = 128,
  PlayGroupVertices = 12,
  PlayInstances = 15, // Live vertex records per dynamic binding (12-vulkan.md).
#ifdef PLUS_VULKAN
  Block = 272 * 16, // DrawData through pica_lut_d0 in play-shader.cpp
#else
  Block = 3072,
#endif
#ifndef PLUS_VULKAN
  Width = 480,
  Height = 800,
  BottomHeight = 640
#endif
};
#ifdef PLUS_VULKAN
#define Width PanelWidth(0)
#define Height PanelHeight(0)
#define BottomHeight PanelHeight(1)
#endif
#ifdef __cplusplus
// State and Texture keep the original capture's numeric codes. Material
// lookups and cached recipes compare these values before Vulkan translation.
namespace scene_format {
constexpr int kTriangles = 4, kTriangleStrip = 5;
constexpr int kRepeat = 10497, kMirror = 33648, kClamp = 33071;
constexpr int kNearest = 9728, kLinear = 9729;
// In Texture.min, bit 0 selects linear texels and bit 1 linear mip filtering
// (play-samplers.h).
constexpr int kNearestMipNearest = 9984, kLinearMipNearest = 9985;
constexpr int kNearestMipLinear = 9986, kLinearMipLinear = 9987;

// Indexed by the PICA register fields, in the same order as shaderlist.cpp
// (kCompares, kBlendFactors and the five supported kBlendEqs).
constexpr int kAlways = 519, kZero = 0, kOne = 1, kAdd = 32774;
constexpr uint32_t kDepthFuncs[] = {512, kAlways, 514, 517, 513, 515, 516, 518};
constexpr uint32_t kBlendFactors[] = {
    kZero, kOne, 768, 769, 774, 775, 770, 771, 772, 773, 32769, 32770, 32771, 32772};
constexpr uint32_t kBlendEquations[] = {kAdd, 32778, 32779, 32775, 32776};
} // namespace scene_format
#endif

typedef struct {
  int w, h, min, mag, s, t, lo, hi, offset;
#ifdef PLUS_VULKAN
  int texel_bytes; // One for a black alpha mask, two for RGBA4, four for RGBA8.
#endif
} Texture;
typedef struct {
  int program, mode, cull, depth, write, blend, sr, dr, sa, da, eq, ae, mask;
} State;
typedef struct {
  State state;
  int tex[3], vertex, index, count, uniform;
#ifdef LIVE_CATALOG
  float sampler_bias[3];
#endif
} Draw;
typedef struct {
  int frame, draws, textures, bytes;
#ifdef PLUS_VULKAN
  float blend[MaxDraws][4];
  struct {
    int32_t rect[4];
    float min_depth, max_depth;
  } viewport[MaxDraws];
  uint8_t same_fragment[MaxDraws];
#endif
#ifdef LIVE_CATALOG
  int dialogue_first, dialogue_width, dialogue_filter, hud_strip;
#endif
  Draw d[MaxDraws];
  Texture t[MaxTextures];
} Scene;
