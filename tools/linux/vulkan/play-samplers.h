// Each retained material can bind three distinct biases, even for one image.
#ifdef LIVE_CATALOG
enum { MaxSamplers = 3 * MaxMaterials };

static int sampler_bias_supported(float max_bias, uint32_t max_samplers) {
  // create_screens also owns one sampler, including in direct panel mode.
  return max_bias >= 16.f && max_samplers > MaxSamplers;
}
#else
enum { MaxSamplers = MaxTextures };
#endif

typedef struct {
  int min, mag, s, t, lo, hi;
  float bias;
} SamplerKey;

static struct {
  SamplerKey key;
  VkSampler handle;
} samplers[MaxSamplers];
static int sampler_count;

static VkSampler texture_sampler(VkDevice device, Texture t, float bias) {
  const SamplerKey key = {t.min, t.mag, t.s, t.t, t.lo, t.hi, bias};
  for (int i = 0; i < sampler_count; ++i)
    if (!memcmp(&key, &samplers[i].key, sizeof key))
      return samplers[i].handle;

  TEST(sampler_count < MaxSamplers);
  TEST((t.mag == 9728 || t.mag == 9729) &&
       t.min >= 9984 && t.min <= 9987);
  VkSamplerCreateInfo si = {
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      // Scene minification codes 9984..9987 encode the texel filter
      // in bit zero and the mip filter in bit one.
      .minFilter = (t.min & 1) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
      .magFilter = t.mag == 9729 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
      .mipmapMode = (t.min & 2) ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                : VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .mipLodBias = bias,
      .minLod = t.lo,
      .maxLod = t.hi,
      .addressModeU = wrap(t.s),
      .addressModeV = wrap(t.t)};
  samplers[sampler_count].key = key;
  CHECK(vkCreateSampler(device, &si, NULL, &samplers[sampler_count].handle));
  return samplers[sampler_count++].handle;
}

static void release_samplers(VkDevice device) {
  while (sampler_count)
    vkDestroySampler(device, samplers[--sampler_count].handle, NULL);
}
