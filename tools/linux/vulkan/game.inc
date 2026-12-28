// The Vulkan session owns its resources across guest restarts.
// The guest still supplies each record via the boundary, and the player still selects when
// to swap, scales to the panels and measures the KMS page flips.
static void (*play_callback)(void *);
static void *play_data;
#ifndef OKARINA_VK_DISPLAY
static GLuint panel[2][MaxPanelImages];
static int writing[2];
#endif
static bool in_flight, defer_idle, check_images, direct;
static uint32_t idle_records;
static unsigned upper_hits;
#ifndef PLUS_VULKAN
struct CpuRecord {
  double ms;
  int upper, lower, reused;
};
static CpuRecord work_cpu[FightRecords];
#endif
static uint32_t first_record;
#ifndef PLUS_VULKAN
static uint32_t last_record;
#endif
static unsigned frames, top_frames, bottom_frames, calls[2];

void with_game(void (*play)(void *), void *arg) {
#ifndef OKARINA_VK_DISPLAY
  if (!play_option("DUAL_SCREEN")) {
    fprintf(stderr, "renderer: GLES\n");
    play(arg);
    return;
  }
#endif
  TEST(!play_callback);
  play_callback = play;
  play_data = arg;
  dual = true;
#ifndef PLUS_VULKAN
  const bool fight = getenv("FULL_FIGHT") != nullptr;
  first_record = fight ? (getenv("LATE_FIGHT") ? 15301 : FightFirst) : 9901;
  last_record = fight ? FightLast : 10079;
  variant = getenv("VS_BENCH");
  TEST(variant && !strcmp(variant, "both"));
  read_guards();
#endif
#ifdef __ANDROID__
  // Native IDs index this session's stage pairs. A second Activity can
  // restore a different snapshot in the same process.
  reset_shaders();
#ifdef LIVE_CATALOG
  reset_intensity_programs();
#endif
  native_pairs.clear();
  for (auto &set : draw_sets)
    for (auto &entry : set.entries) entry.valid = false;
#endif
  TEST(run_native() == 0);
  dual = false;
  pica::quick_store = false;
  play_callback = nullptr;
  play_data = nullptr;
}

static void drain_game() {
  if (in_flight) {
    Measure measure(Drain);
    finish_top();
    in_flight = false;
  }
}

static bool panel_pixels(int screen, int slot, std::vector<uint8_t> &pixels) {
#ifdef OKARINA_VK_DISPLAY
  memcpy(pixels.data(), read_screen(screen, slot), pixels.size());
  return true;
#else
  return try_read_pixels(panel[screen][slot], Width, pixels.size() / (Width * 4), pixels);
#endif
}

#ifdef PLUS_VULKAN
bool live_lists() { return dual; }

void reset_game() {
  if (!dual) return;
  drain_game();
#ifdef OKARINA_VK_DISPLAY
  wait_display();
#else
  glFinish();
#endif
  // A failed first record can leave uploads and a partial screen pass.
  if (frames || buffers->frame->textures) play_clear_textures();
  debts.clear();
  shown[0] = shown[1] = -1;
#if defined(OKARINA_VK_DISPLAY) && !defined(__ANDROID__)
  lower_picture.reset();
#endif
  prefix_reads = panel_reads = 0;
  sources.clear();
  texture_pages.reset();
  meshes.new_store();
  used = end = 0;
  pixel_bytes = 0;
  memset(output, 0, sizeof output);
  memset(cropped, 0, sizeof cropped);
  frames = idle_records = top_frames = bottom_frames = upper_hits = 0;
  calls[0] = calls[1] = 0;
  pending = 0;
  drawing = -1;
}

static_assert(ScreenSlots == PanelState::slots);

void upload_panel(int screen, int slot, const uint8_t *rgba) {
  restore_panel(screen, slot, rgba);
}

const uint8_t *panel_address(int screen, int slot) {
  return output[screen][slot];
}

void describe_panels(PanelState &state) {
  state.ranges = debts;
  std::sort(state.ranges.begin(), state.ranges.end(),
            [](const Debt &a, const Debt &b) { return a.begin < b.begin; });
  for (int i = 0; i < 2; ++i)
    for (int j = 0; j < ScreenSlots && output[i][j]; ++j) {
      ++state.count[i];
      state.crop[i][j] = cropped[i][j];
    }
}

bool write_panels(FILE *f, const PanelState &state) {
  drain_game();
  std::vector<uint8_t> pixels;
  return state.write(f, [&](int i, int j, uint32_t n) {
    pixels.resize(n);
    return panel_pixels(i, j, pixels) &&
           fwrite(pixels.data(), 1, n, f) == n;
  });
}

void load_panels(PanelState &state, const uint8_t *address[2][ScreenSlots]) {
  debts.swap(state.ranges);
  for (int i = 0; i < 2; ++i)
    for (unsigned j = 0; j < state.count[i]; ++j) {
      output[i][j] = address[i][j];
      cropped[i][j] = state.crop[i][j];
    }
}
#endif

static void play_game(ReplayBuffers *b) {
#ifdef PLUS_VULKAN
  play_trace_live();
#endif
  configure(b);
  if (getenv("STAGE_MESH")) {
    TEST(!mixed && !refit);
    b->shadow = new uint8_t[b->capacity];
  }
  fprintf(stderr, "STAGE_MESH %d\n", int(b->shadow != nullptr));
  reuse_state = play_option("REUSE_STATE") != nullptr;
  state_table = play_option("STATE_TABLE") != nullptr;
  page_filter = play_option("TEXTURE_PAGES") != nullptr;
  TEST(!state_table || reuse_state);
  fprintf(stderr, "STATE_TABLE %d\n", state_table);
  TEST(!reuse_state || (native_keys && !compare_keys));
  pica::quick_store = play_option("QUICK_STORE") != nullptr;
  fprintf(stderr, "QUICK_STORE %d\n", pica::quick_store);
  stable = getenv("STABLE_MESH") != nullptr;
  section_times = getenv("PASS_TIMES") != nullptr;
  TEST(dual && early && !refit);
#ifndef OKARINA_VK_DISPLAY
  TEST(!shared_texture);
#endif
  overlap = play_option("OVERLAP") != nullptr;
  record_ahead = play_option("RECORD_AHEAD") != nullptr;
  TEST(!record_ahead || (overlap && keep_commands && play_option("SECOND_COMMAND")));
  fprintf(stderr, "RECORD_AHEAD %d\n", record_ahead);
  defer_idle = play_option("DEFER_IDLE") != nullptr;
  TEST(!defer_idle || overlap);
  check_images = getenv("BOSS_PATTERN") || getenv("VK_CHECK_IMAGES");
#ifdef OKARINA_VK_DISPLAY
  direct = true;
#else
  direct = play_option("DIRECT_PANEL") != nullptr;
#endif
  lower_cache.enabled = getenv("LOWER_CACHE") != nullptr;
  TEST(!lower_cache.enabled || (overlap && direct && !mixed));
  fprintf(stderr, "DEFER_IDLE %d\n", defer_idle);
#ifdef OKARINA_VK_DISPLAY
  VK_LOG("renderer: Vulkan dual display, overlap %d\n", overlap);
#else
  for (int i = 0; i < 2; ++i)
    for (int j = 0; j < panel_images(i); ++j) {
      export_screen(i, j, b);
      panel[i][j] = import_color(*b, i ? int(BottomHeight) : int(Height));
      TEST(panel[i][j]);
    }
  fprintf(stderr, "renderer: Vulkan dual DMA-BUF, player blit, overlap %d\n", overlap);
#endif
  play_callback(play_data);
  drain_game();
#ifdef OKARINA_VK_DISPLAY
  close_display();
#else
  glFinish();
#endif
  fprintf(stderr, "TEXTURE_PAGES %d skipped %u of %u\n", page_filter,
          skipped_scans, writes);
  fprintf(stderr, "REUSE_STATE %d hits %u of %u\n", reuse_state, state_hits,
          state_total);
#ifndef OKARINA_VK_DISPLAY
  for (int i = 0; i < 2; ++i)
    glDeleteTextures(panel_images(i), panel[i]);
#endif
  fprintf(stderr, "LOWER_CACHE %d hits %u of %u\n", lower_cache.enabled,
          lower_cache.hits, lower_cache.lookups);
  fprintf(stderr, "renderer: frames %u transfers %u %u calls %u %u\n", frames,
          top_frames, bottom_frames, calls[0], calls[1]);
  fprintf(stderr, "STABLE_MESH %d hits %u of %u\n", stable, upper_hits,
          top_frames);
#ifndef PLUS_VULKAN
  for (unsigned j = 0; j < frames && j < FightRecords; ++j) {
    auto &c = work_cpu[j];
    fprintf(stderr, "DRAWCPU %u %.5f %d %d %d\n", j + first_record, c.ms, c.upper,
            c.lower, c.reused);
  }
  if (section_times)
    for (unsigned j = 0; j < frames && j < FightRecords; ++j) {
      fprintf(stderr, "PASSES %u", j + first_record);
      for (auto v : sections[j])
        fprintf(stderr, " %.4f %.4f", v.wall, v.cpu);
      fprintf(stderr, "\n");
    }
#endif
#ifdef PLUS_VULKAN
  VK_LOG("Vulkan: colour reads %u prefix %u panel\n", prefix_reads, panel_reads);
  play_pixels.reset();
  pixel_bytes = 0;
  b->textures = nullptr;
#endif
  delete[] b->shadow;
  b->shadow = nullptr;
  buffers = nullptr;
}

int game_frame(Session *s, const uint8_t *record, uint32_t size, uint32_t k) {
  if (k == first_record && getenv("PIN_PAIR")) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(3, &set);
    TEST(!sched_setaffinity(0, sizeof set, &set));
    fprintf(stderr, "render: cpu 3\n");
  }
  if (!dual)
    return session_frame(s, record, size, k, nullptr);
#ifdef PLUS_VULKAN
  // Bound retained resources across scene changes. Evict only before the
  // first draw, never while a deferred screen is still using a slot.
  // Leave room for a full record of new materials, including changes
  // of sampler bias on an otherwise unchanged image.
  auto &scene = *buffers->frame;
  if (scene.textures > MaxTextures / 2 || buffers->states > RetainedMaterials ||
      sources.size() > 2048 || pixel_bytes > (32u << 20)) {
    drain_game();
    play_clear_textures();
#if defined(OKARINA_VK_DISPLAY) && !defined(__ANDROID__)
    lower_picture.reset();
#endif
    pixel_bytes = 0;
    sources.clear();
    texture_pages.reset();
  }
  if (!scene.textures) {
    // All four layout bindings must be valid even for an untextured draw.
    // The shader only declares and reads the actual PICA sampler units.
    static constexpr uint8_t black[4] = {};
    add_image({1, 1, scene_format::kNearestMipNearest, scene_format::kNearest, scene_format::kRepeat,
               scene_format::kRepeat, 0, 0, 0, 4}, black);
  }
  if (used > 1400 || end > buffers->capacity / 2u) {
    drain_game();
    meshes.new_store();
    used = end = 0;
  }
#else
  TEST(k == first_record + frames && k <= last_record);
#endif
  // Sample only the renderer. KMS presentation, the producer and the
  // audio thread are outside this interval. Log after the final flip.
#ifndef PLUS_VULKAN
  const double start_cpu = Measure::read().cpu;
#endif
  section = sections[frames % FightRecords];
  // With two banks the CPU can decode while the GPU reads the other
  // bank. expand() protects geometry from this frame and the last.
  // display_transfer waits before reusing commands or output images.
  if (!overlap) {
    drain_game();
#ifndef OKARINA_VK_DISPLAY
    glFinish();
#endif
  }
  begin_frame(buffers, k);
  // Geometry lifetimes and alternating uniforms use the submission
  // sequence. A record without draws must not age out a live mesh.
  if (defer_idle)
    buffers->frame->frame = k - idle_records;
  int rc = session_frame(s, record, size, k, nullptr, true);
  if (rc)
    return rc;
  TEST(!pending);
  if (!first_draw) {
    ++idle_records;
    if (overlap && !defer_idle)
      drain_game();
  }
  const uint8_t *initial[2] = {};
  for (int i = 0; i < 2; ++i) {
    if (!session_screen_loaded(s, i)) {
      shown[i] = -1;
      continue;
    }
    uint32_t rows;
    auto *address = session_screen(s, i, &rows);
    TEST(address && rows == (i ? 320u : 400u));
    shown[i] = screen_slot(i, address, &initial[i]);
    if (i && lower_cache.enabled)
      shown[i] = lower_cache.physical[shown[i]];
  }
  if (times.calls || lower.calls || initial[0] || initial[1]) {
    // Initial uploads also reuse command buffers. A normal draw has
    // already waited at display_transfer before recording commands.
    if (initial[0] || initial[1])
      drain_game();
    TEST(!in_flight);
    Measure measure(Queue);
    submit_screens(destination, shown, initial);
#ifndef OKARINA_VK_DISPLAY
    writing[0] = destination[0];
    writing[1] = destination[1];
#endif
    in_flight = true;
  }
#ifndef OKARINA_VK_DISPLAY
  // An idle record can still change FBINFO. Check both panels against
  // the last pending writes, even when this record submitted nothing.
  if (in_flight && (initial[0] || initial[1] || shown[0] == writing[0] ||
                    shown[1] == writing[1]))
    drain_game();
#endif
  if (check_images) {
    drain_game();
    // Read the two selected attachments before the final blit.
    // These runs provide no performance or audio measurements.
    for (int i = 0; i < 2; ++i) {
      if (shown[i] < 0) continue;
      const auto h = uint32_t(PanelHeight(i));
      std::vector<uint8_t> pixels(PanelWidth(i) * h * 4);
      TEST(panel_pixels(i, shown[i], pixels));
      if (direct) {
        // Match the transfer reference in display order. Both blit
        // paths replace the attachment alpha with one.
        const size_t stride = PanelWidth(i) * 4;
        for (unsigned y = 0; y < h / 2; ++y)
          std::swap_ranges(pixels.begin() + y * stride,
                           pixels.begin() + (y + 1) * stride,
                           pixels.begin() + (h - 1 - y) * stride);
        for (size_t j = 3; j < pixels.size(); j += 4)
          pixels[j] = 255;
      }
      uint64_t hash = 14695981039346656037ull;
      for (uint8_t value : pixels)
        hash = (hash ^ value) * 1099511628211ull;
      fprintf(stderr, "IMAGE %u %d %016llx\n", k, i, (unsigned long long)hash);
    }
  }
#ifndef PLUS_VULKAN
  work_cpu[frames] = {Measure::read().cpu - start_cpu, int(times.calls),
                      int(lower.calls), int(times.reused)};
#endif
  upper_hits += times.reused;
  ++frames;
  top_frames += times.calls != 0;
  bottom_frames += lower.calls != 0;
  calls[0] += times.calls;
  calls[1] += lower.calls;
  return 0;
}

uint32_t game_texture(int i, uint32_t *rows, uint32_t *width,
                      uint32_t *height) {
  if (!dual || !frames || shown[i] < 0)
    return 0;
  *rows = i ? 320 : 400;
  const bool half = PanelUnscaled || (shown[i] < ScreenSlots && cropped[i][shown[i]]);
  *width = half ? (PanelWidth(i) + 1) / 2 : PanelWidth(i);
  *height = PanelHeight(i);
#ifdef OKARINA_VK_DISPLAY
  return shown[i] + 1; // Zero means no picture. The slot stays with the renderer.
#else
  TEST(panel[i][shown[i]]);
  return panel[i][shown[i]];
#endif
}

#ifdef OKARINA_VK_DISPLAY
#ifndef __ANDROID__
void compare_lower(bool enable) {
  enable = enable && !lower_cache.enabled;
  if (enable != track_lower) lower_picture.reset();
  track_lower = enable;
}

uint64_t lower_content() { return lower_picture.picture(shown[1]); }
#endif

bool compose(int index, const Composition &picture) {
  uint32_t rows, width, height;
  if (!game_texture(index, &rows, &width, &height)) return false;
  auto transfer = picture;
  transfer.average = shown[index] < ScreenSlots && cropped[index][shown[index]] == 2;
  return compose_screen(index, shown[index], width, &transfer);
}
bool flip(int index) { return flip_screen(index); }
void release_display() { if (dual) close_display(); }
void wait_game() {
  if (!dual) return;
  drain_game();
  wait_display();
}
#endif

#ifdef PLUS_VULKAN
const char *copy_colour(uint8_t *vram, uint32_t src, uint32_t bytes,
                        uint32_t dst, uint32_t out_bytes, bool gaps) {
  auto overlaps = [](uint32_t a, uint32_t n, uint32_t lo, uint32_t hi) {
    return a < hi && uint64_t(a) + n > lo;
  };
  if (pending && overlaps(dst, out_bytes, pending, active.end()))
    return "writing a pending Vulkan colour attachment";
  if (pending && overlaps(src, bytes, pending, active.end()) &&
      copied_draws != buffers->frame->draws) {
    if (active.unknown)
      return "reading unknown Vulkan colour alpha";
    drain_game();
    auto *pixels = read_prefix(drawing, first_draw);
    tile_colour(vram + (pending - pica::kVramPhysical), pixels, active.width, active.height,
                PanelWidth(drawing), PanelHeight(drawing), PanelUnscaled);
    invalidate(pending, active.end() - pending);
    copied_draws = buffers->frame->draws;
    ++prefix_reads;
  }
  for (size_t i = 0; i < debts.size();) {
    auto d = debts[i];
    if (!overlaps(src, bytes, d.begin, d.end) &&
        !(gaps && overlaps(dst, out_bytes, d.begin, d.end))) {
      ++i;
      continue;
    }
    if (d.slot < 0)
      return "reading a recycled Vulkan colour attachment";
    if (d.image.unknown)
      return "reading unknown Vulkan colour alpha";
    // Complete even an early submission before copying the panel.
    drain_game();
    if (destination[d.screen] == d.slot) {
      const uint8_t *initial[2] = {};
      submit_screens(destination, shown, initial);
      finish_top();
      destination[0] = destination[1] = submitted = -1;
    }
    std::vector<uint8_t> pixels(PanelState::bytes(d.screen));
    TEST(panel_pixels(d.screen, d.slot, pixels));
    std::vector<uint8_t> tiled(d.image.end() - d.image.base);
    tile_colour(tiled.data(), reinterpret_cast<const uint32_t *>(pixels.data()),
                d.image.width, d.image.height, PanelWidth(d.screen), PanelHeight(d.screen), PanelUnscaled);
    memcpy(vram + (d.begin - pica::kVramPhysical),
           tiled.data() + (d.begin - d.image.base), d.end - d.begin);
    debts[i] = debts.back();
    debts.pop_back();
    invalidate(d.begin, d.end - d.begin);
    ++panel_reads;
  }
  return nullptr;
}
#endif
