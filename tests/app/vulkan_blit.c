// Exercise the real panel upload, readback and composition code, replacing
// only the platform-specific presentation target. No game assets or GPU.
#include <math.h>
#define OKARINA_DISPLAY_BACKEND "vulkan-offscreen.h"
#include "boss-vk.c"

double play_clock(void) { return 0; }
void play_cost(enum PlayCost cost, double start) { (void)cost; (void)start; }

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

// Use the same software-device setup as tests/tools/vulkan-display.c.
bool render_test_panel(int stride, int rows, const uint8_t *src, PanelComposition *c) {
  DrawContext ctx = {0};
  live = &ctx;
  if (!software_device()) {
    if (display.instance) vkDestroyInstance(display.instance, NULL);
    puts("FAIL no software Vulkan graphics queue");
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
  ctx.buffer = display_buffer((size_t)stride * rows * 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT, &memory, &ctx.pixels);
  direct_panel = 1;
  panel_sizes = (PanelSizes){{stride, stride}, {rows, rows}, 0};
  target_extent = (VkExtent2D){1024, 768}; // Match g_blit.cpp's readback buffer.
  display.format = VK_FORMAT_R8G8B8A8_UNORM;
  for (int i = 0; i < ScreenSlots; ++i)
    screens.output[0][i] = make_image(live->device, resources.mem, stride, rows,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT, 1, VK_FORMAT_R8G8B8A8_UNORM, 0);
  restore_panel(0, 0, src);
  TEST(compose_screen(0, 0, stride, c));
  TEST(flip_screen(0));
  close_display();
  for (int i = 0; i < ScreenSlots; ++i) release_image(ctx.device, screens.output[0][i]);
  vkDestroyCommandPool(ctx.device, pool, NULL);
  vkDestroyFence(ctx.device, ctx.fence, NULL);
  vkDestroyBuffer(ctx.device, ctx.buffer, NULL);
  vkFreeMemory(ctx.device, memory, NULL);
  vkDestroyDevice(ctx.device, NULL);
  vkDestroyInstance(display.instance, NULL);
  return true;
}
