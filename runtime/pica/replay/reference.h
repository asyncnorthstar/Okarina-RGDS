#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace reference {
// Compile final Vulkan GLSL. Throws on compiler or I/O failure.
std::vector<uint32_t> compile(const std::string& source, bool vert);
// A real render pass with two clears and a transfer back to host memory.
bool clear(uint32_t w, uint32_t h, const uint8_t rgba[4], const uint8_t top[4],
           uint8_t* image, const char** why);
extern void (*pair_log)(uint64_t vertex, uint32_t instances, uint64_t fragment);
extern void (*link_log)(const char* stage, uint64_t hash, uint64_t key, double ms);
}
