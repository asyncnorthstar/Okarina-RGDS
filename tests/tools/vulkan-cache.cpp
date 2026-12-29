// Use the player's snapshot writer and reader without a driver, compiler or game.
#include "play-cache.h"
#include <limits.h>

static const Stage vertex{"#version 450\nvoid main() {}", {0x07230203, 0x10000, 0, 1, 0}};
static const Stage fragment{"#version 450\nuniform sampler2D pica_sampler0;",
                            {0x07230203, 0x10000, 0, 2, 0}};
int play_sampler_bias;
unsigned build_catalog(const BootRecipe **, int packed) {
  TEST(packed);
  return 1;
}
int play_shader(const char *v, const char *f) {
  TEST(v == vertex.source && f == fragment.source);
  return 7;
}

static unsigned load() {
  reset_shaders();
  const BootRecipe *recipes;
  unsigned count;
  TEST(load_catalog(&recipes, 1, &count) == 1);
  return count;
}

int main() {
  char dir[] = "shader-cache.XXXXXX", path[PATH_MAX];
  TEST(mkdtemp(dir) && realpath(dir, path));
  TEST(!setenv("XDG_CACHE_HOME", path, 1));
  TEST(!setenv("VK_PLAY_KEY", std::string(64, 'x').c_str(), 1));
  unsetenv("VK_SKIP_PREPARE");
  unsetenv("VK_CAPTURE_RECIPES");
  unsetenv("VK_PARALLEL_BOOT");
  TEST(load() == 0);
  stages[0].push_back(vertex);
  stages[1].push_back(fragment);
  State state{};
  state.mode = 4;
  state.program = 1;
  pairs.push_back({{0, 0}});
  start_learning();
  learn_state(state, 1);
  store_shaders();

  play_sampler_bias = 1;
  TEST(load() == 0 && stages[0].empty() && stages[1].empty() && learned.empty());
  play_sampler_bias = 0;
  for (int parallel : {0, 1}) {
    if (parallel) TEST(!setenv("VK_PARALLEL_BOOT", "1", 1));
    TEST(load() == 1);
    TEST(stages[0].size() == 1 && stages[0][0].words == vertex.words);
    TEST(stages[1].size() == 1 && stages[1][0].words == fragment.words);
    int packed;
    State loaded = learned_state(0, &packed);
    TEST(packed == 1 && loaded.mode == 4 && loaded.program == 7);
  }

  // Reject obsolete sources even when the file has a matching build key and CRC.
  stages[0].push_back({"#version 450\nuniform vec2 pica_depth;\nvoid main() {}", vertex.words});
  start_learning();
  store_shaders();
  TEST(load() == 0 && stages[0].empty() && stages[1].empty() && learned.empty());
  stages[0].push_back({"#version 400\nvoid main() {}", vertex.words});
  start_learning();
  store_shaders();
  TEST(load() == 0 && stages[0].empty() && stages[1].empty() && learned.empty());
  stages[0].push_back(vertex);
  stages[1].push_back(fragment);
  learned.push_back({state, 1, 0, 0});

  // A bad reference at the very end passes the CRC. Nothing may be published.
  learned.push_back(learned.front());
  learned.back().fragment = 1;
  start_learning();
  store_shaders();
  TEST(load() == 0 && stages[0].empty() && stages[1].empty() && learned.empty());
  TEST(!unlink(snapshot.c_str()) && !rmdir(dir));
}
