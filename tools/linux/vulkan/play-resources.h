// Device resources for a free play session. Uploads use their own staging
// space and command buffer. The frame fence may still belong to an older
// submission, so the upload never resets it.
enum { UploadBytes = 8 << 20, UploadChunk = 64 };
typedef struct {
  const VkPhysicalDeviceMemoryProperties *mem;
  Image *src;
  VkDescriptorImageInfo *images;
  VkDescriptorSetLayout layout;
  VkDescriptorPool pool;
  uint32_t staging, bytes, queued;
  Texture pending[UploadChunk];
  VkImageMemoryBarrier barriers[UploadChunk];
  VkFence upload_fence;
  int uploading;
  VkBuffer readback;
  VkDeviceMemory cached;
  void *pixels;
  struct {
    State state;
    VkPipeline pipelines[2];
  } cache[MaxDraws];
  int count;
  unsigned uploaded, bindings;
} Resources;
static Resources resources;

// Staging and command buffer 2 are private to the upload until this
// fence signals. The transfer barrier orders subsequent draws on the
// same queue, so the CPU can record them while the upload is running.
static void wait_upload(void) {
  if (!resources.uploading) return;
  PLAY_START(wait);
  CHECK(vkWaitForFences(live->device, 1, &resources.upload_fence, VK_TRUE, 30000000000ull));
  CHECK(vkResetFences(live->device, 1, &resources.upload_fence));
  PLAY_END(UploadWait, wait);
  resources.uploading = 0;
}

static void record_uploads(void) {
  if (!resources.queued) return;
  PLAY_START(record);
  copy_textures(live->cmd[2], live->buffer, resources.queued,
                resources.pending, resources.barriers);
  PLAY_END(UploadRecord, record);
  resources.queued = 0;
}

static void flush_uploads(void) {
  if (!resources.bytes)
    return;
  VkCommandBuffer command = live->cmd[2];
  record_uploads();
  CHECK(vkEndCommandBuffer(command));
  VkSubmitInfo info = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                       .commandBufferCount = 1,
                       .pCommandBuffers = &command};
  TEST(!resources.uploading);
  submit_graphics(&info, resources.upload_fence);
  resources.uploading = 1;
  resources.bytes = 0;
}

static uint32_t stage_pixels(const uint8_t *pixels, size_t size) {
  TEST(size && size <= UploadBytes);
  if (resources.bytes + size > UploadBytes)
    flush_uploads();
  VkCommandBuffer command = live->cmd[2];
  if (!resources.bytes) {
    wait_upload();
    VkCommandBufferBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vkResetCommandBuffer(command, 0));
    CHECK(vkBeginCommandBuffer(command, &begin));
  }
  uint32_t offset = resources.staging + resources.bytes;
  memcpy(live->out.mapped + offset, pixels, size);
  resources.bytes += size;
  return offset;
}

void play_upload(int id, const uint8_t *pixels, size_t size) {
  TEST(id >= 0 && id < MaxTextures);
  Texture t = scene.t[id];
  t.offset = stage_pixels(pixels, size);
  // A descriptor may refer to this view before the transfer is flushed.
  if (resources.queued == UploadChunk) record_uploads();
  unsigned i = resources.queued++;
  resources.pending[i] = t;
  resources.barriers[i] = create_texture(live->device, resources.mem, t,
                                         resources.src, resources.images, id);
  ++resources.uploaded;
}

#ifdef PLUS_HUD
// Append only to unused cells. The same image may already be bound by an
// older frame or have another copy in this batch. Order both uses before
// changing its layout, and finish the transfer before the next draw.
void play_upload_region(int id, const uint8_t *pixels, int x, int y, int w, int h, int create) {
  TEST(id >= 0 && id < scene.textures);
  Texture t = scene.t[id];
  TEST(t.texel_bytes == 4 && !t.hi && x >= 0 && y >= 0 && w > 0 && h > 0 &&
       x + w <= t.w && y + h <= t.h);
  VkBufferImageCopy copy = {
      .bufferOffset = stage_pixels(pixels, (size_t)w * h * 4),
      .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .imageOffset = {x, y, 0},
      .imageExtent = {w, h, 1}};
  record_uploads();
  VkCommandBuffer cmd = live->cmd[2];
  VkImageMemoryBarrier barrier;
  if (create) {
    barrier = create_texture(live->device, resources.mem, t, resources.src, resources.images, id);
    ++resources.uploaded;
  } else {
    barrier = (VkImageMemoryBarrier){
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = resources.src[id].image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  }
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
  vkCmdCopyBufferToImage(cmd, live->buffer, barrier.image, barrier.newLayout, 1, &copy);
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       0, 0, NULL, 0, NULL, 1, &barrier);
}
#endif

void play_material(int slot, State state, const int tex[3], const float bias[3]) {
  TEST(slot == live->out.states && slot < MaxMaterials && scene.textures);
  Draw *d = &seq.materials[slot];
  d->state = state;
  if (use_instances(state)) play_instance_shader(state.program, 0);
  memcpy(d->tex, tex, sizeof d->tex);
#ifdef LIVE_CATALOG
  memcpy(d->sampler_bias, bias, sizeof d->sampler_bias);
#else
  (void)bias;
#endif
  bind_material(live->device, resources.pool, resources.layout, live->buffer, d,
                resources.images, live->sets, slot, 0, 1);
  live->pipelines[slot] = live->pipelines[slot + MaxMaterials] = VK_NULL_HANDLE;
  ++live->out.states;
  ++resources.bindings;
}

// The generated list uses the same lookup as a live miss. A changed
// shader gets a separate program id, even with identical fixed state.
static VkPipeline *pipeline_slot(State state, int packed, int create) {
  int j = 0;
  while (j < resources.count &&
         memcmp(&resources.cache[j].state, &state, sizeof state))
    ++j;
  if (j == resources.count) {
    if (!create) return NULL;
    TEST(j < MaxDraws);
    resources.cache[j].state = state;
    ++resources.count;
  }
  return &resources.cache[j].pipelines[packed];
}

static VkPipeline prepare_state(State state, int packed) {
  VkPipeline *cached = pipeline_slot(state, packed, 1);
  play_cost(*cached ? PipelineHit : PipelineMiss, 0);
  if (!*cached) {
    if (getenv("VK_CAPTURE_RECIPES"))
      save_recipe(state, packed);
    learn_state(state, packed);
    *cached = make_pipeline(live->device, live->layout, live->render->renderPass,
                            state, 0, packed ? live->out.packed_stride : 0, VK_NULL_HANDLE);
  }
  return *cached;
}

#ifdef PLAY_PREPARE
void play_progress(unsigned done, unsigned total, int stages);
// Finish all stage and slot allocation on the render thread before
// workers take immutable references to shader words. Each slot has
// exactly one writer. No submissions or guest draws until the join.
#include <pthread.h>
typedef struct {
  State state;
  int packed;
  VkPipeline *slot;
  VkShaderModule vertex;
} BootJob;
typedef struct {
  BootJob *jobs;
  const uint16_t *order;
  unsigned ordered, total, next, done;
} BootQueue;

static void *build_boot(void *data) {
  BootQueue *q = data;
  for (;;) {
    unsigned i = __atomic_fetch_add(&q->next, 1, __ATOMIC_RELAXED);
    if (i >= q->total || play_cancelled()) return NULL;
    if (!q->jobs) {
      play_compile_stage(i);
    } else {
      BootJob *job = &q->jobs[i < q->ordered ? q->order[i] : i];
      VkPipeline pipeline = make_pipeline(live->device, live->layout, live->render->renderPass,
                                          job->state, 0, job->packed ? live->out.packed_stride : 0,
                                          job->vertex);
      // Warm Mesa without using a live slot. No command has referenced this handle.
      if (job->slot)
        *job->slot = pipeline;
      else
        vkDestroyPipeline(live->device, pipeline, NULL);
    }
    __atomic_fetch_add(&q->done, 1, __ATOMIC_RELAXED);
  }
}

// Join the shader workers before any pipeline worker reads their SPIR-V.
static void run_boot_queue(BootQueue *queue, unsigned count) {
  double update = now();
  play_progress(0, queue->total, !queue->jobs);
  pthread_t workers[4];
  for (unsigned i = 0; i < count; ++i)
    TEST(!pthread_create(&workers[i], NULL, build_boot, queue));
  unsigned done = 0;
  while (done < queue->total && !play_cancelled()) {
    struct timespec delay = {0, 20000000};
    nanosleep(&delay, NULL);
    done = __atomic_load_n(&queue->done, __ATOMIC_RELAXED);
    if (done && done < queue->total && now() - update >= 200) {
      play_progress(done, queue->total, !queue->jobs);
      update = now();
    }
  }
  for (unsigned i = 0; i < count; ++i)
    TEST(!pthread_join(workers[i], NULL));
}

// Group vertex modules by the address of their immutable SPIR-V. The
// table belongs to this queue only. Overflow uses the live creation path.
static void build_pipelines(BootQueue *queue, unsigned workers) {
  const uint32_t *code[32];
  VkShaderModule modules[32];
  unsigned count = 0;
  for (unsigned i = 0; i < queue->total && !play_cancelled(); ++i) {
    BootJob *job = &queue->jobs[i];
    size_t bytes;
    const uint32_t *words = play_spirv(job->state.program, 0, use_instances(job->state), &bytes);
    unsigned j = 0;
    while (j < count && code[j] != words) ++j;
    if (j == count) {
      if (count == sizeof code / sizeof *code) continue;
      code[j] = words;
      modules[j] = make_module(live->device, words, bytes);
      ++count;
    }
    job->vertex = modules[j];
  }
  if (!play_cancelled()) run_boot_queue(queue, workers);
  for (unsigned j = 0; j < count; ++j)
    vkDestroyShaderModule(live->device, modules[j], NULL);
}

static void prepare_boot(void) {
  if (play_cancelled()) return;
  double start = now();
#ifdef LIVE_CATALOG
  play_progress(0, 0, 1);
  const BootRecipe *recipes;
  unsigned learned;
  unsigned built = load_catalog(&recipes, live->out.packed_stride != 0, &learned);
  const unsigned resident = built < 768 ? built : 768;
  if (!getenv("VK_CAPTURE_RECIPES")) built = append_intensity_jobs(&recipes);
#else
#include "recipes.inc"
  const unsigned built = sizeof recipes / sizeof *recipes;
#ifdef PLAY_RESIDENT_COUNT
  const unsigned resident = PLAY_RESIDENT_COUNT;
#else
  const unsigned resident = built;
#endif
  const unsigned learned = load_shaders();
#endif
  const int capture = getenv("VK_CAPTURE_RECIPES") != NULL;
  const unsigned total = capture ? resident : built + learned;
  if (!total) {
    start_learning();
    return;
  }
  TEST(resident <= built && resident + learned <= MaxDraws);
  const int parallel = play_option("VK_PARALLEL_BOOT") != NULL;
  const int queued = !capture && (parallel || resident < built);
  const int defer = queued && parallel;
  BootJob *jobs = queued ? calloc(total, sizeof *jobs) : NULL;
  TEST(!queued || jobs);
#ifdef LIVE_CATALOG
  // Give the workers different materials first on a cold driver cache.
  // Keep the original order for slot allocation and learned promotions.
  uint16_t *order = defer && built <= UINT16_MAX ? malloc(built * sizeof *order) : NULL;
  unsigned first = 0;
#endif
  unsigned work = 0;
  double update = start;
  // During deferred registration the number of shader misses is still
  // unknown. Keep the materials screen until the first queue is ready.
  if (!defer) play_progress(0, total, queued);
  for (unsigned i = 0; i < total && !play_cancelled(); ++i) {
    State state;
    int packed;
    if (i < built) {
      const BootRecipe *r = &recipes[i];
      state = r->state;
#ifdef LIVE_CATALOG
      if (!*r->program) {
        if (order) order[first++] = (uint16_t)i;
        *r->program = play_boot_shader(r->vertex, r->fragment, NULL, 0, defer);
      }
      state.program = *r->program;
#else
      state.program = play_boot_shader(r->vertex, r->fragment, r->words, r->count, defer);
#endif
      packed = r->packed;
    } else {
      state = learned_state(i - built, &packed);
      if (!live->out.packed_stride) packed = 0;
    }
    if (use_instances(state)) play_instance_shader(state.program, defer);
    if (queued) {
      if (!defer && now() - update >= 200) {
        play_progress(i + 1, total, 1);
        update = now();
      }
      // Both layouts fit in one state entry. Keep the second handle when
      // warming a variant of a resident state (Kokiri, 12-vulkan.md).
      VkPipeline *slot = pipeline_slot(state, packed, i < resident || i >= built);
      if (i >= built) {
        // A live draw may have learned a transient recipe last time.
        // Promote its queued job instead of compiling the variant twice.
        unsigned j = 0;
        for (; j < work; ++j) {
          if (jobs[j].packed == packed && !memcmp(&jobs[j].state, &state, sizeof state)) {
            TEST(!jobs[j].slot || jobs[j].slot == slot);
            jobs[j].slot = slot;
            break;
          }
        }
        if (j < work) continue;
      }
      jobs[work++] = (BootJob){state, packed, slot, VK_NULL_HANDLE};
      play_cost(PipelineMiss, 0);
      continue;
    }
    prepare_state(state, packed);
    if (now() - update >= 200 && i + 1 < total) {
      play_progress(i + 1, total, 0);
      update = now();
    }
  }
#ifdef LIVE_CATALOG
  release_catalog();
#endif
  if (queued && !play_cancelled()) {
    BootQueue queue = {.jobs = jobs, .total = work};
#ifdef PLAY_BOOT_ORDER
    // Built jobs keep their indices even when promoted. Extra learned jobs
    // follow them and are outside the generated permutation.
    TEST(work >= built && sizeof boot_order / sizeof *boot_order == built);
    queue.order = boot_order;
    queue.ordered = built;
#elif defined(LIVE_CATALOG)
    if (order) {
      complete_boot_order(order, first, built);
      queue.order = order;
      queue.ordered = built;
    }
#endif
    const char *limit = getenv("VK_BOOT_WORKERS");
    unsigned count = !parallel ? 1 : (limit && !strcmp(limit, "2") ? 2 :
                                     limit && !strcmp(limit, "3") ? 3 : 4);
    unsigned stages = play_stage_jobs();
    if (stages) {
      BootQueue shaders = {.total = stages};
      run_boot_queue(&shaders, count);
    }
    if (!play_cancelled()) build_pipelines(&queue, count);
  }
  if (resident < built && queued) {
    unsigned transient = 0;
    for (unsigned i = 0; i < work; ++i) transient += !jobs[i].slot;
    VK_LOG("Vulkan: %u jobs, %u transient, %u learned\n",
            work, transient, learned);
  }
#ifdef LIVE_CATALOG
  free(order);
#endif
  free(jobs);
  if (play_cancelled()) return;
  unsigned completed = queued ? work : total;
  play_progress(completed, completed, 0);
  if (play_cancelled()) return;
  start_learning();
  store_shaders();
  VK_LOG("Vulkan: %d states prepared in %.2f ms\n", resources.count, now() - start);
}
#endif

static void prepare_pipelines(int first) {
  for (int i = first; i < scene.draws; ++i) {
    int packed = live->out.packed[i];
    int slot = seq.slot[i];
    VkPipeline *pipeline = &live->pipelines[slot + packed * MaxMaterials];
    if (*pipeline)
      continue;
    *pipeline = prepare_state(seq.materials[slot].state, packed);
  }
}

// DisplayTransfer has not selected a panel slot yet. Replay the immutable
// prefix into the private framebuffer with the same clear and depth pass.
// The normal recording still draws the whole list, including later draws.
// Only the upload command is borrowed. Allocate on the first read.
const uint32_t *read_prefix(int screen, int first) {
  flush_uploads();
  wait_upload();
  prepare_pipelines(first);
  if (!resources.readback)
    resources.readback = cached_buffer(live->device, resources.mem, &resources.cached,
                                       &resources.pixels);
  VkCommandBuffer c = live->cmd[2];
  VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkResetCommandBuffer(c, 0));
  CHECK(vkBeginCommandBuffer(c, &begin));
  VkRenderPassBeginInfo render = *live->render;
  if (screen) {
    render.framebuffer = screens.bottom_fb;
    render.renderArea.extent = (VkExtent2D){PanelWidth(1), BottomHeight};
  }
  vkCmdBeginRenderPass(c, &render, VK_SUBPASS_CONTENTS_INLINE);
  draw_range(live, c, first, scene.draws, 1, 0, 0);
  vkCmdEndRenderPass(c);
  Image image = screens.colour[screen];
  transition(c, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
             VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
             VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
             VK_ACCESS_TRANSFER_READ_BIT);
  VkBufferImageCopy copy = {
      .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
      .imageExtent = {PanelWidth(screen), PanelHeight(screen), 1}};
  vkCmdCopyImageToBuffer(c, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         resources.readback, 1, &copy);
  VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                          .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
  vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                       0, 1, &host, 0, NULL, 0, NULL);
  CHECK(vkEndCommandBuffer(c));
  VkSubmitInfo info = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                       .commandBufferCount = 1, .pCommandBuffers = &c};
  submit_graphics(&info, VK_NULL_HANDLE);
  wait_graphics();
  VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
                               .memory = resources.cached, .size = VK_WHOLE_SIZE};
  CHECK(vkInvalidateMappedMemoryRanges(live->device, 1, &range));
  return resources.pixels;
}

// Only between records, after draining the last frame. No recorded command
// referencing the old descriptor sets can be reused after this point.
void play_clear_textures(void) {
  // After a STOP the first screen may have gone to the queue without
  // the final submission and its fence. A load can reuse its descriptors.
  if (sent >= 0) wait_graphics();
  sent = -1;
  screens.recorded[0] = screens.recorded[1] = VK_NULL_HANDLE;
  flush_uploads();
  wait_upload();
  TEST(direct_panel);
  for (int i = 0; i < 2; ++i)
    for (int j = 0; j < 2; ++j)
      recordings[i][j].count = 0;
  CHECK(vkResetDescriptorPool(live->device, resources.pool, 0));
  live->out.states = 0;
  release_samplers(live->device);
  for (int i = 0; i < scene.textures; ++i)
    release_image(live->device, resources.src[i]);
  release_texture_blocks(live->device);
  scene.textures = 0;
}

static void end_resources(void) {
  flush_uploads();
  wait_graphics();
  vkDestroyFence(live->device, resources.upload_fence, NULL);
  if (resources.readback) {
    vkUnmapMemory(live->device, resources.cached);
    vkDestroyBuffer(live->device, resources.readback, NULL);
    vkFreeMemory(live->device, resources.cached, NULL);
  }
  for (int i = 0; i < resources.count; ++i)
    for (int j = 0; j < 2; ++j)
      vkDestroyPipeline(live->device, resources.cache[i].pipelines[j], NULL);
  VK_LOG("Vulkan: %u uploads, %u materials, %d pipeline states\n",
          resources.uploaded, resources.bindings, resources.count);
}
