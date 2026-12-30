// Private to play-shader.cpp. Treat a snapshot as one transaction: check
// the entire file before publishing any source, SPIR-V or learned state.
#pragma once
#include "native.h"
#include "play-glsl.h"
#include <vector>
#include <pthread.h>
#include <unistd.h>
#include "png_store.h"

namespace {
struct Stage {
  std::string source;
  std::vector<uint32_t> words;
};
std::vector<Stage> stages[2];
struct Pair {
  size_t stage[2];
  size_t instanced = SIZE_MAX;
};
std::vector<Pair> pairs;

constexpr size_t MaxFile = 16 << 20;
constexpr unsigned MaxLearned = 256;
struct Learned {
  State state;
  int packed;
  uint32_t vertex, fragment;
};
std::vector<Learned> learned;
std::string snapshot;
size_t savedStages, savedJobs;
bool learning;

struct Reader {
  const uint8_t *p;
  size_t left;
  bool take(void *dst, size_t n) {
    if (n > left) return false;
    memcpy(dst, p, n);
    p += n;
    left -= n;
    return true;
  }
};

// The reader owns its temporary tables until the render thread joins it.
// Opening, option lookup and publication stay on the render thread.
struct Snapshot {
  FILE *file;
  char key[64];
  bool bias, valid;
  std::vector<Stage> loaded[2];
  std::vector<Learned> jobs;
  bool restore(Reader);
};

bool Snapshot::restore(Reader r) {
  for (auto &list : loaded) {
    uint32_t count;
    if (!r.take(&count, 4) || count > MaxDraws) return false;
    while (count--) {
      uint32_t length, words;
      if (!r.take(&length, 4) || !r.take(&words, 4) ||
          length < ShaderVersion.size() || length > r.left || words < 5 ||
          words > (r.left - length) / 4 ||
          memcmp(r.p, ShaderVersion.data(), ShaderVersion.size()) || memchr(r.p, 0, length))
        return false;
      Stage stage;
      stage.source.assign(reinterpret_cast<const char *>(r.p), length);
      // Old vertex stages already applied the depth map before clipping.
      // Reject their learned pipelines even with a manually reused build key.
      if (&list == &loaded[0] && stage.source.find("uniform vec2 pica_depth;") != std::string::npos)
        return false;
      // A driver update can change the sampler limit without changing the
      // build key. Do not retain both fragment catalogues in one snapshot.
      if (&list == &loaded[1]) {
        const bool selected = sampler_bias_source(stage.source, bias);
        if (stage.source.ends_with(SamplerMarker) != selected) return false;
      }
      r.p += length;
      r.left -= length;
      stage.words.resize(words);
      if (!r.take(stage.words.data(), words * 4) || stage.words[0] != 0x07230203)
        return false;
      list.push_back(std::move(stage));
    }
  }
  if (r.left % sizeof(Learned) || r.left / sizeof(Learned) > MaxLearned) return false;
  jobs.resize(r.left / sizeof(Learned));
  for (auto &job : jobs)
    if (!r.take(&job, sizeof job) || unsigned(job.packed) > 1 ||
        job.vertex >= loaded[0].size() || job.fragment >= loaded[1].size())
      return false;
  return true;
}

bool replace_file(const std::string &path, const std::vector<uint8_t> &data) {
  auto temp = path + ".tmp";
  FILE *f = fopen(temp.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size() &&
            !fflush(f) && !fsync(fileno(f));
  if (!fclose(f) && ok && !rename(temp.c_str(), path.c_str())) return true;
  unlink(temp.c_str());
  return false;
}
} // namespace

extern "C" void reset_shaders() {
  for (auto &list : stages) list.clear();
  pairs.clear();
  snapshot.clear();
  learned.clear();
  learning = false;
  savedStages = savedJobs = 0;
}

namespace {
bool open_snapshot(Snapshot &s) {
  const char *key = play_option("VK_PLAY_KEY"), *dir = play_option("XDG_CACHE_HOME");
  if (!key || strlen(key) != 64 || !dir || *dir != '/' ||
      play_option("VK_SKIP_PREPARE") || getenv("VK_CAPTURE_RECIPES")) return false;
  snapshot = std::string(dir) + "/vulkan.bin";
  memcpy(s.key, key, sizeof s.key);
  s.bias = play_sampler_bias;
  s.file = fopen(snapshot.c_str(), "rb");
  return s.file != nullptr;
}

void *read_snapshot(void *arg) {
  auto &s = *static_cast<Snapshot *>(arg);
  FILE *f = s.file;
  long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
  rewind(f);
  std::vector<uint8_t> data(n > 68 && n <= long(MaxFile) ? n : 0);
  bool ok = !data.empty() && fread(data.data(), 1, data.size(), f) == data.size();
  fclose(f);
  if (ok) {
    uint32_t crc;
    memcpy(&crc, data.data(), 4);
    s.valid = !memcmp(data.data()+4, s.key, sizeof s.key) &&
              crc == png_store::crc32(0, data.data()+4, n-4) &&
              s.restore({data.data()+68, data.size()-68});
  }
  return nullptr;
}

unsigned publish_snapshot(Snapshot &s) {
  if (!s.valid) {
    VK_LOG("Vulkan: ignoring stale or damaged shader cache\n");
    return 0;
  }
  for (int i = 0; i < 2; ++i) stages[i].swap(s.loaded[i]);
  learned.swap(s.jobs);
  savedStages = stages[0].size() + stages[1].size();
  savedJobs = learned.size();
  VK_LOG("Vulkan: restored %zu stages and %zu learned pipelines\n", savedStages, savedJobs);
  return learned.size();
}
} // namespace

#ifdef LIVE_CATALOG
extern "C" unsigned load_catalog(const BootRecipe **recipes, int packed, unsigned *learned_count) {
  Snapshot s{};
  const bool present = open_snapshot(s);
  pthread_t worker;
  const bool parallel = present && play_option("VK_PARALLEL_BOOT") &&
                        !pthread_create(&worker, nullptr, read_snapshot, &s);
  const unsigned built = build_catalog(recipes, packed);
  // No early return on cancellation: the worker borrows s until joined.
  if (parallel) TEST(!pthread_join(worker, nullptr));
  else if (present) read_snapshot(&s);
  *learned_count = present ? publish_snapshot(s) : 0;
  return built;
}
#else
extern "C" unsigned load_shaders() {
  Snapshot s{};
  if (!open_snapshot(s)) return 0;
  read_snapshot(&s);
  return publish_snapshot(s);
}
#endif

extern "C" State learned_state(unsigned i, int *packed) {
  const auto &job = learned[i];
  State state = job.state;
  state.program = play_shader(stages[0][job.vertex].source.c_str(),
                              stages[1][job.fragment].source.c_str());
  *packed = job.packed;
  return state;
}

extern "C" void start_learning() { learning = !snapshot.empty(); }

extern "C" void learn_state(State state, int packed) {
  if (!learning || learned.size() >= MaxLearned) return;
  auto pair = pairs[state.program - 1];
  state.program = 0;
  learned.push_back({state, packed, uint32_t(pair.stage[0]), uint32_t(pair.stage[1])});
}

extern "C" void store_shaders() {
  if (!learning || (savedJobs == learned.size() &&
      savedStages == stages[0].size() + stages[1].size())) return;
  std::vector<uint8_t> data(68);
  memcpy(data.data()+4, play_option("VK_PLAY_KEY"), 64);
  auto append = [&](const void *p, size_t n) {
    if (n > MaxFile - data.size()) return false;
    auto bytes = static_cast<const uint8_t *>(p);
    data.insert(data.end(), bytes, bytes+n);
    return true;
  };
  for (const auto &list : stages) {
    uint32_t count = list.size();
    if (list.size() > MaxDraws || !append(&count, 4)) return;
    for (auto &s : list) {
      uint32_t sizes[] = {uint32_t(s.source.size()), uint32_t(s.words.size())};
      if (!append(sizes, sizeof sizes) || !append(s.source.data(), s.source.size()) ||
          !append(s.words.data(), s.words.size()*4)) return;
    }
  }
  for (auto &job : learned)
    if (!append(&job, sizeof job)) return;
  uint32_t crc = png_store::crc32(0, data.data()+4, data.size()-4);
  memcpy(data.data(), &crc, 4);
  VK_LOG("Vulkan: shader snapshot %s (%zu bytes, %zu learned)\n",
          replace_file(snapshot, data) ? "saved" : "failed", data.size(), learned.size());
}

#ifdef __ANDROID__
// Android's Vulkan driver consumes an opaque cache. Only pass back a complete
// blob produced for this physical device and pipeline cache UUID.
#include <vulkan/vulkan.h>
namespace {
constexpr size_t MaxDriverBytes = 64u << 20;
std::string driver_file;
size_t driver_bytes;

// Version the driver blob independently of the app build. Mixing the old
// and optimized RG DS pipelines can exceed the file limit and leave the
// old cache in place on every restart. Keep seed zero on other drivers.
uint32_t driver_crc(const uint8_t *data, size_t bytes) {
  return png_store::crc32(play_optimize_vertices ? 1u : 0u, data, bytes);
}
}

extern "C" VkResult android_cache_open(VkDevice device, const VkPhysicalDeviceProperties *props,
                                       VkPipelineCache *out) {
  driver_file = std::string(play_option("XDG_CACHE_HOME")) + "/vulkan-driver.bin";
  driver_bytes = 0;
  VkPipelineCacheCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
  if (FILE *f = fopen(driver_file.c_str(), "rb")) {
    long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    rewind(f);
    VkPipelineCacheHeaderVersionOne h;
    uint32_t crc;
    std::vector<uint8_t> data(n >= long(sizeof h + 4) && n <= long(MaxDriverBytes + 4) ? n - 4 : 0);
    bool ok = !data.empty() && fread(&crc, 4, 1, f) == 1 &&
              fread(data.data(), data.size(), 1, f) == 1 &&
              driver_crc(data.data(), data.size()) == crc;
    fclose(f);
    if (ok) {
      memcpy(&h, data.data(), sizeof h);
      if (h.headerSize == sizeof h && h.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
          h.vendorID == props->vendorID && h.deviceID == props->deviceID &&
          !memcmp(h.pipelineCacheUUID, props->pipelineCacheUUID, VK_UUID_SIZE)) {
        info.initialDataSize = data.size();
        info.pInitialData = data.data();
        if (vkCreatePipelineCache(device, &info, nullptr, out) == VK_SUCCESS) {
          driver_bytes = data.size();
          LOG("Vulkan: restored %zu driver bytes", driver_bytes);
          return VK_SUCCESS;
        }
      }
    }
    LOG("Vulkan: ignoring incompatible or damaged driver cache");
    info.initialDataSize = 0;
    info.pInitialData = nullptr;
  }
  return vkCreatePipelineCache(device, &info, nullptr, out);
}

extern "C" void android_cache_save(VkDevice device, VkPipelineCache cache) {
  size_t n = 0;
  if (vkGetPipelineCacheData(device, cache, &n, nullptr) != VK_SUCCESS ||
      !n || n == driver_bytes) return;
  if (n > MaxDriverBytes) {
    LOG("Vulkan: driver cache too large to save (%zu bytes)", n);
    return;
  }
  std::vector<uint8_t> data(4 + n);
  if (vkGetPipelineCacheData(device, cache, &n, data.data() + 4) != VK_SUCCESS ||
      n + 4 != data.size()) return;
  uint32_t crc = driver_crc(data.data() + 4, n);
  memcpy(data.data(), &crc, 4);
  if (replace_file(driver_file, data)) {
    driver_bytes = n;
    LOG("Vulkan: saved %zu driver bytes", n);
  } else LOG("Vulkan: cannot save driver cache");
}
#endif
