#pragma once
#include <cstdint>
#include <map>
#include <tuple>

// Count the exact stage pairs selected by the Vulkan reference renderer.
using Pair = std::tuple<uint64_t, uint32_t, uint64_t>;
static std::map<Pair, uint64_t> pairs;

static void observe(uint64_t vertex, uint32_t instances, uint64_t fragment) {
  ++pairs[{vertex, instances, fragment}];
}
