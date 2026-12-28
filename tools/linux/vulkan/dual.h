#pragma once

// Two independent render targets and the RGB screens that survive until the
// next DisplayTransfer. Each screen alternates between two guest addresses.
// A guest address can point to a retained physical lower image.
#ifndef BOSS_GAME
enum { MaxPanelImages = 2 };
static int panel_images(int screen) {
  (void)screen;
  return 2;
}
#else
int panel_images(int screen) {
#ifdef PLUS_VULKAN
  (void)screen;
  return ScreenSlots;
#else
  return screen && getenv("LOWER_CACHE") ? MaxPanelImages : 2;
#endif
}
#endif
static struct {
  Image colour[2], bottom_depth, output[2][MaxPanelImages];
  VkFramebuffer bottom_fb, fb[2][MaxPanelImages];
  VkCommandBuffer recorded[2];
  uint32_t scratch;
} screens;

static void create_screens(DrawContext *ctx,
                           const VkPhysicalDeviceMemoryProperties *mem,
                           Image upper, VkFramebufferCreateInfo fc,
                           uint32_t scratch) {
  VkDevice device = ctx->device;
  screens.scratch = scratch;
  screens.colour[0] = upper;
  VkImageUsageFlags usage =
      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
#ifdef PLUS_VULKAN
  usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
#endif
  screens.colour[1] = make_image(device, mem, PanelWidth(1), BottomHeight, usage, 1,
                                 VK_FORMAT_R8G8B8A8_UNORM, 0);
  screens.bottom_depth = make_image(device, mem, PanelWidth(1), BottomHeight,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                    1, VK_FORMAT_D24_UNORM_S8_UINT, 0);
  VkImageView upper_depth = fc.pAttachments[1];
  VkImageView views[] = {screens.colour[1].view, screens.bottom_depth.view};
  fc.width = PanelWidth(1);
  fc.height = BottomHeight;
  fc.pAttachments = views;
  CHECK(vkCreateFramebuffer(device, &fc, NULL, &screens.bottom_fb));

  for (int i = 0; i < 2; ++i) {
    fc.width = PanelWidth(i);
    fc.height = PanelHeight(i);
    for (int j = 0; j < panel_images(i); ++j) {
      screens.output[i][j] =
          make_image(device, mem, fc.width, fc.height,
                     usage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                         VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     1, VK_FORMAT_R8G8B8A8_UNORM, 0);
      VkImageView pair[] = {screens.output[i][j].view,
                            i ? screens.bottom_depth.view : upper_depth};
      fc.pAttachments = pair;
      CHECK(vkCreateFramebuffer(device, &fc, NULL, &screens.fb[i][j]));
    }
  }
}

static void destroy_screens(VkDevice device) {
  vkDestroyFramebuffer(device, screens.bottom_fb, NULL);
  for (int i = 0; i < 2; ++i) {
    for (int j = 0; j < panel_images(i); ++j) {
      vkDestroyFramebuffer(device, screens.fb[i][j], NULL);
      release_image(device, screens.output[i][j]);
    }
  }
  release_image(device, screens.bottom_depth);
  release_image(device, screens.colour[1]);
}

static void transition(VkCommandBuffer cmd, Image image, VkImageLayout old,
                       VkImageLayout next, VkPipelineStageFlags src,
                       VkAccessFlags from, VkPipelineStageFlags dst,
                       VkAccessFlags to) {
  VkImageMemoryBarrier barrier = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      .srcAccessMask = from,
      .dstAccessMask = to,
      .oldLayout = old,
      .newLayout = next,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = image.image,
      .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  vkCmdPipelineBarrier(cmd, src, dst, 0, 0, NULL, 0, NULL, 1, &barrier);
}

// Before the first transfer to an address, expand its saved BGR8 at the
// same nearest scale as the other screens. No replay reference is used.
static void initial_screen(DrawContext *ctx, int slot[2],
                           const uint8_t *initial[2], int rgba) {
  VkCommandBuffer c = ctx->cmd[0];
  VkCommandBufferBeginInfo begin = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkResetCommandBuffer(c, 0));
  CHECK(vkBeginCommandBuffer(c, &begin));
  for (int i = 0; i < 2; ++i) {
    if (!initial[i])
      continue;
    const uint8_t *bgr = initial[i];
    int w = PanelWidth(i), h = PanelHeight(i);
    unsigned offset = i * Width * Height * 4;
    uint8_t *out = (uint8_t *)ctx->pixels + offset;
    if (rgba) {
      // A Vulkan savestate already holds every sample in attachment order.
      memcpy(out, initial[i], w * h * 4);
    } else {
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          const int row = h - 1 - y;
          const int sy = (2 * row + 1) * (i ? 320 : 400) / (2 * h);
          const int sx = PanelUnscaled ? x % 240 : (2 * x + 1) * 240 / (2 * w);
          const uint8_t *p = bgr + 3 * (sy * 240 + sx);
          *out++ = p[2];
          *out++ = p[1];
          *out++ = p[0];
          *out++ = 255;
        }
    }
    Image im = screens.output[i][slot[i]];
    transition(c, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
               0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy copy = {
        .bufferOffset = screens.scratch + offset,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {w, h, 1}};
    vkCmdCopyBufferToImage(c, ctx->buffer, im.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    transition(c, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
  }
  CHECK(vkEndCommandBuffer(c));
}
