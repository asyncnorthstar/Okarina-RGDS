// Run the live player's command decoder and panel path on software Vulkan.
#include "game.h"
#include "native.h"
#include "panel-state.h"
#include "replay-native.h"
#include "play-glsl.h"
#include "session_test.h"
#include <fstream>
#include "vulkan-framebuffer.h"

// Use the host command-line compiler in place of the player's glslang library.
double play_clock() { return 0; }
void play_trace_live() {}
void play_cost(PlayCost, double) {}
void store_shaders() {}
void learn_state(State, int) {}
void save_recipe(State, int) { abort(); }
int intensity_program(int) { return 0; }
void play_instance_shader(int, int) { abort(); }
static std::vector<uint32_t> words[2];
int play_shader(const char *vertex, const char *fragment) {
  std::string vs(vertex), fs(fragment);
  trim_varyings(vs, fs);
  std::ofstream("quad.vert") << play_glsl(vs.c_str(), true);
  std::ofstream("quad.frag") << play_glsl(fs.c_str(), false);
  TEST(!system("glslangValidator --quiet -V quad.vert quad.frag"));
  for (int i = 0; i < 2; ++i) {
    std::ifstream in(i ? "frag.spv" : "vert.spv", std::ios::binary | std::ios::ate);
    TEST(in && in.tellg() > 0);
    words[i].resize(in.tellg() / 4);
    TEST(in.seekg(0).read(reinterpret_cast<char *>(words[i].data()), words[i].size() * 4));
  }
  return 1;
}
const uint32_t *play_spirv(int id, int index, int instanced, size_t *bytes) {
  TEST(id == 1 && !instanced);
  *bytes = words[index].size() * 4;
  return words[index].data();
}

static void quad(st::Frame &f) {
  using namespace st;
  const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
  const float vertices[][8] = {{-1,-1,-0.5,1,1,0,0,1}, {1,-1,-0.5,1,1,0,0,1},
                               {1,1,-0.5,1,1,0,0,1}, {-1,1,-0.5,1,1,0,0,1}};
  f.memory_bytes(kVram + 0x10100, indices, sizeof indices);
  f.memory_bytes(kVram + 0x10200, vertices, sizeof vertices);
}

static void play(void *) {
  using namespace st;
  Session *s = session_open();
  TEST(s);
  session_leave_out_draws(s);
  session_force_draw_stop(s, 1);
  for (unsigned k = 0; k < 5; ++k) {
    Frame f;
    if (!k) quad(f);
    if (k < 2) {
      std::vector<uint32_t> source(kDrawW * kDrawH, k ? 0 : 0x123456ff);
      f.memory_bytes(kVram + kColourPhys - pica::kVramPhysical, source.data(), source.size() * 4);
    }
    List l;
    l.w = draw_setup();
    l.put(0x104, k == 0 || k >= 3); // Never, forced omission, ordinary draw, Never.
    l.draw();
    l.put(0x111, 1);
    l.put(0x010, 0x12345678);
    f.list(kLinear, l.w);
    if (k == 4) {
      // Restore known RGB with unknown alpha. Transfer to a different
      // address after clearing one pixel of the retained source.
      boss::PanelState state;
      boss::describe_panels(state);
      TEST(state.ranges.size() == 1);
      state.ranges[0].image.unknown = true;
      const uint8_t *addresses[2][ScreenSlots] = {};
      for (int i = 0; i < 2; ++i)
        addresses[i][0] = boss::panel_address(i, 0);
      boss::load_panels(state, addresses);
      uint32_t clear = 0;
      f.memory_bytes(kVram + kColourPhys - pica::kVramPhysical, &clear, sizeof clear);
      constexpr uint32_t dim = (kDrawH << 16) | kDrawW;
      f.gx({3, kVram + kColourPhys - pica::kVramPhysical, kTopOut2, dim, dim, 0x1000});
      f.fbinfo(true);
    } else {
      display_quad(f);
    }
    auto record = f.record(k);
    TEST(!boss::game_frame(s, record.data(), record.size(), k));
    boss::wait_game();
    TEST(session_left_out_draws(s) == (k >= 1));
    auto pixels = read_screen(1, k == 4);
    uint32_t expected = k == 0 ? 0xff563412 : k == 1 ? 0xff000000 : 0xff0000ff;
    for (int y = 0; y < PanelHeight(1); ++y)
      for (int x = 0; x < PanelWidth(1); ++x) {
        const bool cleared = k == 4 && x < 2 && y >= PanelHeight(1) - 2;
        uint32_t colour = cleared ? 0xff000000 : expected;
        TEST(!memcmp(pixels + (y * PanelWidth(1) + x) * 4, &colour, 4));
      }
  }
  check_draw_patch(s);
  session_close(s);
  boss::reset_game();
  framebuffer_writes();
}

// A later invalid range must reject the entire draw before the first
// texture takes a cache slot or queues an upload.
static void second_texture_stop(Session *s) {
  using namespace st;
  const int textures = boss::buffers->frame->textures;
  List l;
  l.w = draw_setup();
  l.put(0x051, 0x0F0E0D0C); // o1 supplies both pairs of texture coordinates.
  l.put(0x064, 1);
  l.put(0x080, 0x1003);
  l.put(0x0C0, 0x00040003); // RGB from unit 0, alpha from unit 1.
  for (unsigned unit = 0; unit < 2; ++unit)
    l.put(pica::texunit_reg(unit, 1), 8u << 16 | 8);
  l.put(0x085, pica::kVramPhysical >> 3);
  l.put(0x095, (pica::kVramPhysical + pica::kVramBytes - 8) >> 3);
  l.draw();
  l.put(0x111, 1);
  l.put(0x010, 0x12345678);
  Frame f;
  f.list(kLinear, l.w);
  display_quad(f);
  auto record = f.record(2);
  TEST(!boss::game_frame(s, record.data(), record.size(), 2));
  TEST(session_left_out_draws(s) == 2 && session_left_out_kinds(s) == 2);
  TEST(!strcmp(session_left_out_line(s, 1), "pica: STOP TEXUNIT1_ADDR (0x095) frame 2"));
  TEST(boss::buffers->frame->textures == textures);
}

static void draw_stop(void *arg) {
  using namespace st;
  const auto *mode = static_cast<const char *>(arg);
  const bool backend = !strcmp(mode, "backend");
  const bool diagnostic = !strcmp(mode, "diagnostic");
  const bool depth = !strcmp(mode, "depth");
  TEST(backend || diagnostic || depth || !strcmp(mode, "player"));
  Session *s = session_open();
  TEST(s);
  if (!diagnostic) session_leave_out_draws(s);
  if (backend) boss::buffers->capacity = 0; // No space for the first mesh.

  Frame first;
  quad(first);
  first.fbinfo(false);
  auto record = first.record(0);
  TEST(!boss::game_frame(s, record.data(), record.size(), 0));

  // Only the two supported draws in the outer quarters should be visible.
  Frame f;
  List l;
  l.w = draw_setup();
  if (depth) {
    l.put(0x04C, 1);
    l.put(0x04D, f24(-1));
    l.put(0x04E, 0xB00000);  // USA title frame 50.
  }
  l.uniform(20, -1.5f, 0);
  l.draw();
  l.uniform(20, 0, 0);
  if (depth) {
    l.put(0x04D, 0x7F0000);  // Infinite scale.
    l.put(0x04E, f24(.25f));
    l.draw();
    l.put(0x04D, f24(-1));
    l.put(0x2C0, 0x80000000u | 20);
    l.put(0x2C1, 0);
    l.put(0x2C1, 0x3F400000);  // Add 0.75 to z, outside at 0.25.
    l.put(0x2C1, 0);
    l.put(0x2C1, 0);
    l.draw();
  } else {
    l.put(0x065, 1);
    l.draw();
    l.put(0x065, 0);
  }
  l.uniform(20, 1.5f, 0);
  l.draw();
  l.put(0x111, 1);
  l.put(0x010, 0x12345678);
  f.list(kLinear, l.w);
  display_quad(f);
  record = f.record(1);
  const int rc = boss::game_frame(s, record.data(), record.size(), 1);
  const auto stop = depth ? "pica: STOP DEPTHMAP_SCALE (0x04D) frame 1"
                          : "pica: STOP SCISSORTEST_MODE (0x065) frame 1";
  if (backend) {
    TEST(rc == 2 && !strcmp(session_line(s), "Vulkan: frame 1: vertex buffer exhausted"));
    TEST(!session_left_out_draws(s));
  } else if (diagnostic) {
    TEST(rc == 3 && !strcmp(session_line(s), stop));
    TEST(!session_left_out_draws(s));
  } else {
    TEST(!rc && session_left_out_draws(s) == 1 && session_left_out_kinds(s) == 1);
    TEST(!strcmp(session_left_out_line(s, 0), stop));
    boss::wait_game();
    const auto *pixels = read_screen(1, 0);
    for (int y = 0; y < PanelHeight(1); ++y)
      for (int x = 0; x < PanelWidth(1); ++x) {
        const uint32_t colour = x < PanelWidth(1) / 4 || x >= 3 * PanelWidth(1) / 4
                                    ? 0xff0000ff : 0;
        TEST(!memcmp(pixels + (y * PanelWidth(1) + x) * 4, &colour, 4));
      }
    second_texture_stop(s);
  }
  session_close(s);
}

int main(int argc, char **argv) {
  TEST(argc == 2);
  boss::with_game(!strcmp(argv[1], "empty") ? play : draw_stop, argv[1]);
  printf("ok:   Vulkan draw handling %s\n", argv[1]);
}
