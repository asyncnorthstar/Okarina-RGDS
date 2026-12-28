// Final panel pass on the game's graphics queue. The guest address picks
// the source. The display backend independently picks a reusable target.
#include "composition.h"
#include "compose.vert.inc"
#include "compose.frag.inc"

typedef struct {
  Image image;
  VkFramebuffer fb;
  VkCommandBuffer cmd;
  VkFence done;
  VkSemaphore ready, available;
  bool submitted;
} DisplayTarget;

enum { DisplaySlots = 4 };
typedef struct {
  VkExtent2D extent;
#ifdef __ANDROID__
  DisplayTarget *targets;
#else
  DisplayTarget targets[DisplaySlots];
#endif
  int count;
  bool private_capture;
  int acquired;
  Image canvas;
  VkExtent2D canvas_extent;
  VkBuffer upload;
  VkDeviceMemory memory;
  void *pixels;
  uint64_t sequence;
  VkFence uploading;
  VkDescriptorSet overlay;
  VkDescriptorSet source[ScreenSlots][2];
} DisplayPanel;

static struct {
  VkInstance instance;
  VkPhysicalDevice gpu;
  VkFormat format;
  VkCommandPool commands;
  VkRenderPass pass;
  VkPipelineLayout layout;
  VkPipeline game, overlay;
  VkSampler sampler[2];
  VkDescriptorSetLayout bindings;
  VkDescriptorPool pool;
  DisplayPanel panel[2];
} display;

#ifdef __ANDROID__
#define OKARINA_DISPLAY_BACKEND "scanout-android.inc"
#elif !defined(OKARINA_DISPLAY_BACKEND)
#define OKARINA_DISPLAY_BACKEND "scanout-linux.inc"
#endif
#include OKARINA_DISPLAY_BACKEND

static void create_display(void) {
  VkDevice d = live->device;
  VkCommandPoolCreateInfo cp = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
      .queueFamilyIndex = live->family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
  CHECK(vkCreateCommandPool(d, &cp, NULL, &display.commands));

  VkDescriptorSetLayoutBinding binding = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                           VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
  VkDescriptorSetLayoutCreateInfo bindings = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1, .pBindings = &binding};
  CHECK(vkCreateDescriptorSetLayout(d, &bindings, NULL, &display.bindings));
  VkDescriptorPoolSize size = {binding.descriptorType, 2 * (2 * ScreenSlots + 1)};
  VkDescriptorPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .maxSets = size.descriptorCount, .poolSizeCount = 1, .pPoolSizes = &size};
  CHECK(vkCreateDescriptorPool(d, &pool, NULL, &display.pool));
  for (int i = 0; i < 2; ++i) {
    VkSamplerCreateInfo sampler = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = i ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = i ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    CHECK(vkCreateSampler(d, &sampler, NULL, &display.sampler[i]));
  }
  VkPushConstantRange range = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 5 * sizeof(int32_t)};
  VkPipelineLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .setLayoutCount = 1, .pSetLayouts = &display.bindings,
      .pushConstantRangeCount = 1, .pPushConstantRanges = &range};
  CHECK(vkCreatePipelineLayout(d, &layout, NULL, &display.layout));

  VkAttachmentDescription colour = {
      .format = display.format, .samples = VK_SAMPLE_COUNT_1_BIT,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
      .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
      .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference ref = {0, colour.initialLayout};
  VkSubpassDescription sub = {.colorAttachmentCount = 1, .pColorAttachments = &ref};
  VkRenderPassCreateInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
      .attachmentCount = 1, .pAttachments = &colour, .subpassCount = 1, .pSubpasses = &sub};
  CHECK(vkCreateRenderPass(d, &pass, NULL, &display.pass));

  VkPipelineShaderStageCreateInfo stages[] = {
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pName = "main",
       .stage = VK_SHADER_STAGE_VERTEX_BIT,
       .module = make_module(d, compose_vert, sizeof compose_vert)},
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pName = "main",
       .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
       .module = make_module(d, compose_frag, sizeof compose_frag)}};
  VkPipelineVertexInputStateCreateInfo vertices = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo assembly = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
  VkPipelineViewportStateCreateInfo viewport = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .scissorCount = 1};
  VkPipelineRasterizationStateCreateInfo raster = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
  VkPipelineMultisampleStateCreateInfo samples = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
  VkPipelineColorBlendAttachmentState blend = {
      .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
      .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
      .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .colorWriteMask = 15};
  VkPipelineColorBlendStateCreateInfo colours = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      .attachmentCount = 1, .pAttachments = &blend};
  VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
      .dynamicStateCount = 2, .pDynamicStates = states};
  VkGraphicsPipelineCreateInfo pipeline = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
      .stageCount = 2, .pStages = stages, .pVertexInputState = &vertices,
      .pInputAssemblyState = &assembly, .pViewportState = &viewport,
      .pRasterizationState = &raster, .pMultisampleState = &samples,
      .pColorBlendState = &colours, .pDynamicState = &dynamic,
      .layout = display.layout, .renderPass = display.pass};
  CHECK(vkCreateGraphicsPipelines(d, play_cache, 1, &pipeline, NULL, &display.game));
  blend.blendEnable = VK_TRUE;
  CHECK(vkCreateGraphicsPipelines(d, play_cache, 1, &pipeline, NULL, &display.overlay));
  for (int i = 0; i < 2; ++i) vkDestroyShaderModule(d, stages[i].module, NULL);
}

static void display_source(VkDescriptorSet *set, Image image, int linear) {
  if (!*set) {
    VkDescriptorSetAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = display.pool, .descriptorSetCount = 1, .pSetLayouts = &display.bindings};
    CHECK(vkAllocateDescriptorSets(live->device, &alloc, set));
  }
  VkDescriptorImageInfo info = {display.sampler[linear], image.view,
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
      .dstSet = *set, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .pImageInfo = &info};
  vkUpdateDescriptorSets(live->device, 1, &write, 0, NULL);
}

static bool open_panel(int index) {
  DisplayPanel *p = &display.panel[index];
#ifndef __ANDROID__
  p->count = DisplaySlots;
#endif
  if (!open_targets(index, p)) return false;
  if (!display.commands) create_display();
  p->acquired = -1;
  for (int i = 0; i < p->count; ++i) {
    DisplayTarget *t = &p->targets[i];
    VkFramebufferCreateInfo fb = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = display.pass, .attachmentCount = 1, .pAttachments = &t->image.view,
        .width = p->extent.width, .height = p->extent.height, .layers = 1};
    CHECK(vkCreateFramebuffer(live->device, &fb, NULL, &t->fb));
    VkCommandBufferAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = display.commands, .commandBufferCount = 1};
    CHECK(vkAllocateCommandBuffers(live->device, &alloc, &t->cmd));
    VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CHECK(vkCreateFence(live->device, &fence, NULL, &t->done));
  }
  for (int j = 0; j < ScreenSlots; ++j)
    for (int f = 0; f < 2; ++f)
      display_source(&p->source[j][f], screens.output[index][j], f);
  return true;
}

void wait_display(void) {
  if (live) wait_graphics();
}

static void release_canvas(DisplayPanel *p) {
  release_image(live->device, p->canvas);
  vkDestroyBuffer(live->device, p->upload, NULL);
  vkFreeMemory(live->device, p->memory, NULL);
  p->uploading = VK_NULL_HANDLE;
}

void close_display(void) {
  if (!live) return;
  wait_display();
  VkDevice d = live->device;
  vkDestroyCommandPool(d, display.commands, NULL);
  vkDestroyDescriptorPool(d, display.pool, NULL);
  for (int index = 0; index < 2; ++index) {
    DisplayPanel *p = &display.panel[index];
#ifdef __ANDROID__
    if (windows[index].surface) {
#else
    if (p->extent.width) {
#endif
      for (int i = 0; i < p->count; ++i) {
        vkDestroyFramebuffer(d, p->targets[i].fb, NULL);
        vkDestroyFence(d, p->targets[i].done, NULL);
      }
      close_targets(index, p);
      release_canvas(p);
    }
    vkDestroySampler(d, display.sampler[index], NULL);
  }
  vkDestroyPipeline(d, display.overlay, NULL);
  vkDestroyPipeline(d, display.game, NULL);
  vkDestroyRenderPass(d, display.pass, NULL);
  vkDestroyPipelineLayout(d, display.layout, NULL);
  vkDestroyDescriptorSetLayout(d, display.bindings, NULL);
  VkInstance instance = display.instance;
  VkPhysicalDevice gpu = display.gpu;
  memset(&display, 0, sizeof display);
  display.instance = instance;
  display.gpu = gpu;
}

static void wait_target(VkFence fence) {
  CHECK(vkWaitForFences(live->device, 1, &fence, VK_TRUE, 30000000000ull));
}


static VkBuffer display_buffer(uint32_t bytes, VkBufferUsageFlags usage,
                               VkDeviceMemory *memory, void **pixels) {
  VkDevice d = live->device;
  VkBuffer buffer;
  VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                              .size = bytes, .usage = usage};
  CHECK(vkCreateBuffer(d, &info, NULL, &buffer));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(d, buffer, &req);
  VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  unsigned i = 0;
  while (i < resources.mem->memoryTypeCount && (!(req.memoryTypeBits & (1u << i)) ||
         (resources.mem->memoryTypes[i].propertyFlags & flags) != flags)) ++i;
  TEST(i < resources.mem->memoryTypeCount);
  VkMemoryAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                .allocationSize = req.size, .memoryTypeIndex = i};
  CHECK(vkAllocateMemory(d, &alloc, NULL, memory));
  CHECK(vkBindBufferMemory(d, buffer, *memory, 0));
  CHECK(vkMapMemory(d, *memory, 0, VK_WHOLE_SIZE, 0, pixels));
  return buffer;
}

// A repainted canvas is the only host upload in the display pass. Keep a
// separate allocation across PICA texture-cache resets. Reserve the full
// upper panel for slot previews even when a smaller toast comes first.
static void upload_canvas(int index, DisplayTarget *t, const PanelComposition *c) {
  if (!c->overlay) return;
  DisplayPanel *p = &display.panel[index];
  TEST(c->overlay_w > 0 && c->overlay_h > 0 && (unsigned)c->overlay_w <= p->extent.width &&
       (unsigned)c->overlay_h <= p->extent.height);
  VkExtent2D size = index ? (VkExtent2D){c->overlay_w, c->overlay_h} : p->extent;
  if (size.width != p->canvas_extent.width || size.height != p->canvas_extent.height) {
    if (p->upload) {
      // Other slots may still sample this descriptor after the upload fence.
      wait_display();
      release_canvas(p);
    }
    p->canvas_extent = size;
    p->upload = display_buffer(size.width * size.height * 4,
                               VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &p->memory, &p->pixels);
    p->canvas = make_image(live->device, resources.mem, size.width, size.height,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                           VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, VK_FORMAT_R8G8B8A8_UNORM, 0);
    display_source(&p->overlay, p->canvas, 0);
  } else if (p->sequence == c->overlay_sequence) {
    return;
  }
  if (p->uploading) wait_target(p->uploading);
  p->uploading = t->done;
  p->sequence = c->overlay_sequence;
  memcpy(p->pixels, c->overlay, c->overlay_w * c->overlay_h * 4);
  transition(t->cmd, p->canvas, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_WRITE_BIT);
  VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                            .imageExtent = {c->overlay_w, c->overlay_h, 1}};
  vkCmdCopyBufferToImage(t->cmd, p->upload, p->canvas.image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
  transition(t->cmd, p->canvas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
             VK_ACCESS_SHADER_READ_BIT);
}

static void blit_panel(VkCommandBuffer cmd, VkPipeline pipeline, VkDescriptorSet set,
                       VkRect2D rect, int width, int height, int filter) {
  VkViewport vp = {rect.offset.x, rect.offset.y, rect.extent.width, rect.extent.height, 0, 1};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  vkCmdSetScissor(cmd, 0, 1, &rect);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, display.layout, 0, 1,
                          &set, 0, NULL);
  int32_t push[] = {width, height, rect.extent.width, rect.extent.height, filter};
  vkCmdPushConstants(cmd, display.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
  vkCmdDraw(cmd, 3, 1, 0, 0);
}

static void draw_panel(DisplayPanel *p, DisplayTarget *t, VkDescriptorSet source,
                       int width, int height, const PanelComposition *c, bool menu) {
  VkClearValue clear = {.color.float32 = {0, 0, 0, 1}};
  VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
      .renderPass = display.pass, .framebuffer = t->fb, .renderArea.extent = p->extent,
      .clearValueCount = 1, .pClearValues = &clear};
  vkCmdBeginRenderPass(t->cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
  VkRect2D rect = {{c->x, (int)p->extent.height - c->y - c->h}, {c->w, c->h}};
  blit_panel(t->cmd, display.game, source, rect, width, height, c->filter + (c->average ? 4 : 0));
  if (c->rect_count) {
    VkClearAttachment gold = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                               .clearValue.color.float32 = {1, 0.85f, 0.2f, 1}};
    VkClearRect digits[21];
    TEST(c->rect_count > 0 && c->rect_count <= 21 && c->rects);
    for (int i = 0; i < c->rect_count; ++i) {
      const int *r = c->rects[i];
      digits[i] = (VkClearRect){{{r[0], (int)p->extent.height - r[1] - r[3]},
                                 {r[2], r[3]}}, 0, 1};
    }
    vkCmdClearAttachments(t->cmd, 1, &gold, c->rect_count, digits);
  }
  if (menu)
    blit_panel(t->cmd, display.overlay, p->overlay, pass.renderArea, c->overlay_w, c->overlay_h, 3);
  vkCmdEndRenderPass(t->cmd);
}

// Only screenshots need a copy of the composed display. Keep the same
// layout on return so ownership release is identical with and without it.
static void capture_panel(DisplayPanel *p, DisplayTarget *t, VkBuffer buffer, VkDeviceSize offset) {
  transition(t->cmd, t->image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_READ_BIT);
  VkBufferImageCopy copy = {.bufferOffset = offset,
      .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .imageExtent = {p->extent.width, p->extent.height, 1}};
  vkCmdCopyImageToBuffer(t->cmd, t->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         buffer, 1, &copy);
  transition(t->cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
}

static void copy_capture(VkExtent2D size, uint8_t *dst, const uint8_t *src) {
  for (uint32_t y = 0; y < size.height; ++y) {
    uint8_t *row = dst + (size.height - y - 1) * size.width * 4;
    memcpy(row, src + y * size.width * 4, size.width * 4);
    if (display.format == VK_FORMAT_B8G8R8A8_UNORM)
      for (uint32_t x = 0; x < size.width * 4; x += 4) {
        uint8_t r = row[x + 2];
        row[x + 2] = row[x];
        row[x] = r;
      }
  }
}

bool compose_screen(int index, int slot, int visible_width, const PanelComposition *c) {
  DisplayPanel *p = &display.panel[index];
  TEST(c->filter >= 0 && c->filter <= 2);
#ifndef __ANDROID__
  if (!p->targets[0].fb && !open_panel(index)) {
    close_display();
    return false;
  }
  TEST(p->acquired == -1);
  double start = c->acquire_ns ? now() : 0;
  p->acquired = acquire_target(index);
#else
  double start = c->acquire_ns ? now() : 0;
#endif
  if (p->acquired < 0) return false;
  TEST(p->acquired < p->count);
  DisplayTarget *t = &p->targets[p->acquired];
  if (t->submitted) {
    wait_target(t->done);
    if (p->uploading == t->done) p->uploading = VK_NULL_HANDLE;
    CHECK(vkResetFences(live->device, 1, &t->done));
  }
  if (c->acquire_ns) *c->acquire_ns = (uint64_t)((now() - start) * 1e6);
  VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                     .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
  CHECK(vkBeginCommandBuffer(t->cmd, &begin));
  upload_canvas(index, t, c);
  acquire_image(t);
  VkDescriptorSet source = p->source[slot][c->filter == 2];
  int height = PanelHeight(index);
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkBuffer buffer = VK_NULL_HANDLE;
  void *pixels = NULL;
  const uint32_t bytes = p->extent.width * p->extent.height * 4;
  if (c->grab || c->shot)
    buffer = display_buffer(bytes * (c->grab && c->shot ? 2 : 1),
                            VK_BUFFER_USAGE_TRANSFER_DST_BIT, &memory, &pixels);
  // Some Android surfaces only support colour attachments. On a capture
  // request render the same composition to a temporary, readable image.
  DisplayTarget scratch = {.cmd = t->cmd};
  DisplayTarget *capture = t;
  if (buffer && p->private_capture) {
    scratch.image = make_image(live->device, resources.mem, p->extent.width, p->extent.height,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, display.format, 0);
    VkFramebufferCreateInfo fb = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = display.pass, .attachmentCount = 1, .pAttachments = &scratch.image.view,
        .width = p->extent.width, .height = p->extent.height, .layers = 1};
    CHECK(vkCreateFramebuffer(live->device, &fb, NULL, &scratch.fb));
    transition(t->cmd, scratch.image, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    capture = &scratch;
    draw_panel(p, t, source, visible_width, height, c, c->overlay != NULL);
  }
  draw_panel(p, capture, source, visible_width, height, c, c->overlay && !c->grab);
  if (c->grab) {
    capture_panel(p, capture, buffer, 0);
    if (c->overlay && (capture == t || c->shot))
      draw_panel(p, capture, source, visible_width, height, c, true);
  }
  if (c->shot) capture_panel(p, capture, buffer, c->grab ? bytes : 0);
  if (buffer) {
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                            .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(t->cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &host, 0, NULL, 0, NULL);
  }
  release_target(t);
  CHECK(vkEndCommandBuffer(t->cmd));
  VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                          .commandBufferCount = 1, .pCommandBuffers = &t->cmd,
                          .signalSemaphoreCount = 1, .pSignalSemaphores = &t->ready};
#ifdef __ANDROID__
  // Recycle the old acquire semaphore only after the previous submission
  // that consumed it has retired. The present semaphore stays with its image.
  VkSemaphore spare = t->available;
  t->available = windows[index].spare;
  windows[index].spare = spare;
  VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  submit.waitSemaphoreCount = 1;
  submit.pWaitSemaphores = &t->available;
  submit.pWaitDstStageMask = &stage;
#endif
  submit_graphics(&submit, t->done);
  t->submitted = true;
  if (buffer || c->wait) wait_target(t->done);
  if (buffer) {
    if (scratch.fb) {
      vkDestroyFramebuffer(live->device, scratch.fb, NULL);
      release_image(live->device, scratch.image);
    }
    if (c->grab) copy_capture(p->extent, c->grab, pixels);
    if (c->shot) copy_capture(p->extent, c->shot, (uint8_t *)pixels + (c->grab ? bytes : 0));
    vkDestroyBuffer(live->device, buffer, NULL);
    vkFreeMemory(live->device, memory, NULL);
  }
  return true;
}

bool flip_screen(int index) {
  DisplayPanel *p = &display.panel[index];
  int slot = p->acquired;
  TEST(slot >= 0 && slot < p->count);
  p->acquired = -1;
  return present_target(index, slot, &p->targets[slot]);
}
