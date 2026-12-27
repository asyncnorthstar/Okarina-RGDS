// Exercise the live texture allocator without a Vulkan driver or SDK.
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

enum { MaxTextures = 8, VK_NULL_HANDLE = 0, VK_SUCCESS = 0,
       VK_ERROR_OUT_OF_HOST_MEMORY = -1, VK_ERROR_OUT_OF_DEVICE_MEMORY = -2 };
typedef int VkResult;
typedef unsigned VkDevice, VkDeviceMemory;
typedef uint64_t VkDeviceSize;
typedef struct {
  VkDeviceSize allocationSize;
  uint32_t memoryTypeIndex;
} VkMemoryAllocateInfo;

static VkResult vkAllocateMemory(VkDevice, const VkMemoryAllocateInfo *, const void *, VkDeviceMemory *);
static void vkFreeMemory(VkDevice, VkDeviceMemory, const void *);
#define CHECK(call) assert((call) == VK_SUCCESS)
#define TEST(condition) assert(condition)
#include "texture-memory.h"

static VkResult result;
static unsigned attempts, allocated, freed, live[MaxTextures + 1];

static VkResult vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info,
                                 const void *callbacks, VkDeviceMemory *memory) {
  assert(device == 1 && !callbacks && info->allocationSize == TextureBlockBytes);
  ++attempts;
  if (result != VK_SUCCESS) return result;
  assert(allocated < MaxTextures);
  *memory = ++allocated;
  live[*memory] = info->memoryTypeIndex + 1;
  return VK_SUCCESS;
}

static void vkFreeMemory(VkDevice device, VkDeviceMemory memory, const void *callbacks) {
  assert(device == 1 && !callbacks && memory && memory <= allocated && live[memory]);
  live[memory] = 0;
  ++freed;
}

static VkDeviceMemory request(unsigned type, VkDeviceSize size, VkDeviceSize alignment,
                              VkDeviceSize expected) {
  VkDeviceSize offset = 0;
  VkMemoryAllocateInfo info = {.allocationSize = size, .memoryTypeIndex = type};
  VkDeviceMemory memory = texture_memory(1, info, alignment, &offset);
  assert(offset == expected);
  if (memory) {
    assert(memory <= allocated && live[memory] == type + 1);
    assert(offset % alignment == 0 && offset + size <= TextureBlockBytes);
  }
  return memory;
}

int main(void) {
  const VkDeviceSize half = TextureBlockBytes / 2;
  // The alignment gap and the next image exactly fill the first block.
  VkDeviceMemory first = request(0, half - 1, 1, 0);
  VkDeviceMemory other = request(2, 257, 1, 0);
  assert(first && other && first != other);
  assert(request(0, half, 256, half) == first);
  assert(request(2, 35, 128, 384) == other);
  assert(request(2, 1, 1, 419) == other);
  assert(attempts == 2);

  // The caller can still try a dedicated allocation at offset zero.
  assert(!request(2, half + 1, 1, 0) && attempts == 2);
  result = VK_ERROR_OUT_OF_HOST_MEMORY;
  assert(!request(0, 1, 1, 0));
  result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
  assert(!request(0, 1, 1, 0));
  assert(attempts == 4 && allocated == 2);
  result = VK_SUCCESS;
  VkDeviceMemory next = request(0, 1, 1, 0);
  assert(next && next != first && allocated == 3);
  assert(request(2, 8, 4, 420) == other);
  release_texture_blocks(1);
  release_texture_blocks(1);
  assert(freed == allocated);

  assert(request(2, 64, 64, 0) && allocated == 4);
  assert(freed == 3);
  release_texture_blocks(1);
  assert(freed == allocated);
}
