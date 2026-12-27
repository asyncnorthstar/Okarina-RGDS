// Private optimal-tiled textures live until the whole texture cache is
// drained. Suballocate them in creation order, with no per-image free list.
#pragma once

// ASSUMPTION: the block size tested at the two Kokiri transitions
// (12-vulkan.md) also leaves enough free memory on longer routes.
// Revisit if MemAvailable falls below the 256 MiB target there.
enum { TextureBlockBytes = 1 << 20 };
typedef struct {
  VkDeviceMemory memory;
  VkDeviceSize used;
  uint32_t type;
} TextureBlock;

static TextureBlock texture_blocks[MaxTextures];
static unsigned texture_block_count;

static VkDeviceMemory texture_memory(VkDevice device, VkMemoryAllocateInfo info,
                                     VkDeviceSize alignment, VkDeviceSize *offset) {
  if (info.allocationSize > TextureBlockBytes / 2)
    return VK_NULL_HANDLE;
  for (unsigned i = 0; i < texture_block_count; ++i) {
    TextureBlock *block = &texture_blocks[i];
    if (block->type != info.memoryTypeIndex) continue;
    VkDeviceSize start = (block->used + alignment - 1) & ~(alignment - 1);
    if (start > TextureBlockBytes - info.allocationSize) continue;
    block->used = start + info.allocationSize;
    *offset = start;
    return block->memory;
  }
  TEST(texture_block_count < MaxTextures);
  TextureBlock block = {.used = info.allocationSize, .type = info.memoryTypeIndex};
  info.allocationSize = TextureBlockBytes;
  VkResult status = vkAllocateMemory(device, &info, NULL, &block.memory);
  // A single image may still fit when the larger block does not.
  if (status == VK_ERROR_OUT_OF_DEVICE_MEMORY || status == VK_ERROR_OUT_OF_HOST_MEMORY)
    return VK_NULL_HANDLE;
  CHECK(status);
  texture_blocks[texture_block_count++] = block;
  *offset = 0;
  return block.memory;
}

static void release_texture_blocks(VkDevice device) {
  while (texture_block_count)
    vkFreeMemory(device, texture_blocks[--texture_block_count].memory, NULL);
}
