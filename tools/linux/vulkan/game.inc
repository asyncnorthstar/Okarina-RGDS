// The Vulkan session owns its resources across guest restarts.
// The guest still supplies each record via the boundary, and the player still selects when
// to swap, scales to the panels and measures the KMS page flips.
static void (*play_callback)(void *);
static void *play_data;
static bool in_flight, defer_idle, check_images, direct;
static uint32_t idle_records;
static unsigned upper_hits;
struct TrialRecord {
  uint32_t frame;
  double cpu;
  int upper, lower, reused;
};
static bool trial;
static std::vector<TrialRecord> work_cpu;
static unsigned frames, top_frames, bottom_frames, calls[2];

void with_game(void (*play)(void *), void *arg) {
  TEST(!play_callback);
  play_callback = play;
  play_data = arg;
  dual = true;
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
  memcpy(pixels.data(), read_screen(screen, slot), pixels.size());
  return true;
}

bool live_lists() { return dual; }

void reset_game() {
  if (!dual) return;
  drain_game();
  wait_display();
  // A failed first record can leave uploads and a partial screen pass.
  if (frames || buffers->frame->textures) play_clear_textures();
  debts.clear();
  shown[0] = shown[1] = -1;
#ifndef __ANDROID__
  lower_picture.reset();
#endif
  prefix_reads = panel_reads = 0;
  sources.clear();
#ifdef LIVE_CATALOG
  if (letters) letters->pages.clear();
#endif
  texture_pages.reset();
  meshes.new_store();
  used = end = 0;
  pixel_bytes = retained_bytes = 0;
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

static void play_game(ReplayBuffers *b) {
  play_trace_live();
  configure(b);
  count_gpu = getenv("COUNT_GPU") != nullptr;
  if (count_gpu) discover_clients();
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
  pica::quick_store = play_option("QUICK_STORE") != nullptr;
  fprintf(stderr, "QUICK_STORE %d\n", pica::quick_store);
  stable = getenv("STABLE_MESH") != nullptr;
  section_times = getenv("PASS_TIMES") != nullptr;
  trial = section_times || getenv("VK_TRIAL");
  work_cpu.clear();
  if (trial) work_cpu.reserve(FightRecords);
  TEST(dual && early && !refit);
  overlap = play_option("OVERLAP") != nullptr;
  record_ahead = play_option("RECORD_AHEAD") != nullptr;
  TEST(!record_ahead || (overlap && keep_commands && play_option("SECOND_COMMAND")));
  fprintf(stderr, "RECORD_AHEAD %d\n", record_ahead);
  defer_idle = play_option("DEFER_IDLE") != nullptr;
  TEST(!defer_idle || overlap);
  check_images = getenv("BOSS_PATTERN") || getenv("VK_CHECK_IMAGES");
  direct = true;
  lower_cache.enabled = getenv("LOWER_CACHE") != nullptr;
  TEST(!lower_cache.enabled || (overlap && direct && !mixed));
  fprintf(stderr, "DEFER_IDLE %d\n", defer_idle);
  VK_LOG("renderer: Vulkan dual display, overlap %d\n", overlap);
#if defined(LIVE_CATALOG) && defined(PLAY_PREPARE)
  if (const char *romfs = play_option("OKARINA_ROMFS"); romfs && *romfs) {
    letters = std::make_unique<Dialogue>();
    load_dialogue_font(letters->font);
  }
#endif
  play_callback(play_data);
  drain_game();
  close_display();
  fprintf(stderr, "TEXTURE_PAGES %d skipped %u of %u\n", page_filter,
          skipped_scans, writes);
  fprintf(stderr, "REUSE_STATE %d hits %u of %u\n", reuse_state, state_hits,
          state_total);
  fprintf(stderr, "LOWER_CACHE %d hits %u of %u\n", lower_cache.enabled,
          lower_cache.hits, lower_cache.lookups);
  fprintf(stderr, "renderer: frames %u transfers %u %u calls %u %u\n", frames,
          top_frames, bottom_frames, calls[0], calls[1]);
  fprintf(stderr, "STABLE_MESH %d hits %u of %u\n", stable, upper_hits,
          top_frames);
  for (size_t j = 0; j < work_cpu.size(); ++j) {
    auto &c = work_cpu[j];
    fprintf(stderr, "DRAWCPU %u %.5f %d %d %d\n", c.frame, c.cpu, c.upper, c.lower, c.reused);
    if (section_times) {
      fprintf(stderr, "PASSES %u", c.frame);
      for (auto v : sections[j])
        fprintf(stderr, " %.4f %.4f", v.wall, v.cpu);
      fprintf(stderr, "\n");
    }
  }
  VK_LOG("Vulkan: colour reads %u prefix %u panel\n", prefix_reads, panel_reads);
#ifdef LIVE_CATALOG
  if (letters) {
    VK_LOG("Vulkan: dialogue 64x64 uploads %u display passes %u %u at %dx%d %dx%d\n",
           letters->uploads, letters->passes[0], letters->passes[1],
           dialogue_sizes.height[0], dialogue_sizes.width[0],
           dialogue_sizes.height[1], dialogue_sizes.width[1]);
#ifdef PLUS_HUD
    VK_LOG("Vulkan: HUD uploads %u pages 0x%x strips %u\n", hud_uploads, hud_pages, hud_strips);
    hud_uploads = hud_pages = hud_strips = 0;
#endif
    letters.reset();
  }
#endif
  play_pixels.reset();
  pixel_bytes = retained_bytes = 0;
  b->textures = nullptr;
  delete[] b->shadow;
  b->shadow = nullptr;
  buffers = nullptr;
}

int game_frame(Session *s, const uint8_t *record, uint32_t size, uint32_t k) {
  if (!frames && getenv("PIN_PAIR")) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(3, &set);
    TEST(!sched_setaffinity(0, sizeof set, &set));
    fprintf(stderr, "render: cpu 3\n");
  }
  TEST(dual);
  // Bound retained resources across scene changes. Evict only before the
  // first draw, never while a deferred screen is still using a slot.
  // Leave room for a full record of new materials, including changes
  // of sampler bias on an otherwise unchanged image.
  auto &scene = *buffers->frame;
  if (scene.textures > MaxTextures / 2 || buffers->states > RetainedMaterials ||
      sources.size() > 2048 || pixel_bytes > (32u << 20)) {
    drain_game();
    play_clear_textures();
#ifndef __ANDROID__
    lower_picture.reset();
#endif
    pixel_bytes = retained_bytes = 0;
    sources.clear();
#ifdef LIVE_CATALOG
    if (letters) letters->pages.clear();
#endif
    texture_pages.reset();
  }
  if (!scene.textures) {
#ifdef PLUS_HUD
    // The texture cache can turn over while the mesh cache stays live.
    // Item coordinates depend on the order in which cells were uploaded.
    for (unsigned i = 0; i < used; ++i)
      if (table[i].layout == hud_art::Items) ++table[i].generation;
    item_pages.clear();
#endif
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
  // Sample only the renderer. KMS presentation, the producer and the
  // audio thread are outside this interval. Log after the final flip.
  const double start_cpu = trial ? Measure::read().cpu : 0;
  if (trial) TEST(work_cpu.size() < FightRecords);
  if (section_times) {
    section = sections[work_cpu.size()];
    std::fill_n(section, StageCount, Stamp{});
  }
  // With two banks the CPU can decode while the GPU reads the other
  // bank. expand() protects geometry from this frame and the last.
  // display_transfer waits before reusing commands or output images.
  if (!overlap) {
    drain_game();
  }
  begin_frame(buffers, k);
  if (count_gpu) {
    drain_game();
    wait_display();
    sample_gpu(nullptr, 0);
  }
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
  if (destination[0] >= 0 || destination[1] >= 0 || initial[0] || initial[1]) {
    // Initial uploads also reuse command buffers. A normal draw has
    // already waited at display_transfer before recording commands.
    if (initial[0] || initial[1])
      drain_game();
    TEST(!in_flight);
    Measure measure(Queue);
    submit_screens(destination, shown, initial);
    in_flight = true;
  }
  if (count_gpu) {
    drain_game();
    sample_gpu("frame", 0);
  }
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
  if (trial)
    work_cpu.push_back({k, Measure::read().cpu - start_cpu, times.calls,
                        lower.calls, times.reused});
  if (profile) {
    fprintf(stderr, "DRAWPROFILE %u", k);
    for (auto v : elapsed)
      fprintf(stderr, " %.4f %.4f", v.wall, v.cpu);
    fprintf(stderr, " %d %zu\n", pairs, decoded);
  }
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
  return shown[i] + 1; // Zero means no picture. The slot stays with the renderer.
}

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

static void finish_panel(int screen, int slot) {
  // Complete even an early submission before copying the panel.
  drain_game();
  if (destination[screen] == slot) {
    const uint8_t *initial[2] = {};
    submit_screens(destination, shown, initial);
    finish_top();
    destination[0] = destination[1] = submitted = -1;
  }
}

static std::vector<uint8_t> tiled_colour(const Debt &d, const std::vector<uint8_t> &pixels) {
  std::vector<uint8_t> tiled(d.image.end() - d.image.base);
  tile_colour(tiled.data(), reinterpret_cast<const uint32_t *>(pixels.data()),
              d.image.width, d.image.height, PanelWidth(d.screen), PanelHeight(d.screen), PanelUnscaled);
  return tiled;
}

static std::vector<uint8_t> read_colour(const Debt &d) {
  finish_panel(d.screen, d.slot);
  std::vector<uint8_t> pixels(PanelState::bytes(d.screen));
  TEST(panel_pixels(d.screen, d.slot, pixels));
  ++panel_reads;
  return tiled_colour(d, pixels);
}

static void resolve_colour(uint8_t *vram, size_t i, const std::vector<uint8_t> &tiled) {
  const auto &d = debts[i];
  memcpy(vram + (d.begin - pica::kVramPhysical),
         tiled.data() + (d.begin - d.image.base), d.end - d.begin);
  invalidate(d.begin, d.end - d.begin);
  debts[i] = debts.back();
  debts.pop_back();
}

static void upload_bgr(int screen, int slot, const uint8_t *dst) {
  const uint8_t *initial[2] = {};
  initial[screen] = dst;
  int slots[2] = {slot, slot};
  submit_screens(destination, slots, initial);
  finish_top();
  destination[0] = destination[1] = submitted = -1;
}

// A direct guest write changes the BGR destination, not the tiled colour
// source of a DisplayTransfer. Update every resident alias in record order,
// including panels that FBINFO is not currently showing.
void framebuffer_written(uint8_t *vram, const uint8_t *dst, uint32_t bytes,
                         const pica::TextureCopy *copy) {
  if (!dual || !bytes) return;
  const uintptr_t begin = uintptr_t(dst), end = begin + bytes;
  const uint32_t gap = copy && (copy->flags & 4) ? (copy->out_dim >> 16) * 16 : 0;
  const uint32_t line = gap ? (copy->out_dim & 0xffff) * 16 : 0;
  for (int i = 0; i < 2; ++i) {
    const int rows = i ? 320 : 400;
    for (int j = 0; j < ScreenSlots && output[i][j]; ++j) {
      const auto *bgr = output[i][j];
      const uintptr_t base = uintptr_t(bgr), limit = base + rows * 240 * 3;
      if (end <= base || begin >= limit) continue;

      const bool cached = i && lower_cache.enabled;
      if (cached) TEST(j < 2);
      const int slot = cached ? lower_cache.physical[j] : j;
      finish_panel(i, slot);
      std::vector<uint8_t> pixels, tiled;
      auto read_once = [&] {
        if (!pixels.empty()) return;
        pixels.resize(PanelState::bytes(i));
        TEST(panel_pixels(i, slot, pixels));
        ++panel_reads;
      };
      // A retained colour image must not start returning the new BGR
      // bytes on later GX reads. Preserve its original samples first.
      for (size_t n = 0; n < debts.size();) {
        auto &d = debts[n];
        if (d.screen != i || d.slot != slot) {
          ++n;
        } else if (d.image.unknown) {
          d.slot = -1;
          ++n;
        } else {
          read_once();
          if (tiled.size() != d.image.end() - d.image.base) tiled = tiled_colour(d, pixels);
          resolve_colour(vram, n, tiled);
        }
      }
      if (cached) lower_cache.physical[j] = j;
#ifndef __ANDROID__
      if (i && track_lower) lower_picture.invalidate(j);
#endif
      if (!gap && begin <= base && end >= limit) {
        cropped[i][j] = 0;
        upload_bgr(i, j, bgr);
        continue;
      }

      // Guest memory may still contain the pre-draw picture. Patch only
      // the written channels in attachment order, retaining every other
      // sample, including gaps in a strided TextureCopy.
      read_once();
      const int w = PanelWidth(i), h = PanelHeight(i);
      const bool half = cropped[i][j] == 1 || (PanelUnscaled && !cropped[i][j]);
      const int visible = half ? (w + 1) / 2 : w;
      for (int y = 0; y < h; ++y) {
        const int row = (2 * (h - 1 - y) + 1) * rows / (2 * h);
        const uintptr_t row_begin = base + row * 240 * 3;
        if (row_begin >= end || row_begin + 240 * 3 <= begin) continue;
        for (int x = 0; x < visible; ++x) {
          const int col = (2 * x + 1) * 240 / (2 * visible);
          const int offset = 3 * (row * 240 + col);
          for (int c = 0; c < 3; ++c) {
            const uintptr_t p = base + offset + c;
            if (p >= begin && p < end && (!gap || (p - begin) % (line + gap) < line))
              pixels[4 * (y * w + x) + 2 - c] = bgr[offset + c];
          }
        }
      }
      restore_panel(i, j, pixels.data());
    }
  }
}

static void transfer_empty(const pica::Transfer &t, uint32_t src, uint8_t *vram,
                           uint8_t *dst, int screen, int slot, uint8_t crop_mode) {
  const uint32_t bytes = t.in_w * t.in_h * 4;
  // A previous pass can still own some or all of the source. Overlay
  // those ranges on a private copy so partial clears survive and unknown
  // alpha never becomes authoritative in VRAM. DisplayTransfer reads RGB.
  const auto *source = vram + (src - pica::kVramPhysical);
  std::vector<uint8_t> merged;
  for (size_t i = 0; i < debts.size();) {
    const auto &d = debts[i];
    if (d.screen == screen && d.slot == slot && d.begin == src && d.end == src + bytes &&
        d.image.base == src && d.image.width == t.in_w) {
      // The destination still owns every sample, even at higher resolutions.
      cropped[screen][slot] = crop_mode;
#ifndef __ANDROID__
      if (screen && track_lower)
        lower_picture.transfer(slot, crop_mode);
#endif
      return;
    }
    auto begin = std::max(src, d.begin), end = std::min(src + bytes, d.end);
    if (begin >= end) {
      ++i;
      continue;
    }
    if (d.slot < 0) {
      VK_LOG("pica: STOP Vulkan DisplayTransfer reading a recycled colour attachment\n");
      exit(1);
    }
    if (merged.empty())
      merged.assign(source, source + bytes);
    auto tiled = read_colour(d);
    memcpy(merged.data() + (begin - src), tiled.data() + (begin - d.image.base), end - begin);
    if (d.screen == screen && d.slot == slot && !d.image.unknown) {
      // Preserve the original alpha before recycling this destination.
      resolve_colour(vram, i, tiled);
    } else
      ++i;
  }
  pica::display_transfer(t, merged.empty() ? source : merged.data(), dst);
  drain_game();
  // The CPU transfer already applied crop or downsampling. Upload its
  // BGR result after any recorded passes, even if FBINFO selects another slot.
  cropped[screen][slot] = 0;
#ifndef __ANDROID__
  if (screen && track_lower)
    lower_picture.transfer(slot, 0);
#endif
  upload_bgr(screen, slot, dst);
  for (auto &d : debts)
    if (d.screen == screen && d.slot == slot)
      d.slot = -1;
}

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
    auto tiled = read_colour(d);
    resolve_colour(vram, i, tiled);
  }
  return nullptr;
}
