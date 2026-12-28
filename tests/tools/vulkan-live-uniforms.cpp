// Exercise the player's draw path on the host. Only the Vulkan backend is absent.
#include "replay-native.cpp"
#include "vsh_test.h"

uint32_t pipeline::levers = pipeline::kLeverHud;
PanelSizes panel_sizes = DEFAULT_PANEL_SIZES;
int play_sampler_bias, play_alpha, play_rgba4;
int play_shader(const char *, const char *) { return 1; }
double play_clock() { return 0; }
void play_cost(PlayCost, double) {}
void play_upload(int, const uint8_t *, size_t) { abort(); }
void submit_first(int, int) { abort(); }
void submit_screens(int *, int *, const uint8_t **) { abort(); }
void finish_top() { abort(); }

static Draw material;
void play_material(int slot, State state, const int tex[3], const float[3]) {
  TEST(slot == 0 && !boss::buffers->states);
  material.state = state;
  memcpy(material.tex, tex, sizeof material.tex);
  ++boss::buffers->states;
}

int main() {
  using namespace vt;
  using namespace boss;
  static ReplayBuffers b;
  static Scene scene;
  static int slots[MaxDraws];
  static uint64_t offsets[MaxDraws];
  b.materials = &material;
  b.offsets = offsets;
  b.slots = slots;
  b.frame = &scene;
  b.capacity = 6 * Stride;
  std::vector<uint8_t> mapped(2 * MaxDraws * Block + b.capacity);
  b.mapped = mapped.data();
  state_table = reuse_state = dual = overlap = true;
  setenv("NATIVE_KEYS", "1", 1);
  setenv("KEEP_COMMANDS", "1", 1);
  setenv("SECOND_COMMAND", "1", 1);
  configure(&b);
  TEST(direct_vertex_uniforms == !getenv("VK_COPY_VERTEX_UNIFORMS"));
  begin_frame(&b, 1);

  pica::Gpu gpu;
  const uint32_t code[] = {f1(kMov, o(0), v(0), 0, 0), f1(kDp4, o(0), c(4), v(0), 1),
                           f1(kMov, o(1), v(0), 0, 0), kEnd};
  const uint32_t descs[] = {desc(kAll), desc(kX)};
  load(gpu, code, 4, descs, 2);
  config(gpu, 0, 2, 2, kMap);
  put(gpu, 0x100, 0x00E40100);
  put(gpu, 0x101, 0x01160000); // SRC_ALPHA, ONE allows grouping.
  put(gpu, 0x112, 15);
  put(gpu, 0x1C6, 1);
  put(gpu, 0x064, 1);

  pica::Framebuffer fb{0x18010000, 0x18100000, 240, 400, true, false, false};
  pica::Draw d{};
  d.count = 6;
  d.index_addr = pica::kVramPhysical;
  d.attributes = 1;
  d.viewport_w = 240;
  d.viewport_h = 400;
  d.attr[0] = {false, 0, 3, 4, 0, 0, {}};
  d.buffer[0] = {true, pica::kVramPhysical + 16, 16};
  uint8_t bytes[32] = {}; // All indices select the same position.
  float w = 1;
  memcpy(bytes + 28, &w, sizeof w);

  hud::Classifier hud;
  constexpr int draws = 7;
  pica::VshConfig expected[draws];
  for (int i = 0; i < draws; ++i) {
    // Change the projection, then move the same HUD mesh across the centre.
    bool ortho = i == 2 || i == 3;
    uniform(gpu, 3, 0, 0, ortho ? 0 : -1, ortho ? 1 : 0);
    uniform(gpu, 4, 0, 0, 0, i == 2 ? -0.5f : 0.5f);
    uniform(gpu, 89, 0, 0, 0, i + 1);
    uniform(gpu, 93, i == 6 ? i + 1 : 0, i == 5 ? i + 1 : 0, 0, 0);
    uniform(gpu, 95, 0, 0, 0, i);
    TEST(pica::vsh_config(gpu, &expected[i]) == pica::kNumRegs);
    if (i >= 4) {
      // Exercise the fixed benchmark's specialization checks on non-HUD hits.
      variant = "both";
      guards[1] = {2047, i == 4 ? 2u : 3u, true};
      constants[1] = {{95, {}}};
      memcpy(constants[1][0].words, expected[i].c[95], 16);
    }
    draw(gpu, d, fb, bytes, nullptr, hud, scene_format::kDepthFuncs,
         scene_format::kBlendFactors, scene_format::kBlendEquations);
    if (i == 1) {
      // Only the reference path should have copied this non-HUD hit.
      bool repeat;
      const auto &v = select_state(gpu, repeat).v;
      TEST(repeat && !memcmp(v.c, expected[direct_vertex_uniforms ? 0 : 1].c, sizeof v.c));
    }
  }
  TEST(state_hits == draws - 1 && scene.draws == draws && hud::stats.draws == 2);
  TEST(instance_count(&b, 0, scene.draws) == draws);
  for (int i = 0; i < scene.draws; ++i) {
    TEST(scene.d[i].uniform == (MaxDraws + i) * Block);
    const auto *block = b.mapped + scene.d[i].uniform;
    TEST(!memcmp(block, expected[i].c, sizeof expected[i].c));
    float squash[2]{};
    if (i == 2 || i == 3)
      hud::squash_of(i == 2 ? hud::Class::kLow : hud::Class::kHigh, squash);
    TEST(!memcmp(block + 171 * 16, squash, sizeof squash));
  }
}
