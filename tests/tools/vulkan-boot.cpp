// Exercise the Linux player's boot queues and real snapshot on software Vulkan.
// Hold both workers in their first compiler calls until the UI requests exit.
#include "play-cache.h"
#include "boot.vert.inc"
#include "boot.frag.inc"

#include <atomic>
#include <latch>
#include <thread>

static bool cancel;
static std::atomic<bool> quit;
static std::atomic<unsigned> started, finished;
static std::latch busy(2);
static bool played, complete;
static BootRecipe recipes[2];
static int programs[2];

extern "C" int play_cancelled() { return quit.load(); }
extern "C" void play_progress(unsigned done, unsigned total, int stages) {
  if (!stages && total && done == total) complete = true;
}

unsigned build_catalog(const BootRecipe **out, int packed) {
  TEST(packed);
  for (int i = 0; i < 2; ++i) {
    auto &r = recipes[i];
    r.state.mode = scene_format::kTriangles;
    r.state.depth = scene_format::kAlways;
    r.state.eq = r.state.ae = scene_format::kAdd;
    r.program = &programs[i];
  }
  *out = recipes;
  return 2;
}
unsigned append_intensity_jobs(const BootRecipe **) { return 2; }
void release_catalog() {}
double play_clock() { return 0; }
void play_cost(PlayCost, double) {}
void play_instance_shader(int, int) { abort(); }
void save_recipe(State, int) { abort(); }
int play_shader(const char *, const char *) { abort(); }

int play_boot_shader(const char *, const char *, const uint32_t *, size_t, int defer) {
  TEST(defer);
  const size_t i = pairs.size();
  if (stages[0].empty()) stages[0].push_back({"#version 450\n// vertex", {}});
  if (stages[1].size() == i)
    stages[1].push_back({"#version 450\n// fragment " + std::to_string(i), {}});
  pairs.push_back({{0, i}});
  return int(i + 1);
}

unsigned play_stage_jobs() {
  return stages[0][0].words.empty() ? 3 : 0;
}

void play_compile_stage(unsigned i) {
  ++started;
  if (cancel) {
    TEST(i < 2);
    busy.count_down();
    quit.wait(false);
  }
  if (i == 0) stages[0][0].words.assign(std::begin(boot_vert), std::end(boot_vert));
  else stages[1][i - 1].words.assign(std::begin(boot_frag), std::end(boot_frag));
  ++finished;
}

const uint32_t *play_spirv(int id, int index, int instanced, size_t *bytes) {
  TEST(!instanced && !cancel && finished == started);
  const auto &words = stages[index][index ? id - 1 : 0].words;
  TEST(!words.empty());
  *bytes = words.size() * sizeof(uint32_t);
  return words.data();
}

void replay_boss(ReplayBuffers *) {
  TEST(complete && !cancel);
  played = true;
  quit = true;  // A normal exit after boot.
}

int main(int argc, char **argv) {
  TEST(argc == 2);
  cancel = !strcmp(argv[1], "cancel");
  const bool warm = !strcmp(argv[1], "warm");
  TEST(!setenv("VK_PLAY_KEY", std::string(64, 'b').c_str(), 1));
  std::thread ui;
  if (cancel) ui = std::thread([] {
    busy.wait();
    quit = true;
    quit.notify_all();
  });
  TEST(run_native() == 0);
  if (cancel) ui.join();
  TEST(started == (cancel ? 2u : warm ? 0u : 3u) && finished == started);
  TEST(played == !cancel && complete == !cancel);
  TEST((access("vulkan.bin", F_OK) == 0) == !cancel);
  TEST(access("vulkan.bin.tmp", F_OK) != 0);
  printf("ok:   Vulkan boot %s\n", argv[1]);
}
