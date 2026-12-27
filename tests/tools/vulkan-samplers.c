// Check the live sampler cache without a Vulkan driver or SDK.
#include "scene.h"
#include <assert.h>

enum { VK_SUCCESS, VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
       VK_FILTER_NEAREST, VK_FILTER_LINEAR,
       VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_MIPMAP_MODE_LINEAR };
typedef unsigned VkDevice, VkSampler;
typedef struct {
  int sType, minFilter, magFilter, mipmapMode, addressModeU, addressModeV;
  float minLod, maxLod, mipLodBias;
} VkSamplerCreateInfo;

static unsigned created, freed;
static VkSamplerCreateInfo live[3 * MaxMaterials + 1];
static int wrap(int mode) { return mode + 1; }

static int vkCreateSampler(VkDevice device, const VkSamplerCreateInfo *info,
                           const void *callbacks, VkSampler *out) {
  assert(device == 1 && !callbacks && created < 3 * MaxMaterials);
  *out = ++created;
  live[*out] = *info;
  return VK_SUCCESS;
}

static void vkDestroySampler(VkDevice device, VkSampler sampler, const void *callbacks) {
  assert(device == 1 && !callbacks && sampler && sampler <= created);
  assert(live[sampler].sType == VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
  live[sampler].sType = 0;
  ++freed;
}

#define CHECK(call) assert((call) == VK_SUCCESS)
#include "play-samplers.h"

static VkSampler request(Texture t, float bias) {
  VkSampler id = texture_sampler(1, t, bias);
  assert(id && id <= created);
  const VkSamplerCreateInfo *s = &live[id];
  assert(s->sType == VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
  assert(s->minFilter == (t.min == 9985 || t.min == 9987 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST));
  assert(s->magFilter == (t.mag == 9729 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST));
  assert(s->mipmapMode == (t.min >= 9986 ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                        : VK_SAMPLER_MIPMAP_MODE_NEAREST));
  assert(s->addressModeU == wrap(t.s) && s->addressModeV == wrap(t.t));
  assert(s->minLod == t.lo && s->maxLod == t.hi && s->mipLodBias == bias);
  return id;
}

int main(void) {
  Texture t = {.w = 1024, .h = 1024, .min = 9984, .mag = 9728,
               .s = 10497, .t = 33648, .lo = 0, .hi = 4};
  VkSampler ids[13];
  for (int i = 0; i < 13; ++i) ids[i] = request(t, i / 256.f);
  // Another image with the same sampling state reuses every bias.
  Texture other = t;
  other.w = 512;
  other.h = 256;
  other.offset = 4096;
  for (int i = 12; i >= 0; --i) assert(request(other, i / 256.f) == ids[i]);
  assert(created == 13);
  request(t, -16.f);
  request(t, 4095 / 256.f);

  // Change one field at a time, keeping the image and bias fixed.
  for (int min = 9985; min <= 9987; ++min) {
    other = t;
    other.min = min;
    request(other, 0);
  }
  other = t;
  other.mag = 9729;
  request(other, 0);
  other = t;
  other.s = 33071;
  request(other, 0);
  other = t;
  other.t = 33071;
  request(other, 0);
  other = t;
  other.lo = 1;
  request(other, 0);
  other = t;
  other.hi = 3;
  request(other, 0);
  unsigned total = created;
  assert(request(t, 0) == ids[0] && created == total && !freed);
  release_samplers(1);
  release_samplers(1);
  assert(freed == created);
  assert(request(t, 0) != ids[0] && created == total + 1);
  release_samplers(1);
  assert(freed == created);

#ifdef LIVE_CATALOG
  assert(RetainedMaterials == MaxDraws / 2);
  assert(MaxMaterials >= RetainedMaterials + MaxDraws);
  assert(!sampler_bias_supported(16.f, 3 * MaxMaterials));
  assert(!sampler_bias_supported(15.f, 3 * MaxMaterials + 1));
  assert(sampler_bias_supported(16.f, 3 * MaxMaterials + 1));

  // One image, all three bindings per material, distinct legal PICA biases.
  created = freed = 0;
  for (int i = 0; i < 3 * MaxMaterials; ++i) request(t, (i - 4096) / 256.f);
  assert(created == 3 * MaxMaterials && request(t, -16.f) == 1);
  release_samplers(1);
  assert(freed == created && !sampler_count);
#endif
}
