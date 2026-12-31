// Exercise the real panel upload, readback and composition code, replacing
// only the platform-specific presentation target. No game assets or GPU.
#include <math.h>
#include <vulkan/vulkan.h>

// Inspect the requests before the driver adds alignment or tiling padding.
static VkExtent3D image_size;
static VkFormat image_format;
static VkDeviceSize upload_bytes;
static unsigned images, uploads;
static VkResult record_image(VkDevice d, const VkImageCreateInfo *info,
                             const VkAllocationCallbacks *alloc, VkImage *out) {
  if (info->usage & VK_IMAGE_USAGE_SAMPLED_BIT) {
    image_size = info->extent;
    image_format = info->format;
    ++images;
  }
  return vkCreateImage(d, info, alloc, out);
}
static VkResult record_buffer(VkDevice d, const VkBufferCreateInfo *info,
                              const VkAllocationCallbacks *alloc, VkBuffer *out) {
  if (info->usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT) {
    upload_bytes = info->size;
    ++uploads;
  }
  return vkCreateBuffer(d, info, alloc, out);
}
#define vkCreateImage record_image
#define vkCreateBuffer record_buffer
#define OKARINA_DISPLAY_BACKEND "vulkan-offscreen.h"
#include "boss-vk.c"

double play_clock(void) { return 0; }
void play_cost(enum PlayCost cost, double start) { (void)cost; (void)start; }

static uint32_t src[1200 * 720], menu[1024 * 768];
static uint8_t grab[768][1024][4], shot[768][1024][4];

static bool software_device(void) {
  VkInstanceCreateInfo ic = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  VkResult result = vkCreateInstance(&ic, NULL, &display.instance);
  if (result == VK_ERROR_INCOMPATIBLE_DRIVER) return false;
  TEST(result == VK_SUCCESS);
  uint32_t n = 0;
  CHECK(vkEnumeratePhysicalDevices(display.instance, &n, NULL));
  if (!n) return false;
  VkPhysicalDevice devices[n];
  CHECK(vkEnumeratePhysicalDevices(display.instance, &n, devices));
  for (unsigned i = 0; i < n; ++i) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(devices[i], &props);
    if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) continue;
    uint32_t count;
    vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &count, NULL);
    VkQueueFamilyProperties families[count];
    vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &count, families);
    for (unsigned j = 0; j < count; ++j)
      if (families[j].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
        display.gpu = devices[i];
        live->family = j;
        return true;
      }
  }
  return false;
}

// Independent reference in bottom-up screenshot coordinates. The two
// area filters must agree with the integral of each covered source texel.
static void verify_picture(int stride, int width, int height, const PanelComposition *c, bool marked) {
  double dx = (double)width / c->h, dy = (double)height / c->w;
  for (int y = 0; y < 768; ++y)
    for (int x = 0; x < 1024; ++x) {
      const uint8_t *pixel = grab[y][x];
      if (marked && 480 <= x && x < 544 && 352 <= y && y < 416) {
        TEST(!memcmp(pixel, "\xff\x00\xff\xff", 4));
        continue;
      }
      if (x < 3 && y >= 764) {
        TEST(!memcmp(pixel, "\xff\xd9\x33\xff", 4));
        continue;
      }
      if (x < c->x || x >= c->x + c->w || y < c->y || y >= c->y + c->h) {
        TEST(!memcmp(pixel, "\0\0\0\xff", 4));
        continue;
      }
      double a = (y - c->y) * dx, b = (c->w - 1 - x + c->x) * dy;
      TEST(pixel[3] == 255);
      if (!c->filter) {
        int col = (int)(a + dx / 2), row = (int)(b + dy / 2);
        const uint8_t *p = (const uint8_t *)(src + row * stride + col * (1 + c->average));
        for (int k = 0; k < 3; ++k)
          TEST(pixel[k] == (c->average ? (p[k] + p[k + 4]) / 2 : p[k]));
        continue;
      }
      double sum[3] = {0};
      for (int col = (int)a; col < a + dx; ++col)
        for (int row = (int)b; row < b + dy; ++row) {
          double area = (fmin(col + 1, a + dx) - fmax(col, a)) *
                        (fmin(row + 1, b + dy) - fmax(row, b));
          const uint8_t *p = (const uint8_t *)(src + row * stride + col * (1 + c->average));
          for (int k = 0; k < 3; ++k)
            sum[k] += area * (c->average ? (p[k] + p[k + 4]) / 2 : p[k]);
        }
      for (int k = 0; k < 3; ++k)
        TEST(abs(pixel[k] - (int)round(sum[k] / (dx * dy))) <= 1);
    }
}

static void show(int index, const PanelComposition *c) {
  TEST(compose_screen(index, 0, PanelWidth(index), c));
  TEST(flip_screen(index));
}

static void check_canvas(int index, int w, int h) {
  target_extent = (VkExtent2D){w, h};
  display.format = VK_FORMAT_B8G8R8A8_UNORM;
  DisplayPanel *p = &display.panel[index];
  PanelComposition c = {.w = w, .h = h, .overlay_w = w / 2, .overlay_h = h / 2};
  images = uploads = 0;
  show(index, &c);
  TEST(!images && !uploads);
  // Start with a notification on top and the menu below. A later slot
  // preview needs the full upper image even after a small first upload.
  c.overlay = menu;
  show(index, &c);
  const unsigned scale = index ? 2 : 1;
  TEST(image_format == VK_FORMAT_R8G8B8A8_UNORM && image_size.depth == 1);
  TEST(image_size.width == w / scale && image_size.height == h / scale);
  TEST(upload_bytes == image_size.width * image_size.height * 4);
  VkDescriptorSet set = p->overlay;
  c.overlay_w = w / scale;
  c.overlay_h = h / scale;
  for (int i = 0; i < w * h; ++i) menu[i] = 0xff000000u | i;
  for (int i = 0; i < 3; ++i) {
    c.overlay = NULL;
    show(index, &c);
    c.overlay = menu;
    ++c.overlay_sequence;
    show(index, &c);
  }
  TEST(images == 1 && uploads == 1);
  if (index) {
    // Keep readers queued after the upload, then resize and restore
    // without changing the paint sequence. Reuse the same descriptor.
    for (int i = 1; i < DisplaySlots; ++i) show(index, &c);
    c.overlay_w /= 2;
    show(index, &c);
    TEST(image_size.width == w / 4u && image_size.height == h / 2u);
    TEST(upload_bytes == image_size.width * image_size.height * 4);
    c.overlay_w *= 2;
    show(index, &c);
    TEST(images == 3 && uploads == 3 && p->overlay == set);
  }
  // On resume the same paint sequence must populate a fresh display.
  c.shot = (uint8_t *)shot;
  for (unsigned resume = 0; resume <= 1; ++resume) {
    display.format = VK_FORMAT_B8G8R8A8_UNORM;
    images = uploads = 0;
    show(index, &c);
    TEST(images == resume && uploads == resume);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        TEST(!memcmp(c.shot + ((h - 1 - y) * w + x) * 4,
                     &menu[(y / scale) * c.overlay_w + x / scale], 4));
    if (!index) {
      // On resume there is no CPU canvas. Fade the uploaded menu over
      // the new game picture, then reject a mismatched paint sequence.
      c.grab = (uint8_t *)grab;
      c.overlay = NULL;
      c.overlay_fade = 128;
      show(index, &c);
      const uint8_t *last = (const uint8_t *)&menu[(h - 1) * w];
      for (int k = 0; k < 3; ++k)
        TEST(abs(c.shot[k] - (c.grab[k] * 128 + last[k] * 127 + 127) / 255) <= 1);
      ++c.overlay_sequence;
      show(index, &c);
      TEST(!memcmp(c.shot, c.grab, w * h * 4));
      --c.overlay_sequence;
      c.overlay = menu;
      c.grab = NULL;
      c.overlay_fade = 0;
    }
    close_display();
  }
}

#ifdef LIVE_CATALOG
// Use the last unscaled upper picture. The game has requested a 2x1
// average and a filtered enlargement. Its background must look the same
// in the native pass, even across a display restart and a guest readback.
static void check_backdrop(const PanelComposition *c, int strip) {
  VkAttachmentDescription attachments[2] = {
      {.format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT,
       .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
       .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
      {.format = VK_FORMAT_D24_UNORM_S8_UINT, .samples = VK_SAMPLE_COUNT_1_BIT,
       .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
       .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}};
  VkAttachmentReference colour = {0, attachments[0].finalLayout}, depth = {1, attachments[1].finalLayout};
  VkSubpassDescription sub = {.colorAttachmentCount = 1, .pColorAttachments = &colour,
                              .pDepthStencilAttachment = &depth};
  VkRenderPassCreateInfo info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
      .attachmentCount = 2, .pAttachments = attachments, .subpassCount = 1, .pSubpasses = &sub};
  VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                 .renderArea.extent = {c->h, c->w}};
  CHECK(vkCreateRenderPass(live->device, &info, NULL, &pass.renderPass));
  live->render = &pass;
  dialogue_sizes.width[0] = c->h;
  dialogue_sizes.height[0] = c->w;
  // This fixture owns one screen at a time. Supply valid views for both.
  memcpy(screens.output[1], screens.output[0], sizeof screens.output[0]);
  create_backdrop();
  DialoguePanel *p = &screens.dialogue[0][0];
  make_dialogue_panel(live, resources.mem, 0, p);
  pass.framebuffer = p->fb;
  p->active = 1;
  p->strip = strip;
  if (strip) pass.renderArea.extent.width = strip;
  p->width = PanelWidth(0);
  const int width = p->width / (1 + c->average);
  VkCommandBuffer cmd = live->cmd[0];
  VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkBeginCommandBuffer(cmd, &begin));
  vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
  dialogue_backdrop(cmd, 0, 0, width, PanelHeight(0), c->filter + 4 * c->average);
  // A solid centre mark stands in for the lettering. The guest sees a
  // reduced image, while the panel retains the full-size mark.
  VkClearAttachment mark = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                             .clearValue.color.float32 = {1, 0, 1, 1}};
  VkClearRect centre = {{{352, 480}, {64, 64}}, 0, 1};
  vkCmdClearAttachments(cmd, 1, &mark, 1, &centre);
  vkCmdEndRenderPass(cmd);
  transition(cmd, p->colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
             VK_ACCESS_SHADER_READ_BIT);
  CHECK(vkEndCommandBuffer(cmd));
  submit(0);
  const uint8_t magenta[] = {255, 0, 255, 255};
  for (int i = 0; i < 2; ++i) {
    if (i) {
      close_display();
      display.format = VK_FORMAT_B8G8R8A8_UNORM;
      const uint8_t *image = read_screen(0, 0);
      TEST(!memcmp(image + 4 * (PanelHeight(0) / 2 * p->width + p->width / 2), magenta, 4));
    }
    TEST(compose_screen(0, 0, width, c));
    TEST(flip_screen(0));
    verify_picture(p->width, width, PanelHeight(0), c, true);
  }
  restore_panel(0, 0, (const uint8_t *)src);
  TEST(!p->active && compose_screen(0, 0, width, c));
  TEST(flip_screen(0));
  verify_picture(p->width, width, PanelHeight(0), c, false);
  close_display();
  destroy_backdrop();
  vkDestroyFramebuffer(live->device, p->fb, NULL);
  release_image(live->device, p->colour);
  release_image(live->device, screens.dialogue_depth[0]);
  *p = (DialoguePanel){0};
  screens.dialogue_depth[0] = (Image){0};
  vkDestroyRenderPass(live->device, pass.renderPass, NULL);
  live->render = NULL;
}
#endif

static void check_panel(int index) {
  target_extent = (VkExtent2D){1024, 768};
  memset(menu, 0, sizeof menu);
  int stride = PanelWidth(index), height = PanelHeight(index);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < stride; ++x)
      src[y * stride + x] = (x & 255) | ((y & 255) << 8) | (((x + y) & 255) << 16) | 0x55000000;
  for (int i = 0; i < ScreenSlots; ++i)
    screens.output[index][i] = make_image(live->device, resources.mem, stride, height,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT, 1, VK_FORMAT_R8G8B8A8_UNORM, 0);
  // Before the first transfer, FBINFO can select a BGR8 image from guest memory.
  static uint8_t bgr[400][240][3];
  int rows = index ? 320 : 400;
  for (int y = 0; y < rows; ++y)
    for (int x = 0; x < 240; ++x) {
      bgr[y][x][0] = x;
      bgr[y][x][1] = y;
      bgr[y][x][2] = 77;
    }
  const uint8_t *initial[2] = {NULL, NULL};
  int slots[2] = {1, 1};
  initial[index] = &bgr[0][0][0];
  initial_screen(live, slots, initial, 0);
  submit(0);
  const uint8_t *image = read_screen(index, 1);
  int visible = PanelUnscaled ? 240 : stride;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < visible; ++x) {
      const uint8_t *p = image + 4 * (y * stride + x);
      TEST(p[0] == 77 && p[3] == 255);
      TEST(p[1] == (uint8_t)(int)((height - y - 0.5) * rows / height));
      TEST(p[2] == (int)((x + 0.5) * 240 / visible));
    }
  restore_panel(index, 0, (const uint8_t *)src);
  TEST(!memcmp(src, read_screen(index, 0), stride * height * 4));
  const int rects[][4] = {{0, 764, 3, 4}};
  PanelComposition c = {.w = 1024, .h = 768, .rects = rects, .rect_count = 1};
  // Queue a full ring without any synchronous screenshots.
  for (int i = 0; i < DisplaySlots; ++i) {
    TEST(compose_screen(index, 0, stride, &c));
    TEST(flip_screen(index));
  }
  c.grab = &grab[0][0][0];
  c.shot = &shot[0][0][0];
  c.overlay = menu;
  c.overlay_w = 512;
  c.overlay_h = 384;
  for (int i = 0; i < 6; ++i) {
    int width = i % 2 ? stride / 2 : stride;
    c.average = PanelUnscaled && i % 2;
    c.filter = i / 2;
    if (c.filter == 2 && height > 1024) continue;
    c.overlay_sequence = i / 2;
    menu[0] = 0xff893514 + i / 2;
    bool reduce = c.filter == 1;
    c.w = reduce ? 640 : 1024;
    c.h = reduce ? 384 : 768;
    c.x = (1024 - c.w) / 2;
    c.y = (768 - c.h) / 2;
    TEST(compose_screen(index, 0, width, &c));
    TEST(flip_screen(index));
    TEST(!memcmp(shot[767][0], menu, 4) && !memcmp(shot[766][1], menu, 4));
    TEST(!memcmp(shot[767][2], grab[767][2], 4));
    verify_picture(stride, width, height, &c, false);
  }
#ifdef LIVE_CATALOG
  if (!index && PanelUnscaled) check_backdrop(&c, 0);
  if (!index && !PanelUnscaled && stride == 480 && height == 800) {
    // The marker fits the strip. The remainder must come from the
    // regular attachment even after the guest requests a readback.
    c.filter = 0;
    check_backdrop(&c, 448);
  }
#endif
}

int main(void) {
  DrawContext ctx = {0};
  live = &ctx;
  if (!software_device()) {
    if (display.instance) vkDestroyInstance(display.instance, NULL);
    puts("skip: no software Vulkan graphics queue");
    return 0;
  }
  float priority = 1;
  VkDeviceQueueCreateInfo q = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
      .queueFamilyIndex = ctx.family, .queueCount = 1, .pQueuePriorities = &priority};
  VkDeviceCreateInfo dc = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
      .queueCreateInfoCount = 1, .pQueueCreateInfos = &q};
  CHECK(vkCreateDevice(display.gpu, &dc, NULL, &ctx.device));
  vkGetDeviceQueue(ctx.device, ctx.family, 0, &ctx.queue);
  VkPhysicalDeviceMemoryProperties mem;
  vkGetPhysicalDeviceMemoryProperties(display.gpu, &mem);
  resources.mem = &mem;
  VkCommandPoolCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
      .queueFamilyIndex = ctx.family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
  VkCommandPool pool;
  CHECK(vkCreateCommandPool(ctx.device, &ci, NULL, &pool));
  VkCommandBuffer cmd[3];
  ctx.cmd = cmd;
  VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = pool, .commandBufferCount = 3};
  CHECK(vkAllocateCommandBuffers(ctx.device, &ai, cmd));
  VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  CHECK(vkCreateFence(ctx.device, &fence, NULL, &ctx.fence));
  VkDeviceMemory memory;
  ctx.buffer = display_buffer(sizeof src * 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT, &memory, &ctx.pixels);
  direct_panel = 1;
  const PanelSizes layouts[] = {DEFAULT_PANEL_SIZES, {{576, 480}, {1024, 640}, 0},
                                {{384, 480}, {640, 640}, 0}, {{480, 480}, {400, 320}, 1},
                                {{720, 720}, {1200, 960}, 0}, {{768, 768}, {1024, 1024}, 0}};
  for (unsigned j = 0; j < sizeof layouts / sizeof layouts[0]; ++j) {
    panel_sizes = layouts[j];
    for (int i = 0; i < 2; ++i) {
      display.format = i ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM;
      check_panel(i);
      close_display();
      if (!j) {
        check_canvas(i, 1024, 768);
        check_canvas(i, 640, 480);
      }
      for (int k = 0; k < ScreenSlots; ++k) release_image(ctx.device, screens.output[i][k]);
    }
  }
  close_display();
  vkDestroyCommandPool(ctx.device, pool, NULL);
  vkDestroyFence(ctx.device, ctx.fence, NULL);
  vkDestroyBuffer(ctx.device, ctx.buffer, NULL);
  vkFreeMemory(ctx.device, memory, NULL);
  vkDestroyDevice(ctx.device, NULL);
  vkDestroyInstance(display.instance, NULL);
  puts("ok:   Vulkan panel rotation, crop, area filters, counter, overlay and readbacks");
  return 0;
}
