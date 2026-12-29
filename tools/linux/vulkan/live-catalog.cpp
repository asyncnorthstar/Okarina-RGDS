// Device counterpart of rom-recipes.py. Only the player's imported game
// supplies shader sources. Ranking affects residency, never draw state.
#include "native.h"
#include "play-intensity.h"
#include "shaderlist.h"
#include "dialog-font.h"
#include <algorithm>
#include <array>
#include <fcntl.h>
#include <map>
#include <string>
#include <tuple>
#include <unistd.h>
#include <vector>

namespace {
using Fixed = std::array<int, 12>;
using Job = std::tuple<Fixed, int, uint64_t>;
std::map<Job, unsigned> ranks;
// Every recipe in this catalogue uses the same vertex shader. Cache
// the pair ID beside its fragment text for this one preparation only.
struct Material {
  std::string text;
  int program;
  std::string white;
  int white_program;
};
std::map<uint64_t, Material> sources;
std::vector<std::pair<int, int>> white_programs;
std::string vertex;
std::vector<BootRecipe> catalog;

template<class T> T read_field(const uint8_t *p) {
  T value;
  memcpy(&value, p, sizeof value);
  return value;
}

// USA Rev 1 template dispatch and tables, see rom-recipes.py template_state.
Fixed template_state(const shaderlist::Row &r) {
  TEST(r.config && r.writes && r.compares && r.blends);
  unsigned flags = read_field<uint32_t>(r.config);
  unsigned b = read_field<uint16_t>(r.config+4), d = read_field<uint16_t>(r.config+6);
  TEST(b <= 3 && d <= 3);
  int compare = d == 2 ? 519 : read_field<int>(r.compares + 4*d);
  int write = read_field<int>(r.writes + 4*d);
  const uint8_t *p = r.blends + 36*b + 4;
  auto factor = [&](int offset) { return read_field<uint16_t>(p + offset); };
  return {flags & 32 ? 4 : 5, !(flags & 4), compare, write, b != 0,
          b ? factor(0) : 1, b ? factor(2) : 0, b ? factor(8) : 1, b ? factor(10) : 0,
          b ? factor(4) : 32774, b ? factor(12) : 32774, 15};
}

void observe(const shaderlist::Row &r, uint64_t hash, bool alpha, bool fog) {
  if (!*r.archive) {
    if (r.template_va) ranks.try_emplace({template_state(r), 0, hash}, 0);
    if (fog) return;
    // ASSUMPTION: the common effect strips predicted by candidates()
    // cover the first visit. A new live pipeline identifies a miss.
    for (int c : {0, 1})
      for (int z : {513, 519})
        for (int dst : {1, 771})
          ranks[{Fixed{5,c,z,0,1,770,dst,770,dst,32774,32774,15},0,hash}] += c ? 48 : 24;
    for (int w : {0, 1})
      ranks[{Fixed{5,1,519,w,1,770,771,770,771,32774,32774,15},1,hash}] += 18;
    ranks[{Fixed{5,1,519,1,0,1,0,1,0,32774,32774,15},0,hash}] += 18;
    ranks[{Fixed{5,1,513,0,1,770,1,770,1,32779,32779,15},0,hash}] += 18;
    return;
  }
  // Recipe blend fields use the same PICA indices as live draws.
  const auto &ops = scene_format::kBlendEquations;
  unsigned blend = 0;
  for (unsigned i = 0; i < r.n; ++i)
    if (r.words[i].reg == 0x101) blend = r.words[i].value;
  TEST((r.cull == 1 || r.cull == 3) && unsigned(r.test) <= 1 && unsigned(r.write) <= 1 &&
       r.depth >= 512 && r.depth <= 519 && (blend & 255) < 5 && (blend >> 8 & 255) < 5);
  auto factor = [&](int shift) {
    unsigned i = blend >> shift & 15;
    TEST(i < 14);
    return int(scene_format::kBlendFactors[i]);
  };
  Fixed state{4, r.cull == 1, r.test ? r.depth : 519, r.test && r.write, blend != 0x01010000,
              factor(16), factor(20), factor(24), factor(28), int(ops[blend & 255]),
              int(ops[blend >> 8 & 255]), alpha ? 7 : 15};
  // Keep the host ranking for shared UI, frequent actors and overrides.
  auto prefix = [&](const char *s) { return !strncmp(r.archive, s, strlen(s)); };
  unsigned weight = prefix("/actor/") ? 4 : 2;
  if (!fog && (prefix("/misc/") || prefix("/kankyo/"))) weight = 32;
  if (prefix("/actor/zelda_keep.") || prefix("/actor/zelda_link_") || prefix("/actor/menu_"))
    weight = 24;
  for (int packed : {0, 1}) {
    if (!(r.layouts & (1u << packed))) continue;
    ranks[{state, packed, hash}] += r.override ? weight : 4*weight;
    if (r.override && r.test) {
      auto alternate = state;
      alternate[3] ^= 1;
      ranks[{alternate, packed, hash}] += weight;
    }
  }
}

shaderlist::RomFs open_game() {
  const char *path = play_option("OKARINA_ROMFS");
  TEST(path);
  std::string spec(path);
  auto take = [&]() {
    size_t i = spec.rfind(':');
    TEST(i != std::string::npos);
    char *end;
    uint64_t n = strtoull(spec.c_str()+i+1, &end, 0);
    TEST(!*end);
    spec.resize(i);
    return n;
  };
  uint64_t size = take(), base = take();
  int fd = open(spec.c_str(), O_RDONLY);
  TEST(fd >= 0);
  return {fd, base, size};
}

void read_game(shaderlist::List &list) {
  const char *dir = play_option("XDG_CACHE_HOME");
  TEST(dir);
  const auto fs = open_game();
  char error[256] = {};
  bool ok = list.make(fs, error, sizeof error);
  close(fs.fd);
  int fd;
  if (ok) {
#ifdef __ANDROID__
    fd = open(play_option("OKARINA_ELF"), O_RDONLY);
#else
    fd = open((std::string(dir) + "/code.elf").c_str(), O_RDONLY);
#endif
    TEST(fd >= 0);
    off_t n = lseek(fd, 0, SEEK_END);
    TEST(n > 0 && n < (64 << 20));
    std::vector<uint8_t> elf(n);
    TEST(pread(fd, elf.data(), n, 0) == n);
    close(fd);
    ok = list.add_code(elf.data(), n, error, sizeof error);
  }
  if (!ok || list.counts().undecoded_rows || list.code_counts().undecoded) {
    VK_LOG("pica: STOP Vulkan material catalogue: %s (%u rows, %u templates undecoded)\n",
            error, list.counts().undecoded_rows, list.code_counts().undecoded);
    exit(1);
  }
}
} // namespace

// The shader cache may skip build_catalog entirely on a warm start.
namespace boss {
void load_dialogue_font(dialogue::Font &font) {
  const auto fs = open_game();
  char error[256] = {};
  bool ok = font.load(fs, error, sizeof error);
  close(fs.fd);
  if (!ok) {
    VK_LOG("pica: STOP Vulkan dialogue font: %s\n", error);
    exit(1);
  }
}
} // namespace boss

unsigned build_catalog(const BootRecipe **recipes, int allow_packed) {
  shaderlist::List list;
  list.observe = observe;
  list.on_program = [](uint64_t hash, const char *text) {
    sources.emplace(hash, Material{text, 0, {}, 0});
  };
  read_game(list);
  vertex = list.vertex_glsl();
  for (uint32_t i = 0; i < list.size(); ++i) {
    const auto &p = list[i];
    if (p.count != pica::kCountNone || p.alpha_func != 1 || !intensity::matches(p.c)) continue;
    auto c = p.c;
    intensity::specialize(c);
    char *text = nullptr;
    TEST(pica::combiner_glsl(c, list.vertex().config, p.textures, &text, p.alpha_func, p.count)
         == pica::kNumRegs);
    sources.at(p.glsl_hash).white = text;
    free(text);
  }
  TEST(!ranks.empty() && ranks.size() <= 4096);
  if (!allow_packed) {
    // Merge before ranking so both layouts contribute to residency and
    // parallel jobs never write the same pipeline handle.
    std::map<Job, unsigned> expanded;
    for (const auto &[job, score] : ranks)
      expanded[{std::get<0>(job), 0, std::get<2>(job)}] += score;
    ranks.swap(expanded);
  }
  std::vector<std::pair<Job, unsigned>> ordered(ranks.begin(), ranks.end());
  std::sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) {
    return a.second == b.second ? a.first < b.first : a.second > b.second;
  });
  for (auto &[job, score] : ordered) {
    auto &[state, packed, key] = job;
    auto &[mode,cull,depth,write,blend,sr,dr,sa,da,eq,ae,mask] = state;
    auto &source = sources.at(key);
    catalog.push_back({{0,mode,cull,depth,write,blend,sr,dr,sa,da,eq,ae,mask}, packed,
                       vertex.c_str(), source.text.c_str(), &source.program});
  }
  VK_LOG("Vulkan: %zu material shaders, %zu variants\n", sources.size(), catalog.size());
  *recipes = catalog.data();
  return catalog.size();
}

// Preserve the ranked prefix, both vertex layouts and every ordinary
// material. An alternative needs the same pipeline states as its source.
unsigned append_intensity_jobs(const BootRecipe **recipes) {
  const size_t count = catalog.size();
  for (auto &[key, source] : sources) {
    if (source.white.empty()) continue;
    for (size_t i = 0; i < count; ++i) {
      auto recipe = catalog[i];
      if (recipe.program != &source.program) continue;
      recipe.program = &source.white_program;
      recipe.fragment = source.white.c_str();
      catalog.push_back(recipe);
    }
  }
  *recipes = catalog.data();
  return catalog.size();
}

int intensity_program(int program) {
  for (auto [base, white] : white_programs)
    if (program == base) return white;
  return 0;
}

void reset_intensity_programs() { white_programs.clear(); }

void release_catalog() {
  reset_intensity_programs();
  for (const auto &[key, source] : sources)
    if (source.program && source.white_program)
      white_programs.emplace_back(source.program, source.white_program);
  ranks.clear();
  sources.clear();
  vertex.clear();
  catalog.clear();
}
