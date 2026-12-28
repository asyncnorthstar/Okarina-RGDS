// Linux exports only the final, rotated display images. KMS holds each
// allocation until its replacement has reached the panel.
#include "vulkan_kms.h"

static bool open_targets(int index, DisplayPanel *p) {
  if (!vulkan_kms_size(index, &p->extent.width, &p->extent.height)) return false;
  const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
  if (!can_export(display.instance, display.gpu, usage, format, p->extent)) {
    format = VK_FORMAT_R8G8B8A8_UNORM;
    TEST(can_export(display.instance, display.gpu, usage, format, p->extent));
  }
  TEST(!display.format || format == display.format);
  display.format = format;
  for (int i = 0; i < DisplaySlots; ++i) {
    DisplayTarget *t = &p->targets[i];
    t->image = make_image(live->device, resources.mem, p->extent.width, p->extent.height,
                          usage, 1, format, 1);
    ReplayBuffers out = {0};
    export_linear(live->device, t->image, &out, p->extent.width, format);
    bool ok = vulkan_kms_register(index, i, out.fd, out.pitch, out.offset,
                                  format == VK_FORMAT_B8G8R8A8_UNORM);
    close(out.fd);
    if (!ok) return false;
    t->ready = make_signal(display.instance, display.gpu, live->device);
  }
  return true;
}

static void close_targets(int index, DisplayPanel *p) {
  vulkan_kms_release(index);
  for (int i = 0; i < DisplaySlots; ++i) {
    vkDestroySemaphore(live->device, p->targets[i].ready, NULL);
    release_image(live->device, p->targets[i].image);
  }
}

static int acquire_target(int index) {
  return vulkan_kms_acquire(index);
}

static void acquire_image(DisplayTarget *t) {
  if (t->submitted)
    ownership(t->cmd, t->image.image, live->family, 1);
  else
    transition(t->cmd, t->image, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
               VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
}

static void release_target(DisplayTarget *t) {
  ownership(t->cmd, t->image.image, live->family, 0);
}

static bool present_target(int index, int slot, DisplayTarget *t) {
  return vulkan_kms_present(index, slot, signal_fd(t->ready));
}
