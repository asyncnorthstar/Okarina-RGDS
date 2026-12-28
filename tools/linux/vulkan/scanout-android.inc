// SurfaceFlinger consumes one FIFO swapchain per SurfaceView. All WSI
// calls run under the app present lock, including teardown on pause.
#include "vulkan_window.h"
#include <android/native_window.h>

VkResult android_cache_open(VkDevice device, const VkPhysicalDeviceProperties *props,
                            VkPipelineCache *out);
void android_cache_save(VkDevice device, VkPipelineCache cache);

enum { History = 64 }; // Longer than DisplayClock's outstanding picture ring.
typedef struct {
  VkSurfaceKHR surface;
  VkSwapchainKHR chain;
  VkSemaphore spare;
  bool stale;
  uint32_t next, latest, timeouts;
  uint64_t period, desired, phase;
  VkPastPresentationTimingGOOGLE history[History];
} Window;

static Window windows[2];
static PFN_vkGetRefreshCycleDurationGOOGLE refresh_cycle;
static PFN_vkGetPastPresentationTimingGOOGLE past_timing;

static void android_device_extensions(VkPhysicalDevice gpu, VkDeviceCreateInfo *dc) {
  static const char *names[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                                VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME};
  uint32_t count;
  CHECK(vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, NULL));
  VkExtensionProperties *props = calloc(count, sizeof *props);
  TEST(props);
  CHECK(vkEnumerateDeviceExtensionProperties(gpu, NULL, &count, props));
  dc->ppEnabledExtensionNames = names;
  dc->enabledExtensionCount = 1;
  for (uint32_t i = 0; i < count; ++i)
    if (!strcmp(props[i].extensionName, names[1])) dc->enabledExtensionCount = 2;
  free(props);
  refresh_cycle = NULL;
  past_timing = NULL;
}

bool android_stale(int index) {
  // Recreating either window tears down the shared display resources.
  // The other panel must present again even if its picture is unchanged.
  return !windows[index].chain || windows[index].stale;
}

bool android_timing(void) {
  return refresh_cycle && past_timing;
}

void *android_clock(int index) {
  return android_window(index) ? &windows[index] : NULL;
}

bool android_period(void *clock, int64_t times[3]) {
  Window *w = clock;
  if (!w || !w->period) return false;
  // GOOGLE_display_timing gives actual refreshes, not compositor deadlines.
  // Project from the last observed phase. The core applies its queue margin.
  times[0] = w->phase;
  times[1] = w->period;
  times[2] = 0;
  return true;
}

bool android_present_at(void *clock, int64_t time) {
  Window *w = clock;
  if (!w || !w->period || time <= 0) return false;
  w->desired = time;
  return true;
}

bool android_next_frame(void *clock, uint64_t *id) {
  Window *w = clock;
  if (!w || !w->period) return false;
  *id = w->next;
  return true;
}

bool android_frame_time(void *clock, uint64_t id, int64_t *time) {
  Window *w = clock;
  if (!w || !w->period || !id || id >= w->next || w->next - id > History) return false;
  const VkPastPresentationTimingGOOGLE *sample = &w->history[id % History];
  if (sample->presentID == id) *time = sample->actualPresentTime;
  else if (w->latest > id) *time = -1; // FIFO has passed this picture.
  else *time = -2; // Still pending.
  return true;
}

static void poll_window(Window *w) {
  if (!w->period) return;
  VkPastPresentationTimingGOOGLE samples[History];
  uint32_t count = History;
  VkResult result = past_timing(live->device, w->chain, &count, samples);
  if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
    VK_LOG("Vulkan: presentation timing unavailable (%d)\n", result);
    w->period = 0;
    return;
  }
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t id = samples[i].presentID;
    if (!samples[i].actualPresentTime) continue;
    w->history[id % History] = samples[i];
    if (id > w->latest) {
      w->latest = id;
      w->phase = samples[i].actualPresentTime;
    }
  }
  if (w->next - w->latest > History) {
    VK_LOG("Vulkan: no presentation timestamps in retained history, counting submissions\n");
    w->period = 0;
  }
}

static bool wsi_ok(const char *operation, VkResult result) {
  if (result == VK_SUCCESS) return true;
  VK_LOG("Vulkan: %s failed (%d)\n", operation, result);
  return false;
}

static bool open_targets(int index, DisplayPanel *p) {
  Window *w = &windows[index];
  VkAndroidSurfaceCreateInfoKHR surface = {
      .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
      .window = android_window(index)};
  VkSurfaceKHR handle;
  if (!surface.window || !wsi_ok("create Android surface",
      vkCreateAndroidSurfaceKHR(display.instance, &surface, NULL, &handle))) return false;
  w->surface = handle;
  VkBool32 supported;
  VkSurfaceCapabilitiesKHR caps;
  if (!wsi_ok("surface support", vkGetPhysicalDeviceSurfaceSupportKHR(
          display.gpu, live->family, w->surface, &supported)) || !supported ||
      !wsi_ok("surface capabilities", vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
          display.gpu, w->surface, &caps))) return false;
  p->extent = caps.currentExtent;
  if (p->extent.width == UINT32_MAX)
    p->extent = (VkExtent2D){ANativeWindow_getWidth(surface.window),
                              ANativeWindow_getHeight(surface.window)};
  if (p->extent.width < caps.minImageExtent.width || p->extent.width > caps.maxImageExtent.width ||
      p->extent.height < caps.minImageExtent.height || p->extent.height > caps.maxImageExtent.height ||
      !p->extent.width || !p->extent.height) return false;

  uint32_t n;
  if (!wsi_ok("surface format count", vkGetPhysicalDeviceSurfaceFormatsKHR(
          display.gpu, w->surface, &n, NULL)) || !n) return false;
  VkSurfaceFormatKHR *formats = calloc(n, sizeof *formats);
  TEST(formats);
  bool ok = wsi_ok("surface formats", vkGetPhysicalDeviceSurfaceFormatsKHR(
      display.gpu, w->surface, &n, formats));
  VkFormat chosen = VK_FORMAT_UNDEFINED;
  for (uint32_t i = 0; ok && i < n; ++i) {
    VkFormat f = formats[i].format;
    if (formats[i].colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
    if (n == 1 && !f) f = display.format ? display.format : VK_FORMAT_R8G8B8A8_UNORM;
    if (display.format && f != display.format) continue;
    if (f == VK_FORMAT_R8G8B8A8_UNORM || (!chosen && f == VK_FORMAT_B8G8R8A8_UNORM)) chosen = f;
  }
  free(formats);
  if (!chosen) {
    VK_LOG("pica: STOP Vulkan panel %d has no compatible RGBA8/BGRA8 surface\n", index);
    return false;
  }
  display.format = chosen;
  uint32_t count = caps.minImageCount;
  if (count < 3 && (!caps.maxImageCount || count < caps.maxImageCount)) ++count;
  p->private_capture = !(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
  VkSwapchainCreateInfoKHR info = {
      .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = w->surface,
      .minImageCount = count, .imageFormat = chosen,
      .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, .imageExtent = p->extent,
      .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
      .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
      .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
      .compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
          ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
      .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = VK_FALSE};
  if (!p->private_capture) info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  if (!(caps.supportedTransforms & info.preTransform) ||
      !(caps.supportedCompositeAlpha & info.compositeAlpha) ||
      !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
    VK_LOG("pica: STOP unsupported Android surface transform, alpha or usage\n");
    return false;
  }
  VkDevice d = live->device;
  VkSwapchainKHR chain;
  if (!wsi_ok("create swapchain", vkCreateSwapchainKHR(d, &info, NULL, &chain))) return false;
  w->chain = chain;
  if (!wsi_ok("swapchain image count", vkGetSwapchainImagesKHR(d, w->chain, &n, NULL))) return false;
  TEST(n && n <= INT32_MAX);
  VkImage *images = calloc(n, sizeof *images);
  p->targets = calloc(n, sizeof *p->targets);
  TEST(images && p->targets);
  if (!wsi_ok("swapchain images", vkGetSwapchainImagesKHR(d, w->chain, &n, images))) {
    free(images);
    return false;
  }
  p->count = n;
  VkSemaphoreCreateInfo sem = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  CHECK(vkCreateSemaphore(d, &sem, NULL, &w->spare));
  for (uint32_t i = 0; i < n; ++i) {
    DisplayTarget *t = &p->targets[i];
    t->image.image = images[i];
    VkImageViewCreateInfo view = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = images[i],
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = chosen,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    CHECK(vkCreateImageView(d, &view, NULL, &t->image.view));
    CHECK(vkCreateSemaphore(d, &sem, NULL, &t->available));
    CHECK(vkCreateSemaphore(d, &sem, NULL, &t->ready));
  }
  free(images);
  w->next = 1;
  VkRefreshCycleDurationGOOGLE duration;
  if (android_timing() && wsi_ok("refresh period", refresh_cycle(d, w->chain, &duration)))
    w->period = duration.refreshDuration;
  VK_LOG("Vulkan panel %d: %ux%u format %d images %u private capture %d period %llu ns\n",
         index, p->extent.width, p->extent.height, chosen, n, p->private_capture,
         (unsigned long long)w->period);
  return true;
}

static void close_targets(int index, DisplayPanel *p) {
  Window *w = &windows[index];
  VkDevice d = live->device;
  for (int i = 0; i < p->count; ++i) {
    vkDestroyImageView(d, p->targets[i].image.view, NULL);
    vkDestroySemaphore(d, p->targets[i].available, NULL);
    vkDestroySemaphore(d, p->targets[i].ready, NULL);
  }
  free(p->targets);
  vkDestroySemaphore(d, w->spare, NULL);
  if (w->chain) vkDestroySwapchainKHR(d, w->chain, NULL);
  if (w->surface) vkDestroySurfaceKHR(display.instance, w->surface, NULL);
  *w = (Window){0};
}

static bool open_panel(int index);

// Acquire before calculating placement, so even a resize between two
// callbacks cannot change the extent underneath a screenshot allocation.
int android_begin(int index, int *width, int *height, bool *changed) {
  Window *w = &windows[index];
  DisplayPanel *p = &display.panel[index];
  *changed = false;
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (w->stale) close_display();
    if (!w->chain) {
      *changed = true;
      if (!open_panel(index)) {
        close_display();
        return -1;
      }
    }
    uint32_t slot;
    // Do not wait indefinitely with the SurfaceHolder callback blocked.
    // Allow two refresh periods at the supported panels' 60 Hz.
    VkResult result = vkAcquireNextImageKHR(live->device, w->chain, 33333334ull,
                                            w->spare, VK_NULL_HANDLE, &slot);
    if (result == VK_TIMEOUT || result == VK_NOT_READY) {
      if (++w->timeouts <= 60) return 0;
      VK_LOG("pica: STOP Vulkan panel %d acquire timed out repeatedly\n", index);
      return -1;
    }
    w->timeouts = 0;
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR) {
      w->stale = true;
      continue;
    }
    if (result != VK_SUBOPTIMAL_KHR && !wsi_ok("acquire", result)) return -1;
    TEST(slot < (uint32_t)p->count);
    p->acquired = (int)slot;
    *width = p->extent.width;
    *height = p->extent.height;
    bool timing = w->period != 0;
    poll_window(w);
    if (timing && !w->period) *changed = true;
    return 1;
  }
  VK_LOG("pica: STOP Vulkan panel %d unavailable after recreation\n", index);
  return -1;
}

static void acquire_image(DisplayTarget *t) {
  transition(t->cmd, t->image, VK_IMAGE_LAYOUT_UNDEFINED,
             VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
}

static void release_target(DisplayTarget *t) {
  transition(t->cmd, t->image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0);
}

static bool present_target(int index, int slot, DisplayTarget *t) {
  Window *w = &windows[index];
  uint32_t image = slot;
  VkPresentTimeGOOGLE time = {w->next++, w->desired};
  w->desired = 0;
  VkPresentTimesInfoGOOGLE times = {.sType = VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE,
      .swapchainCount = 1, .pTimes = &time};
  VkPresentInfoKHR info = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
      .pNext = w->period ? &times : NULL, .waitSemaphoreCount = 1, .pWaitSemaphores = &t->ready,
      .swapchainCount = 1, .pSwapchains = &w->chain, .pImageIndices = &image};
  VkResult result = vkQueuePresentKHR(live->queue, &info);
  if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR) {
    w->stale = true;
    VK_LOG("Vulkan panel %d: recreating swapchain (%d)\n", index, result);
    return true;
  }
  // With identity pre-transform Android can report suboptimal permanently
  // on rotated panels. A valid frame still reached the presentation queue.
  return result == VK_SUBOPTIMAL_KHR || wsi_ok("present", result);
}
