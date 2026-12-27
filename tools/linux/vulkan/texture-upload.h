// Image views and tightly packed mip copies share the PICA texture layout.
#pragma once
#include "scene.h"

enum { TextureLevels = 16 }; // The highest mip level is a four-bit register field.

static VkFormat texture_format(Texture t) {
#ifdef PLUS_VULKAN
  if (t.texel_bytes == 1) return VK_FORMAT_R8_UNORM;
  if (t.texel_bytes == 2) return VK_FORMAT_R4G4B4A4_UNORM_PACK16;
  TEST(t.texel_bytes == 4);
#else
  (void)t;
#endif
  return VK_FORMAT_R8G8B8A8_UNORM;
}

static VkComponentMapping texture_components(VkFormat format) {
  // The PICA A4 and A8 formats have zero RGB. Store just the alpha.
  if (format == VK_FORMAT_R8_UNORM)
    return (VkComponentMapping){VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO,
                                VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R};
  return (VkComponentMapping){0};
}

static uint32_t texture_regions(Texture t, VkBufferImageCopy copy[TextureLevels]) {
  unsigned texel = 4;
#ifdef PLUS_VULKAN
  texel = t.texel_bytes;
#endif
  TEST(t.hi >= 0 && t.hi < TextureLevels);
  for (int j = 0; j <= t.hi; ++j) {
    uint32_t w = t.w >> j, h = t.h >> j;
    copy[j] = (VkBufferImageCopy){
        .bufferOffset = t.offset,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, j, 0, 1},
        .imageExtent = {w, h, 1}};
    // Every PICA level consists of complete 8x8 tiles.
    t.offset += w * h * texel;
  }
  return t.hi + 1;
}
