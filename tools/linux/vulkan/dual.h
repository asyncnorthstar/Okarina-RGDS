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
#ifdef LIVE_CATALOG
typedef struct {
  Image colour;
  VkFramebuffer fb;
  int active, width, strip;
} DialoguePanel;
#endif
static struct {
#ifdef LIVE_CATALOG
  DialoguePanel dialogue[2][ScreenSlots];
  Image dialogue_depth[2];
#endif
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

#ifdef LIVE_CATALOG
// Allocate a second colour image only for addresses that receive an
// overlay. Both passes use the same render pass and attachment formats.
static void make_dialogue_panel(DrawContext *ctx, const VkPhysicalDeviceMemoryProperties *mem,
                                int i, DialoguePanel *p) {
  VkExtent2D e = dialogue_extent(i);
  VkDevice d = ctx->device;
  if (!screens.dialogue_depth[i].image)
    screens.dialogue_depth[i] = make_image(d, mem, e.width, e.height,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 1, VK_FORMAT_D24_UNORM_S8_UINT, 0);
  p->colour = make_image(d, mem, e.width, e.height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, VK_FORMAT_R8G8B8A8_UNORM, 0);
  VkImageView views[] = {p->colour.view, screens.dialogue_depth[i].view};
  VkFramebufferCreateInfo fc = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
      .renderPass = ctx->render->renderPass, .attachmentCount = 2, .pAttachments = views,
      .width = e.width, .height = e.height, .layers = 1};
  CHECK(vkCreateFramebuffer(d, &fc, NULL, &p->fb));
}
#endif

static void destroy_screens(VkDevice device) {
  vkDestroyFramebuffer(device, screens.bottom_fb, NULL);
  for (int i = 0; i < 2; ++i) {
#ifdef LIVE_CATALOG
    for (int j = 0; j < panel_images(i); ++j) {
      DialoguePanel *p = &screens.dialogue[i][j];
      vkDestroyFramebuffer(device, p->fb, NULL);
      release_image(device, p->colour);
    }
    release_image(device, screens.dialogue_depth[i]);
#endif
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
#ifdef LIVE_CATALOG
    screens.dialogue[i][slot[i]].active = 0;
#endif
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

#ifdef LIVE_CATALOG
// Panel saves and GX reads use the original attachment dimensions. Reduce
// on demand only. The retained display image remains at its full resolution.
static void reduce_dialogue(VkCommandBuffer c, int i, int slot) {
  DialoguePanel *p = &screens.dialogue[i][slot];
  Image im = screens.output[i][slot];
  VkExtent2D e = dialogue_extent(i);
  transition(c, p->colour, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
             VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
  // Only a partial HUD preserves columns of the original scene. An
  // all-UI pass may never have written the smaller attachment at all.
  transition(c, im, p->strip ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
             VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
  const int width = p->strip ? p->strip : (int)e.width;
  const int columns = width * p->width / (int)e.width;
  VkImageBlit blit = {
      .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .srcOffsets = {{0, 0, 0}, {width, e.height, 1}},
      .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .dstOffsets = {{0, 0, 0}, {columns, PanelHeight(i), 1}}};
  vkCmdBlitImage(c, p->colour.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im.image,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
  transition(c, p->colour, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
             VK_ACCESS_SHADER_READ_BIT);
  transition(c, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
             VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
}
#endif
