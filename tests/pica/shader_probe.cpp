// Capture all vertex outputs, including clipped vertices and non-finite values.
// One invocation per input, no rasterization. Binding 3 is the player's DrawData.
#include <vulkan/vulkan.hpp>
#include "play-glsl.h"
#include "reference.h"
#include "shader_probe.h"

namespace {
using namespace vk;
constexpr auto stage = ShaderStageFlagBits::eVertex;
constexpr auto storage = DescriptorType::eStorageBuffer;
constexpr auto constants = DescriptorType::eUniformBuffer;
constexpr size_t maxVertices = 8, uniformBytes = 272 * 16;
struct Buffer {
  UniqueDeviceMemory memory;
  UniqueBuffer buffer;
  uint8_t* data;
};

struct Probe {
  UniqueInstance instance;
  UniqueDevice device;
  Queue queue;
  UniqueCommandPool pool;
  CommandBuffer cmd;
  UniqueRenderPass pass;
  UniqueFramebuffer frame;
  UniqueDescriptorSetLayout bindings;
  UniqueDescriptorPool descriptors;
  UniquePipelineLayout layout;
  DescriptorSet set;
  Buffer input, output, uniforms;
  UniquePipeline pipeline;
  std::string last;

  Probe() {
    instance = createInstanceUnique({});
    PhysicalDevice physical;
    uint32_t family = 0;
    for (auto gpu : instance->enumeratePhysicalDevices()) {
      if (!gpu.getFeatures().vertexPipelineStoresAndAtomics) continue;
      auto props = gpu.getQueueFamilyProperties();
      for (family = 0; family < props.size(); ++family)
        if (props[family].queueFlags & QueueFlagBits::eGraphics) break;
      if (family < props.size()) {
        physical = gpu;
        break;
      }
    }
    if (!physical)
      throw std::runtime_error("no Vulkan graphics queue supporting vertexPipelineStoresAndAtomics");
    float priority = 1;
    DeviceQueueCreateInfo q({}, family, 1, &priority);
    PhysicalDeviceFeatures features;
    features.vertexPipelineStoresAndAtomics = true;
    device = physical.createDeviceUnique(DeviceCreateInfo({}, q).setPEnabledFeatures(&features));
    queue = device->getQueue(family, 0);
    pool = device->createCommandPoolUnique({CommandPoolCreateFlagBits::eResetCommandBuffer, family});
    cmd = device->allocateCommandBuffers({*pool, CommandBufferLevel::ePrimary, 1})[0];
    SubpassDescription sub;
    pass = device->createRenderPassUnique(RenderPassCreateInfo({}, {}, sub));
    frame = device->createFramebufferUnique(FramebufferCreateInfo({}, *pass, {}, 1, 1, 1));
    DescriptorSetLayoutBinding b[] = {{3, constants, 1, stage}, {4, storage, 1, stage}};
    bindings = device->createDescriptorSetLayoutUnique(DescriptorSetLayoutCreateInfo({}, b));
    layout = device->createPipelineLayoutUnique(PipelineLayoutCreateInfo({}, *bindings));
    DescriptorPoolSize sizes[] = {{constants, 1}, {storage, 1}};
    descriptors = device->createDescriptorPoolUnique(DescriptorPoolCreateInfo({}, 1, sizes));
    set = device->allocateDescriptorSets(DescriptorSetAllocateInfo(*descriptors, *bindings))[0];

    auto allocate = [&](Buffer& buf, size_t bytes, BufferUsageFlagBits use) {
      buf.buffer = device->createBufferUnique({{}, bytes, use});
      auto req = device->getBufferMemoryRequirements(*buf.buffer);
      auto props = physical.getMemoryProperties();
      constexpr auto flags = MemoryPropertyFlagBits::eHostVisible | MemoryPropertyFlagBits::eHostCoherent;
      for (unsigned i = 0; i < props.memoryTypeCount; ++i)
        if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) {
          buf.memory = device->allocateMemoryUnique({req.size, i});
          break;
        }
      if (!buf.memory) throw std::runtime_error("no coherent host-visible buffer memory");
      device->bindBufferMemory(*buf.buffer, *buf.memory, 0);
      buf.data = static_cast<uint8_t*>(device->mapMemory(*buf.memory, 0, bytes));
    };
    allocate(input, maxVertices * 16 * 16, BufferUsageFlagBits::eVertexBuffer);
    allocate(output, maxVertices * 8 * 16, BufferUsageFlagBits::eStorageBuffer);
    allocate(uniforms, uniformBytes, BufferUsageFlagBits::eUniformBuffer);
    DescriptorBufferInfo u(*uniforms.buffer, 0, VK_WHOLE_SIZE), o(*output.buffer, 0, VK_WHOLE_SIZE);
    WriteDescriptorSet writes[] = {{set, 3, 0, 1, constants, nullptr, &u},
                                   {set, 4, 0, 1, storage, nullptr, &o}};
    device->updateDescriptorSets(writes, {});
  }

  void select(const std::string& text, uint32_t outputs) {
    if (text == last) return;
    auto src = play_glsl(text.c_str(), true);
    auto main = src.rfind("void main()");
    CHECK(main != std::string::npos);
    src.replace(main, 11, "void translated()");
    src += R"(
layout(std430, binding=4) buffer Result { vec4 result[]; };
void main() {
  translated();
  int base = 8 * gl_VertexIndex;
  result[base + 7] = gl_Position;
  gl_PointSize = 1.0;
)";
    for (uint32_t i = 0; i < outputs; ++i) {
      auto n = std::to_string(i);
      src += "  result[base + " + n + "] = pica_o" + n + ";\n";
    }
    src += "}\n";
    auto words = reference::compile(src, true);
    auto module = device->createShaderModuleUnique(ShaderModuleCreateInfo({}, words));
    PipelineShaderStageCreateInfo vs({}, stage, *module, "main");
    VertexInputBindingDescription binding(0, 16 * 16);
    std::vector<VertexInputAttributeDescription> attrs;
    for (unsigned i = 0; i < 16; ++i)
      attrs.emplace_back(i, 0, Format::eR32G32B32A32Sfloat, i * 16);
    PipelineVertexInputStateCreateInfo vi({}, binding, attrs);
    PipelineInputAssemblyStateCreateInfo ia({}, PrimitiveTopology::ePointList);
    PipelineRasterizationStateCreateInfo raster({}, false, true);
    raster.lineWidth = 1;
    GraphicsPipelineCreateInfo ci({}, vs, &vi, &ia, nullptr, nullptr, &raster, nullptr,
                                  nullptr, nullptr, nullptr, *layout, *pass);
    pipeline = device->createGraphicsPipelineUnique({}, ci).value;
    last = text;
  }

  void run(uint32_t n) {
    cmd.begin(CommandBufferBeginInfo{});
    cmd.beginRenderPass({*pass, *frame, {{0, 0}, {1, 1}}}, SubpassContents::eInline);
    cmd.bindPipeline(PipelineBindPoint::eGraphics, *pipeline);
    cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0, set, {});
    cmd.bindVertexBuffers(0, *input.buffer, DeviceSize(0));
    cmd.draw(n, 1, 0, 0);
    cmd.endRenderPass();
    MemoryBarrier barrier(AccessFlagBits::eShaderWrite, AccessFlagBits::eHostRead);
    cmd.pipelineBarrier(PipelineStageFlagBits::eVertexShader, PipelineStageFlagBits::eHost,
                        {}, barrier, {}, {});
    cmd.end();
    queue.submit(SubmitInfo({}, {}, cmd));
    queue.waitIdle();
  }
};
}  // namespace

void vt::run_vk(const std::string& text, const pica::VshConfig& v, float scale, float offset,
                uint32_t n, const float (*in)[16][4], float (*got)[8][4], const float squash[2]) try {
  static Probe probe;
  CHECK(n && n <= maxVertices);
  probe.select(text, v.outputs);
  memcpy(probe.input.data, in, n * sizeof *in);
  auto* u = probe.uniforms.data;
  memset(u, 0, uniformBytes);
  memcpy(u, v.c, sizeof v.c);
  const float range[] = {scale, offset};
  memcpy(u + 170 * 16, range, 8);
  memcpy(u + 171 * 16, squash, 8);
  memcpy(u + 172 * 16, &v.bools, 4);
  probe.run(n);
  memcpy(got, probe.output.data, n * sizeof *got);
} catch (const std::exception& e) {
  fprintf(stderr, "Vulkan vertex probe: %s\n", e.what());
  exit(1);
}
