#pragma once
#include "scene.h"
#ifdef __cplusplus
extern "C" {
#endif
// Register 0 is float3, 1 signed byte4, 3 signed short2. The other
// inputs use unsigned byte4. Registers 4 and 5 share one checked constant.
enum { PackedStride = 36, LowerUniform = MaxDraws == 640 ? 560 : 1024 };
static const uint8_t packed_offset[8] = {0, 12, 16, 20, 24, 24, 28, 32};

// Each screen has its own uniform range and retains all live meshes.
// The player can alternate two banks while decoding the next frame.
typedef struct {
  const Draw *materials;
  int states;
  const uint8_t *textures;
  uint8_t *mapped;
  uint64_t *offsets;
  int *slots;
  Scene *frame;
  int capacity;
  int fd, pitch, offset; // Linux scanout imports the Vulkan allocation.
  uint32_t packed_stride;
  uint8_t packed[MaxDraws];
#ifdef BOSS_GAME
  uint8_t *shadow;
#endif
} ReplayBuffers;
typedef struct {
  double render;
  int calls, reused;
} ReplayTimes;

#ifdef PLUS_VULKAN
typedef struct {
  State state;
  int packed;
  const char *vertex, *fragment;
#ifdef LIVE_CATALOG
  int *program;
#else
  const uint32_t *words;
  size_t count;
#endif
} BootRecipe;

// Move one first use ahead of repeated vertex modules, keeping the
// relative order of the remaining jobs.
static inline void promote_boot_vertex(uint16_t *order, unsigned prefix, unsigned i) {
  uint16_t index = order[i];
  memmove(order + prefix + 1, order + prefix, (i - prefix) * sizeof *order);
  order[prefix] = index;
}

extern int play_sampler_bias;
#ifdef __ANDROID__
extern int play_optimize_vertices;
#endif
extern int play_alpha;
extern int play_rgba4;
#ifdef LIVE_CATALOG
unsigned build_catalog(const BootRecipe **recipes, int allow_packed);
unsigned append_intensity_jobs(const BootRecipe **recipes);
int intensity_program(int program);
void reset_intensity_programs(void);
void release_catalog(void);
// The prefix lists the first job of each material in catalogue order.
// Append the remaining indices in that same order, leaving learned
// jobs outside the permutation.
static inline void complete_boot_order(uint16_t *order, unsigned first, unsigned built) {
  unsigned read = 0, write = first;
  for (unsigned i = 0; i < built; ++i) {
    if (read < first && order[read] == i) ++read;
    else order[write++] = (uint16_t)i;
  }
}
#endif
enum PlayCost { SourceCost, ConvertCost, CompileCost, SpirvCost, ModuleCost,
                PipelineCost, DecodeCost, UploadCost, UploadRecord, UploadWait, FenceWait,
                StageHit, StageMiss, PipelineHit, PipelineMiss, CostCount };
double play_clock(void);
void play_trace_live(void);
void play_cost(enum PlayCost cost, double start);
#define PLAY_START(var) double var = play_clock()
#define PLAY_END(cost, var) play_cost(cost, var)
void reset_shaders(void);
#ifdef LIVE_CATALOG
unsigned load_catalog(const BootRecipe **recipes, int packed, unsigned *learned_count);
#else
unsigned load_shaders(void);
#endif
State learned_state(unsigned i, int *packed);
void start_learning(void);
void learn_state(State state, int packed);
void store_shaders(void);
void save_recipe(State state, int packed);
unsigned play_stage_jobs(void);
void play_compile_stage(unsigned i);
void play_instance_shader(int id, int defer);
int play_boot_shader(const char *vertex, const char *fragment, const uint32_t *words, size_t count,
                     int defer);
int play_shader(const char *vertex, const char *fragment);
const uint32_t *play_spirv(int id, int index, int instanced, size_t *bytes);
void play_upload(int id, const uint8_t *pixels, size_t size);
void play_material(int slot, State state, const int tex[3], const float bias[3]);
void play_clear_textures(void);
void restore_panel(int screen, int slot, const uint8_t *rgba);
#else
#define PLAY_START(var) ((void)0)
#define PLAY_END(cost, var) ((void)0)
#endif
int run_native(void);
#ifdef BOSS_GAME
enum { MaxPanelImages = 12 };
int panel_images(int screen);
#endif
#ifdef PLUS_VULKAN
const uint32_t *read_prefix(int screen, int first);
#endif
void record_screen(int screen, int slot, int first, ReplayTimes *times);
void submit_first(int screen, int slot);
void submit_screens(int dst[2], int shown[2], const uint8_t *initial[2]);
const uint8_t *read_screen(int screen, int slot);
void wait_top(void);
void finish_top(void);
void replay_boss(ReplayBuffers *buffers);
#ifdef __cplusplus
}
#endif
