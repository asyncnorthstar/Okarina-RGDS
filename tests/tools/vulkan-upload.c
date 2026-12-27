// Check compact texture uploads without a Vulkan driver or SDK.
#include <assert.h>
#include <stdint.h>

typedef enum { VK_FORMAT_R8_UNORM, VK_FORMAT_R4G4B4A4_UNORM_PACK16,
               VK_FORMAT_R8G8B8A8_UNORM } VkFormat;
enum { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_ZERO,
       VK_COMPONENT_SWIZZLE_R, VK_IMAGE_ASPECT_COLOR_BIT };
typedef struct { int r, g, b, a; } VkComponentMapping;
typedef struct {
  uint64_t bufferOffset;
  uint32_t bufferRowLength, bufferImageHeight;
  struct { uint32_t aspectMask, mipLevel, baseArrayLayer, layerCount; } imageSubresource;
  struct { int32_t x, y, z; } imageOffset;
  struct { uint32_t width, height, depth; } imageExtent;
} VkBufferImageCopy;
#include "texture-upload.h"

static unsigned check(unsigned offset, int bytes, VkFormat format, int w, int h, int levels) {
  Texture t = {.w = w, .h = h, .lo = levels > 1, .hi = levels - 1, .offset = offset, .texel_bytes = bytes};
  assert(texture_format(t) == format);
  VkComponentMapping c = texture_components(format);
  if (bytes == 1) {
    assert(c.r == VK_COMPONENT_SWIZZLE_ZERO && c.g == c.r && c.b == c.r);
    assert(c.a == VK_COMPONENT_SWIZZLE_R);
  } else {
    assert(c.r == VK_COMPONENT_SWIZZLE_IDENTITY && c.g == c.r && c.b == c.r && c.a == c.r);
  }

  VkBufferImageCopy copy[TextureLevels + 1] = {0};
  assert(texture_regions(t, copy) == (unsigned)levels);
  for (int i = 0; i < levels; ++i) {
    const VkBufferImageCopy *p = &copy[i];
    assert(p->bufferOffset == offset && !(offset % 4));
    assert(!p->bufferRowLength && !p->bufferImageHeight);
    assert(p->imageSubresource.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT);
    assert(p->imageSubresource.mipLevel == (unsigned)i);
    assert(!p->imageSubresource.baseArrayLayer && p->imageSubresource.layerCount == 1);
    assert(!p->imageOffset.x && !p->imageOffset.y && !p->imageOffset.z);
    assert(p->imageExtent.width == (unsigned)w && p->imageExtent.height == (unsigned)h);
    assert(p->imageExtent.depth == 1);
    offset += w * h * bytes;
    w /= 2;
    h /= 2;
  }
  assert(!copy[levels].imageExtent.width);
  return offset;
}

int main(void) {
  // A single black texel precedes mixed formats in the live staging buffer.
  unsigned offset = check(0, 4, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, 1);
  offset = check(offset, 1, VK_FORMAT_R8_UNORM, 64, 32, 3);
  offset = check(offset, 2, VK_FORMAT_R4G4B4A4_UNORM_PACK16, 64, 32, 3);
  offset = check(offset, 4, VK_FORMAT_R8G8B8A8_UNORM, 64, 32, 3);
  assert(offset == 4 + 7 * (64 * 32 + 32 * 16 + 16 * 8));

  // Three complete RGBA4 mip chains and one tile exactly fill 8 MiB.
  offset = 0;
  for (int i = 0; i < 3; ++i)
    offset = check(offset, 2, VK_FORMAT_R4G4B4A4_UNORM_PACK16, 1024, 1024, 8);
  assert(check(offset, 2, VK_FORMAT_R4G4B4A4_UNORM_PACK16, 8, 8, 1) == (8u << 20));
}
