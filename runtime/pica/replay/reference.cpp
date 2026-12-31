// The headless reference follows the player's shader interface. Keep both
// attachments live between draws, then read them at the PICA flush boundary.
// The host uses Vulkan-Hpp scoped handles. All exceptions stop at this API.
#include <vulkan/vulkan.hpp>
#include "reference.h"
#include "reference-cache.h"
#include "pipeline.h"
#include "play-glsl.h"
#include "profile.h"
#include "texture.h"
#include <sys/wait.h>
#include <unistd.h>
#include <memory>
#include <algorithm>
#include <cerrno>
#include <unordered_map>

namespace reference {
void (*pair_log)(uint64_t, uint32_t, uint64_t);
void (*link_log)(const char*, uint64_t, uint64_t, double);

namespace {
using namespace vk;
constexpr auto colour = Format::eR8G8B8A8Unorm, depth = Format::eD24UnormS8Uint;
constexpr auto rgb = ImageAspectFlagBits::eColor, z = ImageAspectFlagBits::eDepth;
constexpr auto ds = z | ImageAspectFlagBits::eStencil;
constexpr auto sample = SampleCountFlagBits::e1;
constexpr auto general = ImageLayout::eGeneral;
constexpr auto all = PipelineStageFlagBits::eAllCommands;
constexpr auto writes = AccessFlagBits::eMemoryWrite;
constexpr auto access = writes | AccessFlagBits::eMemoryRead;
constexpr auto texture = DescriptorType::eCombinedImageSampler;
constexpr auto uniform = DescriptorType::eUniformBuffer;
constexpr auto vertex = ShaderStageFlagBits::eVertex, fragment = ShaderStageFlagBits::eFragment;
using Usage = BufferUsageFlagBits;
using ImageUsage = ImageUsageFlagBits;

struct Pixels {
  UniqueDeviceMemory memory;
  UniqueImage image;
  UniqueImageView view;
  UniqueSampler sampler;
};

struct Mapped {
  UniqueDeviceMemory memory;
  UniqueBuffer buffer;
  uint8_t* data{};
  size_t size{};
};

struct CachedTexture {
  pica::TexUnit unit;
  std::vector<uint8_t> source;
  Pixels pixels;
  Mapped upload;

  bool matches(const pica::TexUnit& t, const uint8_t* src) const {
    // All sampler fields are part of the descriptor. Compare the encoded
    // texels too. This covers CPU writes, fills, copies and render targets.
    return unit.format == t.format && unit.width == t.width && unit.height == t.height &&
           unit.levels == t.levels && unit.min_level == t.min_level &&
           unit.mag_linear == t.mag_linear && unit.min_linear == t.min_linear &&
           unit.mip_linear == t.mip_linear && unit.wrap_s == t.wrap_s && unit.wrap_t == t.wrap_t &&
           source.size() == t.bytes && (!src || !memcmp(src, source.data(), t.bytes));
  }
};

struct DrawResources {
  Mapped geometry, constants;
  DescriptorSet set;
};

struct Context {
  UniqueInstance instance;
  PhysicalDevice physical;
  UniqueDevice device;
  Queue queue;
  UniqueCommandPool pool;
  CommandBuffer cmd;
  UniqueRenderPass pass;
  UniqueDescriptorSetLayout bindings;
  UniqueDescriptorPool descriptors;
  UniquePipelineLayout layout;
  // Each outstanding draw owns its descriptor set and upload ranges.
  // Wait once for a batch, before reusing them or replacing the targets.
  static constexpr uint32_t kBatch = 64;
  DrawResources draws[kBatch];
  uint32_t pending = 0;
  bool recording = false, drawing = false;
  std::unordered_multimap<uint32_t, CachedTexture> textures;
  size_t cached = 0;
  Pixels target[2];
  UniqueFramebuffer framebuffer;
  Extent2D extent;
  Mapped stage;
  std::unordered_map<std::string, UniqueShaderModule> shaders;
  std::unordered_map<std::string, UniquePipeline> pipelines;

  Context() {
    instance = createInstanceUnique({});
    uint32_t family = 0;
    for (auto candidate : instance->enumeratePhysicalDevices()) {
      if (!(candidate.getFormatProperties(depth).optimalTilingFeatures &
            FormatFeatureFlagBits::eDepthStencilAttachment)) continue;
      auto properties = candidate.getQueueFamilyProperties();
      for (family = 0; family < properties.size(); ++family)
        if (properties[family].queueFlags & QueueFlagBits::eGraphics) break;
      if (family < properties.size()) {
        physical = candidate;
        break;
      }
    }
    if (!physical) throw std::runtime_error("no Vulkan graphics queue with D24S8");
    float priority = 1;
    DeviceQueueCreateInfo q({}, family, 1, &priority);
    device = physical.createDeviceUnique(DeviceCreateInfo({}, q));
    queue = device->getQueue(family, 0);
    pool = device->createCommandPoolUnique({CommandPoolCreateFlagBits::eResetCommandBuffer, family});
    cmd = device->allocateCommandBuffers({*pool, CommandBufferLevel::ePrimary, 1})[0];

    AttachmentDescription attachments[2];
    for (int i = 0; i < 2; ++i)
      attachments[i] = AttachmentDescription({}, i ? depth : colour, sample, AttachmentLoadOp::eLoad,
          AttachmentStoreOp::eStore, AttachmentLoadOp::eDontCare, AttachmentStoreOp::eDontCare, general, general);
    AttachmentReference c(0, general), dep(1, general);
    SubpassDescription sub({}, PipelineBindPoint::eGraphics, 0, nullptr, 1, &c, nullptr, &dep);
    pass = device->createRenderPassUnique(RenderPassCreateInfo({}, attachments, sub));
    DescriptorSetLayoutBinding b[] = {{0, texture, 1, fragment}, {1, texture, 1, fragment},
        {2, texture, 1, fragment}, {3, uniform, 1, vertex | fragment}};
    bindings = device->createDescriptorSetLayoutUnique(DescriptorSetLayoutCreateInfo({}, b));
    layout = device->createPipelineLayoutUnique(PipelineLayoutCreateInfo({}, *bindings));
    DescriptorPoolSize sizes[] = {{texture, 3 * kBatch}, {uniform, kBatch}};
    descriptors = device->createDescriptorPoolUnique(DescriptorPoolCreateInfo({}, kBatch, sizes));
    for (auto& draw : draws)
      draw.set = device->allocateDescriptorSets(DescriptorSetAllocateInfo(*descriptors, *bindings))[0];
  }

  UniqueDeviceMemory allocate(MemoryRequirements req, MemoryPropertyFlags flags) {
    auto props = physical.getMemoryProperties();
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
      if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags)
        return device->allocateMemoryUnique({req.size, i});
    throw std::runtime_error("no suitable Vulkan memory type");
  }

  void buffer(Mapped& out, size_t bytes, BufferUsageFlags usage) {
    if (out.size >= bytes) return;
    out.buffer = device->createBufferUnique({{}, bytes, usage});
    out.memory = allocate(device->getBufferMemoryRequirements(*out.buffer),
                          MemoryPropertyFlagBits::eHostVisible | MemoryPropertyFlagBits::eHostCoherent);
    device->bindBufferMemory(*out.buffer, *out.memory, 0);
    out.data = static_cast<uint8_t*>(device->mapMemory(*out.memory, 0, bytes));
    out.size = bytes;
  }

  void image(Pixels& out, uint32_t w, uint32_t h, uint32_t levels, ImageUsageFlags usage,
             ImageAspectFlags aspect) {
    auto format = aspect == rgb ? colour : depth;
    out.view.reset();
    out.image = device->createImageUnique({{}, ImageType::e2D, format, {w, h, 1}, levels, 1, sample,
          ImageTiling::eOptimal, usage | ImageUsage::eTransferDst | ImageUsage::eTransferSrc});
    out.memory = allocate(device->getImageMemoryRequirements(*out.image), {});
    device->bindImageMemory(*out.image, *out.memory, 0);
    ImageSubresourceRange range(aspect, 0, levels, 0, 1);
    out.view = device->createImageViewUnique({{}, *out.image, ImageViewType::e2D, format, {}, range});
    ImageMemoryBarrier transition({}, access, ImageLayout::eUndefined, general, VK_QUEUE_FAMILY_IGNORED,
                                  VK_QUEUE_FAMILY_IGNORED, *out.image, range);
    cmd.pipelineBarrier(PipelineStageFlagBits::eTopOfPipe, all, {}, {}, {}, transition);
  }

  void resize(uint32_t w, uint32_t h) {
    if (extent == Extent2D(w, h)) return;
    framebuffer.reset();
    image(target[0], w, h, 1, ImageUsage::eColorAttachment, rgb);
    image(target[1], w, h, 1, ImageUsage::eDepthStencilAttachment, ds);
    buffer(stage, size_t(w) * h * 8, Usage::eTransferSrc | Usage::eTransferDst);
    ImageView views[]{*target[0].view, *target[1].view};
    framebuffer = device->createFramebufferUnique(FramebufferCreateInfo({}, *pass, views, w, h, 1));
    extent = Extent2D(w, h);
  }

  void begin() {
    if (!recording) cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
    recording = true;
  }
  DrawResources& current() { return draws[pending]; }
  void prepare(bool reload) {
    // The limit bounds retained memory. Clear only when no command can
    // reference any descriptor, view or upload from the previous batch.
    const bool clear = textures.size() >= 256 || cached >= 64 * 1024 * 1024;
    if (pending && (pending == kBatch || reload || clear)) submit();
    if (clear) {
      textures.clear();
      cached = 0;
    }
    begin();
  }
  void barrier() { cmd.pipelineBarrier(all, all, {}, MemoryBarrier(writes, access), {}, {}); }
  void end_pass() {
    if (drawing) cmd.endRenderPass();
    drawing = false;
  }
  void start_pass() {
    if (drawing) return;
    drawing = true;
    barrier();
    cmd.beginRenderPass({*pass, *framebuffer, {{0, 0}, extent}}, SubpassContents::eInline);
  }
  void submit() {
    end_pass();
    cmd.end();
    queue.submit(SubmitInfo({}, {}, cmd));
    queue.waitIdle();
    pending = 0;
    recording = false;
  }
  void copy(bool read, int i) {
    size_t offset = size_t(i) * extent.width * extent.height * 4;
    BufferImageCopy region(offset, 0, 0, {i ? z : rgb, 0, 0, 1}, {}, {extent.width, extent.height, 1});
    if (read) cmd.copyImageToBuffer(*target[i].image, general, *stage.buffer, region);
    else cmd.copyBufferToImage(*stage.buffer, *target[i].image, general, region);
  }
};
}  // namespace

bool clear(uint32_t w, uint32_t h, const uint8_t rgba[4], const uint8_t top[4],
           uint8_t* image, const char** why) try {
  Context context;
  auto props = context.physical.getProperties();
  printf("pica-replay: Vulkan device %s\n", props.deviceName.data());
  context.begin();
  context.resize(w, h);
  context.start_pass();
  for (int row = 0; row < 2; ++row) {
    ClearAttachment c(rgb, 0);
    for (int i = 0; i < 4; ++i) c.clearValue.color.float32[i] = (row ? top : rgba)[i] / 255.f;
    context.cmd.clearAttachments(c, ClearRect({{0, 0}, {w, row ? 1u : h}}, 0, 1));
  }
  context.end_pass();
  context.barrier();
  context.copy(true, 0);
  context.submit();
  memcpy(image, context.stage.data, size_t(w) * h * 4);
  return true;
} catch (const std::exception& e) {
  static thread_local char reason[512];
  snprintf(reason, sizeof reason, "Vulkan: %s", e.what());
  *why = reason;
  return false;
}
}  // namespace reference

namespace reference {
// Unlinked temporary files let parallel replays compile independently. Use
// the configured executable directly, with no shell or game-provided paths.
std::vector<uint32_t> compile(const std::string& source, bool vert) {
  const char* stage = vert ? "vert" : "frag";
  const char* args[] = {GLSLANG_VALIDATOR, "--quiet", "-V", "--stdin", "-S", stage,
                        "-o", "/proc/self/fd/3", nullptr};
  cache::Entry entry(args, source);
  if (auto words = entry.read(); !words.empty()) return words;
  using File = std::unique_ptr<FILE, int (*)(FILE*)>;
  File in(tmpfile(), fclose), out(tmpfile(), fclose);
  if (!in || !out || fwrite(source.data(), 1, source.size(), in.get()) != source.size() ||
      fseek(in.get(), 0, SEEK_SET)) throw std::runtime_error("shader temporary file");
  pid_t child = fork();
  if (!child) {
    if (dup2(fileno(in.get()), STDIN_FILENO) < 0 || dup2(fileno(out.get()), 3) < 0) _exit(126);
    execv(args[0], const_cast<char* const*>(args));
    _exit(127);
  }
  int status;
  pid_t done;
  if (child < 0) throw std::runtime_error("cannot start glslangValidator");
  do done = waitpid(child, &status, 0); while (done < 0 && errno == EINTR);
  if (done != child || status || fseek(out.get(), 0, SEEK_END))
    throw std::runtime_error(std::string("glslangValidator failed for ") + stage);
  long bytes = ftell(out.get());
  if (bytes <= 0 || bytes % 4) throw std::runtime_error("bad SPIR-V size");
  rewind(out.get());
  std::vector<uint32_t> words(bytes / 4);
  if (fread(words.data(), 1, bytes, out.get()) != size_t(bytes)) throw std::runtime_error("read SPIR-V");
  entry.write(words);
  return words;
}

namespace {
uint64_t hash_text(std::string_view text) {
  uint64_t hash = 0xcbf29ce484222325ULL;
  for (uint8_t c : text) hash = (hash ^ c) * 0x100000001b3ULL;
  return hash;
}

ShaderModule shader(Context& ctx, const std::string& text, bool vert) {
  auto& module = ctx.shaders[text];
  if (module) return *module;
  profile::Scope scope(profile::kShader);
  auto t = profile::now_ns();
  const char* stage = vert ? "vert" : "frag";
  std::string source = play_glsl(text.c_str(), vert);
  auto words = compile(source, vert);
  module = ctx.device->createShaderModuleUnique(ShaderModuleCreateInfo({}, words));
  if (link_log) link_log(stage, hash_text(text), hash_text(source), (profile::now_ns() - t) / 1e6);
  return *module;
}

struct Vertex {
  float input[16][4];
};

Pipeline program(Context& ctx, const pica::Draw& d, const pica::Fragment& f, uint32_t inputs,
                 const std::string& vs, const std::string& fs) {
  PipelineShaderStageCreateInfo stages[] = {
    {{}, vertex, shader(ctx, vs, true), "main"}, {{}, fragment, shader(ctx, fs, false), "main"}};
  uint8_t mask = 0;
  for (int i = 0; i < 4; ++i) if (d.colour_write[i]) mask |= 1u << i;
  uint8_t state[] = {uint8_t(d.primitive), d.cull, d.depth_test, d.depth_func, d.depth_write, mask,
      f.blend, f.src[0], f.dst[0], f.eq[0], f.src[1], f.dst[1], f.eq[1]};
  std::string key(reinterpret_cast<const char*>(state), sizeof state);
  for (const auto& stage : stages) key.append(reinterpret_cast<const char*>(&stage.module), sizeof stage.module);
  auto& pipeline = ctx.pipelines[key];
  if (pipeline) return *pipeline;

  VertexInputBindingDescription binding(0, sizeof(Vertex));
  std::vector<VertexInputAttributeDescription> attrs;
  for (unsigned i = 0; i < 16; ++i)
    if (inputs & (1u << i)) attrs.emplace_back(i, 0, Format::eR32G32B32A32Sfloat, i * 16);
  PipelineVertexInputStateCreateInfo vi({}, binding, attrs);
  auto topology = d.primitive == pica::Primitive::kTriangles ?
      PrimitiveTopology::eTriangleList : PrimitiveTopology::eTriangleStrip;
  PipelineInputAssemblyStateCreateInfo ia({}, topology);
  PipelineViewportStateCreateInfo vp({}, 1, nullptr, 1, nullptr);
  // PICA window row zero becomes the final tiled row on readback.
  auto cull = d.cull == 1 ? CullModeFlagBits::eFront :
              d.cull == 2 ? CullModeFlagBits::eBack : CullModeFlagBits::eNone;
  PipelineRasterizationStateCreateInfo raster({}, false, false, PolygonMode::eFill, cull,
                                             FrontFace::eClockwise, false, 0, 0, 0, 1);
  PipelineMultisampleStateCreateInfo ms({}, sample);
  constexpr CompareOp compares[] = {CompareOp::eNever, CompareOp::eAlways, CompareOp::eEqual,
      CompareOp::eNotEqual, CompareOp::eLess, CompareOp::eLessOrEqual, CompareOp::eGreater,
      CompareOp::eGreaterOrEqual};
  PipelineDepthStencilStateCreateInfo depth_test({}, true, d.depth_write,
                                           d.depth_test ? compares[d.depth_func] : CompareOp::eAlways);
  // The supported PICA factor and operator values have the Vulkan enumeration order.
  PipelineColorBlendAttachmentState blend(f.blend, BlendFactor(f.src[0]), BlendFactor(f.dst[0]),
      BlendOp(f.eq[0]), BlendFactor(f.src[1]), BlendFactor(f.dst[1]), BlendOp(f.eq[1]),
      ColorComponentFlags(mask));
  PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy, blend);
  DynamicState dyn[] = {DynamicState::eViewport, DynamicState::eScissor, DynamicState::eBlendConstants};
  PipelineDynamicStateCreateInfo dynamic({}, dyn);
  GraphicsPipelineCreateInfo ci({}, stages, &vi, &ia, nullptr, &vp, &raster, &ms, &depth_test, &cb,
                                &dynamic, *ctx.layout, *ctx.pass);
  pipeline = ctx.device->createGraphicsPipelineUnique({}, ci).value;
  return *pipeline;
}

SamplerAddressMode wrap(uint8_t mode) {
  if (mode == pica::kWrapRepeat) return SamplerAddressMode::eRepeat;
  if (mode == pica::kWrapMirror) return SamplerAddressMode::eMirroredRepeat;
  return SamplerAddressMode::eClampToEdge;
}

struct TextureSource {
  pica::TexUnit unit{};
  const uint8_t* src{};
  CachedTexture* held = nullptr;
  std::vector<uint8_t> bytes;
  bool decode(Context& ctx) {
    auto range = ctx.textures.equal_range(unit.addr);
    for (auto it = range.first; it != range.second; ++it)
      if (it->second.matches(unit, src)) {
        held = &it->second;
        return true;
      }
    profile::Scope scope(profile::kTexUpload);
    size_t pos = 0;
    for (uint32_t l = 0; l < unit.levels; ++l) {
      auto w = unit.width >> l, h = unit.height >> l;
      size_t offset = bytes.size();
      bytes.resize(offset + w * h * 4);
      if (pica::texture_decode(unit.format, w, h, src + pos, unit.bytes - pos,
                               bytes.data() + offset, true) != pica::TexResult::kOk) return false;
      pos += pica::texture_bytes(unit.format, w, h);
    }
    return true;
  }
  void load(Context& ctx) {
    ctx.end_pass();
    held = &ctx.textures.emplace(unit.addr, CachedTexture{})->second;
    held->unit = unit;
    if (src) held->source.assign(src, src + unit.bytes);
    ctx.cached += unit.bytes + bytes.size() * 2;
    auto& t = held->pixels;
    auto& b = held->upload;
    const uint32_t w = src ? unit.width : 1, h = src ? unit.height : 1, levels = src ? unit.levels : 1;
    ctx.image(t, w, h, levels, ImageUsage::eSampled, rgb);
    ctx.buffer(b, src ? bytes.size() : 4, Usage::eTransferSrc);
    if (src) memcpy(b.data, bytes.data(), bytes.size());
    else memset(b.data, 0, 4);
    size_t pos = 0;
    for (uint32_t l = 0; l < levels; ++l) {
      BufferImageCopy region(pos, 0, 0, {rgb, l, 0, 1}, {}, {w >> l, h >> l, 1});
      ctx.cmd.copyBufferToImage(*b.buffer, *t.image, general, region);
      pos += (w >> l) * (h >> l) * 4;
    }
    auto filter = [](bool linear) { return linear ? Filter::eLinear : Filter::eNearest; };
    t.sampler = ctx.device->createSamplerUnique({{}, filter(unit.mag_linear), filter(unit.min_linear),
        unit.mip_linear ? SamplerMipmapMode::eLinear : SamplerMipmapMode::eNearest,
        wrap(unit.wrap_s), wrap(unit.wrap_t), SamplerAddressMode::eClampToEdge,
        0, false, 1, false, CompareOp::eAlways, float(unit.min_level), float(levels - 1)});
  }
  void bind(Context& ctx, uint32_t n) {
    if (!held) load(ctx);
    auto& t = held->pixels;
    DescriptorImageInfo image(*t.sampler, *t.view, general);
    ctx.device->updateDescriptorSets(WriteDescriptorSet(ctx.current().set, n, 0, texture, image), {});
  }
};
}  // namespace
}  // namespace reference

namespace reference {
// Keep the full samples across target changes and FBINFO swaps. The tiled
// guest copy and the linear RGB8 transfer still have their original sizes.
struct Surface {
  uint32_t addr, bytes, width, height;
  enum Kind { Colour, Depth, Screen, Crop } kind;
  std::shared_ptr<std::vector<uint8_t>> pixels;
};

struct Renderer {
  pipeline::Pipeline& owner;
  uint8_t* vram;
  const uint8_t* linear;
  std::unique_ptr<Context> context;
  hud::Classifier hud;
  pica::Framebuffer fb{};
  bool bound = false, read_conflict = false;
  unsigned dirty = 0, flushed = 0;
  char error[512] = {};
  int native = 0;
  std::vector<Surface> surfaces;

  Extent2D extent(uint32_t w, uint32_t h) const {
    if (!native || (w != 240 && w != 480) || (h != 320 && h != 400)) return {w, h};
    if (h == 320) return {480, 640};
    return native == 1 ? Extent2D(384, 640) : Extent2D(480, 800);
  }

  void discard(uint32_t addr, uint32_t bytes) {
    surfaces.erase(std::remove_if(surfaces.begin(), surfaces.end(), [&](const Surface& s) {
      return addr < s.addr + s.bytes && s.addr < addr + bytes;
    }), surfaces.end());
  }

  Renderer(pipeline::Pipeline& pipeline, uint8_t* video, const uint8_t* heap)
      : owner(pipeline), vram(video), linear(heap) {
    const char* mode = getenv("PICA_REPLAY_NATIVE");
    if (mode && (!strcmp(mode, "1") || !strcmp(mode, "2"))) native = mode[0] - '0';
  }

  const uint8_t* at(uint64_t a, uint64_t n) {
    if (a > UINT32_MAX || n > UINT32_MAX) return nullptr;
    read_conflict = !owner.sync(uint32_t(a), uint32_t(n), false);
    if (read_conflict) return nullptr;
    if (a >= pica::kVramPhysical && a + n <= pica::kVramPhysical + pica::kVramBytes)
      return vram + (a - pica::kVramPhysical);
    if (linear && a >= targets::kFcramPhysical && a + n <= targets::kFcramPhysical + targets::kFcramBytes)
      return linear + (a - targets::kFcramPhysical);
    return nullptr;
  }
  unsigned hit(uint64_t addr, uint64_t bytes) const {
    if (!bound) return 0;
    auto overlaps = [&](uint32_t a) {
      return addr < a + uint64_t(fb.width) * fb.height * 4 && a < addr + bytes;
    };
    return unsigned(overlaps(fb.colour_addr)) | (unsigned(overlaps(fb.depth_addr)) << 1);
  }
  uint32_t moved(const pica::Framebuffer& f) const {
    if (f.colour_addr != fb.colour_addr) return 0x11d;
    if (f.depth_addr != fb.depth_addr) return 0x11c;
    if (f.width != fb.width || f.height != fb.height) return 0x11e;
    return pica::kNumRegs;
  }
  // Sample pixel centres in either direction. The attachment's rows run
  // opposite to memory rows, as in the direct 1x path.
  void scaled_tile(int i, bool store, uint8_t* tiled, uint8_t* pixels) {
    const uint32_t w = context->extent.width, h = context->extent.height;
    if (!store) {
      for (const auto& s : surfaces)
        if (s.addr == (i ? fb.depth_addr : fb.colour_addr) && s.kind == (i ? Surface::Depth : Surface::Colour)
            && s.width == fb.width && s.height == fb.height) {
          memcpy(pixels, s.pixels->data(), w * h * 4);
          return;
        }
    }
    const uint32_t width = store ? fb.width : w, height = store ? fb.height : h;
    for (uint32_t y = 0; y < height; ++y) {
      uint32_t sy = (2 * y + 1) * (store ? h : fb.height) / (2 * height);
      for (uint32_t x = 0; x < width; ++x) {
        uint32_t sx = (2 * x + 1) * (store ? w : fb.width) / (2 * width);
        auto* p = tiled + 4 * pica::tiled_index(store ? x : sx, fb.height - 1 - (store ? y : sy), fb.width);
        auto* q = pixels + 4 * (store ? sy * w + sx : y * w + x);
        uint32_t word;
        memcpy(&word, store ? q : p, 4);
        if (!i) word = __builtin_bswap32(word);
        memcpy(store ? p : q, &word, store && i ? 3 : 4);
      }
    }
  }

  // PICA RGBA8 is byte-reversed. D24 occupies the low 24 bits. Stencil
  // writes are rejected by fragment_ops so leave its byte untouched.
  void tile(int i, bool store) {
    auto* tiled = vram + ((i ? fb.depth_addr : fb.colour_addr) - pica::kVramPhysical);
    const auto e = context->extent;
    auto* pixels = context->stage.data + size_t(i) * e.width * e.height * 4;
    if (e != Extent2D(fb.width, fb.height)) return scaled_tile(i, store, tiled, pixels);
    // Each run of eight pixels uses the same offsets in its 8x8 tile.
    constexpr uint8_t offsets[] = {0, 1, 4, 5, 16, 17, 20, 21};
    for (uint32_t y = 0; y < fb.height; ++y) {
      auto* line = pixels + 4 * y * fb.width;
      auto* row = tiled + 4 * pica::tiled_index(0, fb.height - 1 - y, fb.width);
      for (uint32_t x = 0; x < fb.width; x += 8)
        for (int j = 0; j < 8; ++j) {
          auto* p = row + 32 * x + 4 * offsets[j];
          auto* q = line + 4 * (x + j);
          uint32_t word;
          memcpy(&word, store ? q : p, 4);
          if (!i) word = __builtin_bswap32(word);
          if (store && i) word = (word & 0x00ffffff) | uint32_t(p[3]) << 24;
          memcpy(store ? p : q, &word, 4);
        }
    }
  }

  void readback() {
    profile::Scope scope(profile::kFlush);
    auto& ctx = *context;
    ctx.begin();
    ctx.end_pass();
    ctx.barrier();
    for (int i = 0; i < 2; ++i) if (dirty >> i & 1) ctx.copy(true, i);
    ctx.submit();
    if (native) {
      const auto e = ctx.extent;
      const uint32_t bytes = fb.width * fb.height * 4;
      for (int i = 0; i < 2; ++i) {
        if (!(dirty >> i & 1)) continue;
        uint32_t addr = i ? fb.depth_addr : fb.colour_addr;
        discard(addr, bytes);
        if (e == Extent2D(fb.width, fb.height)) continue;
        const size_t size = e.width * e.height * 4;
        auto* data = ctx.stage.data + i * size;
        surfaces.push_back({addr, bytes, fb.width, fb.height, i ? Surface::Depth : Surface::Colour,
                            std::make_shared<std::vector<uint8_t>>(data, data + size)});
      }
    }
    flushed |= dirty;
    dirty = 0;
  }

  // A flush makes the attachment available, but a second draw into the
  // same buffer before a reader leaves the final contents unspecified.
  // Keep the staging bytes separate until the first reader (or save/end).
  void commit(unsigned mask) {
    for (int i = 0; i < 2; ++i)
      if ((mask & flushed & ~dirty) >> i & 1) tile(i, true);
    flushed &= ~(mask & ~dirty);
  }

  void load(const pica::Framebuffer& f) {
    const bool reload = !bound || moved(f) != pica::kNumRegs;
    if (reload) commit(3);
    fb = f;
    if (!reload) return;
    profile::Scope scope(profile::kLoad);
    auto& ctx = *context;
    const auto e = extent(f.width, f.height);
    ctx.resize(e.width, e.height);
    ctx.barrier();
    for (int i = 0; i < 2; ++i) {
      tile(i, false);
      ctx.copy(false, i);
    }
    bound = true;
    flushed = 0;
  }

  // Expand fixed and packed attributes to the 16 shader input registers.
  // Indices stay 16 bit and are rebased to the first used vertex.
  bool mesh(const pica::Draw& d, hud::Vertices& m, std::vector<Vertex>& vertices, uint32_t* stop) {
    profile::Scope scope(profile::kDrawArrays);
    *stop = 0x227;
    m.indices = at(d.index_addr, uint64_t(d.count) * 2);
    if (!m.indices) return false;
    m.count = d.count;
    m.lo = 65535;
    for (uint32_t i = 0; i < d.count; ++i) {
      uint16_t x;
      memcpy(&x, m.indices + i * 2, 2);
      m.lo = std::min(m.lo, unsigned(x));
      m.hi = std::max(m.hi, unsigned(x));
    }
    if (!d.count) m.lo = 0;
    vertices.resize(m.hi - m.lo + 1);
    for (uint32_t i = 0; i < d.attributes; ++i) {
      const auto& a = d.attr[i];
      if (a.fixed) {
        for (auto& v : vertices) memcpy(v.input[a.reg], a.value, 16);
        continue;
      }
      const auto& b = d.buffer[a.buffer];
      *stop = 0x203 + a.buffer * 3;
      const uint32_t bytes = a.type == 3 ? 4 : a.type == 2 ? 2 : 1;
      const uint32_t len = (m.hi - m.lo) * b.stride + a.offset + bytes * a.size;
      m.bytes[a.buffer] = std::max(m.bytes[a.buffer], len);
      auto* base = at(uint64_t(b.addr) + m.lo * b.stride, m.bytes[a.buffer]);
      if (!base) return false;
      m.array[a.buffer] = base;
      for (size_t j = 0; j < vertices.size(); ++j) {
        auto* p = base + j * b.stride + a.offset;
        auto* values = vertices[j].input[a.reg];
        values[3] = 1;
        for (unsigned k = 0; k < a.size; ++k) {
          if (a.type == 0) values[k] = int8_t(p[k]);
          else if (a.type == 1) values[k] = p[k];
          else if (a.type == 2) {
            int16_t n;
            memcpy(&n, p + 2 * k, 2);
            values[k] = n;
          } else memcpy(values + k, p + 4 * k, 4);
        }
      }
    }
    return true;
  }

  // std140 DrawData layout from play-glsl.h.
  void pack(const pica::Gpu& gpu, const pica::Draw& d, const pica::VshConfig& v,
            const pica::Combiner& c, const pica::Fragment& f, const pica::Fog& fog,
            const TextureSource tex[3], const hud::Vertices& m) {
    auto& ctx = *context;
    ctx.buffer(ctx.current().constants, 272 * 16, Usage::eUniformBuffer);
    auto* u = ctx.current().constants.data;
    memset(u, 0, 272 * 16);
    memcpy(u, v.c, sizeof v.c);
    memcpy(u + 96 * 16, c.constant, sizeof c.constant);
    if (fog.on) {
      memcpy(u + 102 * 16, fog.lut, sizeof fog.lut);
      float col[] = {fog.colour[0], fog.colour[1], fog.colour[2], fog.flip ? 1.f : 0.f};
      memcpy(u + 166 * 16, col, sizeof col);
    }
    for (int i = 0; i < 3; ++i) memcpy(u + (167 + i) * 16, &tex[i].unit.bias, 4);
    float range[] = {d.depth_scale, d.depth_offset}, squash[2]{}, ref = f.alpha_ref;
    if ((pipeline::levers & pipeline::kLeverHud) && hud::top_2d(fb.width, fb.height, v))
      hud::squash_of(hud.classify(gpu, v, d, m), squash);
    memcpy(u + 170 * 16, range, 8);
    memcpy(u + 171 * 16, squash, 8);
    memcpy(u + 172 * 16, &v.bools, 4);
    memcpy(u + 173 * 16, &ref, 4);
    memcpy(u + 174 * 16, c.buffer_colour, sizeof c.buffer_colour);
    if (c.lit) {
      memcpy(u + 175 * 16, c.lit_primary, sizeof c.lit_primary);
      memcpy(u + 176 * 16, c.lit_light, sizeof c.lit_light);
      memcpy(u + 192 * 16, c.lit_spec, sizeof c.lit_spec);
      memcpy(u + 208 * 16, c.lit_lut, sizeof c.lit_lut);
    }
    DescriptorBufferInfo desc(*ctx.current().constants.buffer, 0, ctx.current().constants.size);
    ctx.device->updateDescriptorSets(WriteDescriptorSet(ctx.current().set, 3, 0, 1, uniform, nullptr, &desc), {});
  }

  bool draw(const pica::Gpu& gpu, const pica::Draw& d, uint32_t* stop, char* reason, size_t size) {
    profile::Scope scope(profile::kDraw);
    hud::Vertices m{};
    std::vector<Vertex> vertices;
    if (!mesh(d, m, vertices, stop)) return false;
    pica::Framebuffer fbo;
    *stop = pica::framebuffer(gpu, &fbo);
    if (*stop != pica::kNumRegs) return false;
    if (dirty && (*stop = moved(fbo)) != pica::kNumRegs) return false;
    pica::VshConfig v;
    pica::Combiner c;
    pica::Fragment f;
    pica::Fog fog;
    *stop = pica::vsh_config(gpu, &v);
    if (*stop != pica::kNumRegs) return false;
    char* source = nullptr;
    uint32_t inputs, fed = 0;
    *stop = pica::vsh_glsl(gpu, v, &source, &inputs);
    if (*stop != pica::kNumRegs) return false;
    std::unique_ptr<char, decltype(&free)> vs(source, free);
    for (uint32_t i = 0; i < d.attributes; ++i) fed |= 1u << d.attr[i].reg;
    *stop = 0x2bb;
    if (inputs & ~fed) return false;
    *stop = pica::combiner_config(gpu, &c);
    if (*stop != pica::kNumRegs) {
      if (c.stop_why) {
        pica::Status status;
        status.stop = pica::Stop::kRegister;
        status.id = *stop;
        char line[128];
        pica::format_stop(status, line, sizeof line);
        if (auto* p = strstr(line, " frame ")) *p = 0;
        snprintf(reason, size, "%s %s", line + strlen("pica: STOP "), c.stop_why);
      }
      return false;
    }
    *stop = 0x050;
    if (c.lit && c.lit_light[1][3] && !pica::combiner_lit_mapped(c, v)) return false;
    *stop = pica::fragment_ops(gpu);
    if (*stop != pica::kNumRegs) return false;
    *stop = pica::fragment_config(gpu, &f);
    if (*stop != pica::kNumRegs) return false;
    if (!f.alpha_func || !d.count) return true;
    *stop = pica::lighting_off_shown(c, f);
    if (*stop != pica::kNumRegs) return false;
    if (c.unknown_rgb || c.unknown_alpha) {
      *stop = c.unknown_reg;
      return false;
    }
    *stop = pica::fog_config(gpu, &fog);
    if (*stop != pica::kNumRegs) return false;
    c.fog = fog.on;
    const unsigned units = c.sources >> pica::kSrcTexture0 & 7;
    if (!context) context = std::make_unique<Context>();
    auto& ctx = *context;
    ctx.prepare(!bound || moved(fbo) != pica::kNumRegs);
    TextureSource tex[3];
    for (unsigned n = 0; n < 3; ++n) {
      if (!(units >> n & 1)) {
        tex[n].decode(ctx);
        continue;
      }
      auto& t = tex[n].unit;
      *stop = pica::texunit_config(gpu, n, &t);
      if (*stop != pica::kNumRegs) return false;
      uint8_t uv[2];
      *stop = 0x050;
      if (!pica::texunit_coords(v, n, uv)) return false;
      *stop = pica::texunit_reg(n, 4);
      tex[n].src = at(t.addr, t.bytes);
      if (!tex[n].src || !tex[n].decode(ctx)) return false;
    }
    char text[4096];
    *stop = 0x050;
    if (units && !pica::texunit_glsl(c, v, units, text, sizeof text)) return false;
    const pipeline::DepthRange range(d);
    *stop = pica::combiner_glsl(c, v, units ? text : nullptr, &source, f.alpha_func,
                                pica::kCountNone, range.fragment);
    if (*stop != pica::kNumRegs) return false;
    std::unique_ptr<char, decltype(&free)> fs(source, free);
    // Zero denotes the plain, non-instanced program in shader-usage.py.
    if (pair_log) pair_log(hash_text(vs.get()), 0, hash_text(fs.get()));
    profile::Scope submit(profile::kDrawVk);
    auto pipeline = program(ctx, d, f, inputs, vs.get(), fs.get());
    load(fbo);
    pack(gpu, d, v, c, f, fog, tex, m);
    for (int i = 0; i < 3; ++i) tex[i].bind(ctx, i);
    size_t bytes = vertices.size() * sizeof(Vertex);
    ctx.buffer(ctx.current().geometry, bytes + 2 * d.count, Usage::eVertexBuffer | Usage::eIndexBuffer);
    memcpy(ctx.current().geometry.data, vertices.data(), bytes);
    memcpy(ctx.current().geometry.data + bytes, m.indices, d.count * 2);
    auto cmd = ctx.cmd;
    ctx.start_pass();
    cmd.bindPipeline(PipelineBindPoint::eGraphics, pipeline);
    cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *ctx.layout, 0, ctx.current().set, {});
    cmd.bindVertexBuffers(0, *ctx.current().geometry.buffer, DeviceSize(0));
    cmd.bindIndexBuffer(*ctx.current().geometry.buffer, bytes, IndexType::eUint16);
    Viewport vp(d.viewport_x, d.viewport_y, d.viewport_w, d.viewport_h,
                range.min, range.max);
    if (ctx.extent != Extent2D(fb.width, fb.height)) {
      // As in the player, round both endpoints so adjacent viewports meet.
      auto scale = [](int v, int n, int d) { return (v * n + (v < 0 ? -d : d) / 2) / d; };
      vp.x = scale(d.viewport_x, ctx.extent.width, fb.width);
      vp.y = scale(d.viewport_y, ctx.extent.height, fb.height);
      vp.width = scale(d.viewport_x + int(d.viewport_w), ctx.extent.width, fb.width) - vp.x;
      vp.height = scale(d.viewport_y + int(d.viewport_h), ctx.extent.height, fb.height) - vp.y;
    }
    cmd.setViewport(0, vp);
    cmd.setScissor(0, Rect2D({0, 0}, ctx.extent));
    cmd.setBlendConstants(f.colour);
    cmd.drawIndexed(d.count, 1, 0, -int(m.lo), 0);
    ++ctx.pending;
    if (!fb.colour_write && !fb.depth_write && !fb.stencil_write) ctx.submit();
    dirty |= unsigned(fb.colour_write) | (unsigned(fb.depth_write || fb.stencil_write) << 1);
    return true;
  }
};
}  // namespace reference

namespace pipeline {
Pipeline::Pipeline(uint8_t* vram, const uint8_t* linear)
    : renderer_(new (std::nothrow) reference::Renderer(*this, vram, linear)) {}
Pipeline::~Pipeline() { delete renderer_; }
const char* Pipeline::failure() const {
  if (!renderer_) return "out of memory";
  return renderer_->error[0] ? renderer_->error : nullptr;
}
bool Pipeline::draw(const pica::Gpu& gpu, const pica::Draw& d, uint32_t* stop) {
  forget_stop_case();
  *stop = depth_range_stop(d);
  if (*stop != pica::kNumRegs) return false;
  try {
    if (renderer_) {
      const bool ok = renderer_->draw(gpu, d, stop, stop_, sizeof stop_);
      // A late memory hazard cannot be left out as an unsupported draw.
      if (!ok && renderer_->read_conflict) *stop = 0x111;
      return ok;
    }
  } catch (const std::exception& e) {
    snprintf(renderer_->error, sizeof renderer_->error, "%s", e.what());
  }
  *stop = 0x111;
  return false;
}
bool Pipeline::flush(const pica::Gpu& gpu, uint32_t* stop) {
  forget_stop_case();
  if (!renderer_ || !renderer_->dirty) return true;
  pica::Framebuffer fb;
  *stop = pica::framebuffer(gpu, &fb);
  if (*stop == pica::kNumRegs) *stop = renderer_->moved(fb);
  if (*stop != pica::kNumRegs) return false;
  try {
    renderer_->readback();
    return true;
  } catch (const std::exception& e) {
    snprintf(renderer_->error, sizeof renderer_->error, "%s", e.what());
    *stop = 0x111;
    return false;
  }
}
bool Pipeline::after_flush() const { return renderer_ && (renderer_->dirty & renderer_->flushed); }
bool Pipeline::invalidate(const pica::Gpu&, uint32_t* stop) {
  forget_stop_case();
  if (after_flush()) {
    *stop = 0x110;
    strcpy(stop_, "FRAMEBUFFER_INVALIDATE (0x110) after draws that follow a FLUSH");
    return false;
  }
  if (renderer_ && renderer_->dirty) {
    renderer_->commit(3);
    renderer_->bound = false;
    renderer_->dirty = renderer_->flushed = 0;
  }
  return true;
}
bool Pipeline::sync(uint32_t addr, uint32_t size, bool write) {
  forget_stop_case();
  if (!renderer_) return true;
  auto hit = renderer_->hit(addr, size);
  if (write && hit && renderer_->dirty) return false;
  if (hit & renderer_->dirty & renderer_->flushed) {
    snprintf(stop_, sizeof stop_, "read of 0x%08X+0x%X in render targets drawn into after a FLUSH", addr, size);
    return false;
  }
  renderer_->commit(write && hit ? 3 : hit);
  return true;
}
void Pipeline::display_transfer(const pica::Transfer& t, uint32_t src, uint32_t dst) {
  if (!renderer_ || !renderer_->native) return;
  const bool crop = t.in_w == 480 && t.out_w == 240 && t.flags == 0x1004;
  const uint32_t cols = (t.flags & 0x1000000) ? t.out_w / 2 : t.out_w;
  if (cols != 240) return;
  for (const auto& s : renderer_->surfaces) {
    if (s.kind != reference::Surface::Colour || src != s.addr || s.width != t.in_w || s.height != t.in_h)
      continue;
    // A wide target is already drawn at the panel size. The title's crop
    // uses its first half, the game's 2x1 resolve uses the whole image.
    renderer_->surfaces.push_back({dst, 240 * t.in_h * 3, 240, t.in_h,
        crop ? reference::Surface::Crop : reference::Surface::Screen, s.pixels});
    return;
  }
}
void Pipeline::screen_size(uint32_t& width, uint32_t& height) const {
  if (!renderer_) return;
  auto e = renderer_->extent(height, width);
  width = e.height;
  height = e.width;
}
bool Pipeline::screen(uint32_t addr, uint32_t rows, uint8_t* rgba) const {
  if (!renderer_) return false;
  for (const auto& s : renderer_->surfaces) {
    if (s.addr != addr || s.height != rows || s.kind < reference::Surface::Screen) continue;
    const auto e = renderer_->extent(240, rows);
    for (uint32_t y = 0; y < e.width; ++y) {
      const uint32_t col = (e.width - 1 - y) / (s.kind == reference::Surface::Crop ? 2 : 1);
      for (uint32_t x = 0; x < e.height; ++x) {
        memcpy(rgba, s.pixels->data() + 4 * ((e.height - 1 - x) * e.width + col), 3);
        rgba[3] = 255;
        rgba += 4;
      }
    }
    return true;
  }
  return false;
}
void Pipeline::written(uint32_t addr, uint32_t size) {
  if (renderer_ && renderer_->native) renderer_->discard(addr, size);
  if (renderer_ && renderer_->hit(addr, size)) {
    renderer_->bound = false;
    renderer_->flushed = 0;
  }
}
void Pipeline::finish() {
  if (renderer_) renderer_->commit(3);
}
const char* Pipeline::save_refusal() const {
  if (!renderer_ || !renderer_->dirty) return nullptr;
  return renderer_->dirty & 1 ? "a colour buffer drawn into since the last FRAMEBUFFER_FLUSH is not stored"
                              : "a depth buffer drawn into since the last FRAMEBUFFER_FLUSH is not stored";
}
}  // namespace pipeline
