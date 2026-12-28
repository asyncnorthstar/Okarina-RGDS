// Test only the Vulkan side of the handoff. Recycle the same slot ring
// without requiring DRM or an Android surface. Consume each binary signal.
static VkExtent2D target_extent;

static bool open_targets(int index, DisplayPanel *p) {
  // Exercise Android surfaces without TRANSFER_SRC as well as readable
  // targets. Both must produce the same grab and shot composition.
  p->private_capture = index == 1;
  VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (!p->private_capture) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  p->extent = target_extent;
  for (int i = 0; i < DisplaySlots; ++i) {
    DisplayTarget *t = &p->targets[i];
    t->image = make_image(live->device, resources.mem, p->extent.width, p->extent.height,
                          usage, 1, display.format, 0);
    VkSemaphoreCreateInfo create = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    CHECK(vkCreateSemaphore(live->device, &create, NULL, &t->ready));
  }
  return true;
}

static void close_targets(int index, DisplayPanel *p) {
  (void)index;
  for (int i = 0; i < DisplaySlots; ++i) {
    vkDestroySemaphore(live->device, p->targets[i].ready, NULL);
    release_image(live->device, p->targets[i].image);
  }
}

static int acquire_target(int index) {
  static int next[2];
  return next[index]++ % DisplaySlots;
}

static void acquire_image(DisplayTarget *t) {
  transition(t->cmd, t->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
}

static void release_target(DisplayTarget *t) { (void)t; }

static bool present_target(int index, int slot, DisplayTarget *t) {
  TEST(t == &display.panel[index].targets[slot]);
  VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
  VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                          .waitSemaphoreCount = 1, .pWaitSemaphores = &t->ready,
                          .pWaitDstStageMask = &stage};
  CHECK(vkQueueSubmit(live->queue, 1, &submit, VK_NULL_HANDLE));
  return true;
}
