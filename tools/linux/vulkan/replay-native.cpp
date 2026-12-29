#include "replay-native.h"
#include "play-vertices.h"
#include "hud-atlas.h"
#include "play-draw-state.h"
#ifdef LIVE_CATALOG
#include "play-intensity.h"
#include "dialogue.h"
#endif
#ifdef PLUS_HUD
#include "play-hud.h"
#endif
#include "game.h"
#include "panel-state.h"
#include "play-groups.h"
#ifndef __ANDROID__
#include "lower-picture.h"
#endif
#include <memory>
#include <span>
#include <sched.h>
#include "gpu-profile.h"
#include "replay.h"
#include "kept.h"
#include "targets.h"
#include "texture.h"
#include <unistd.h>
#include <algorithm>
#include <bitset>
#include <string>
#include <vector>
#include <time.h>

namespace boss {
ReplayBuffers *buffers;
bool dual;
static ReplayTimes lower;
static int first_draw;
static bool early;
static bool overlap, record_ahead;
static void drain_game();
static int submitted;
static const uint8_t *output[2][ScreenSlots];
static int destination[2], shown[2];
static uint8_t cropped[2][ScreenSlots];
#ifndef __ANDROID__
static LowerPicture lower_picture;
static bool track_lower;
#endif

static int screen_slot(int screen, const uint8_t *address,
                       const uint8_t **initial) {
  for (int slot = 0; slot < ScreenSlots; ++slot) {
    auto &held = output[screen][slot];
    if (held == address)
      return slot;
    if (!held) {
      held = address;
      if (initial)
        *initial = address;
      return slot;
    }
  }
  VK_LOG("pica: STOP Vulkan framebuffer slots exhausted for screen %d\n", screen);
  exit(1);
}
static int drawing = -1;
static double now() {
  timespec t;
  TEST(!clock_gettime(CLOCK_MONOTONIC, &t));
  return t.tv_sec * 1000. + t.tv_nsec / 1e6;
}
// Draw markers require a syscall on the Plus. Keep diagnostic passes
// separate from all replay timings.
static bool profile;
enum Phase {
  FrameTime,
  Geometry,
  ConfigVS,
  Textures,
  Catalogue,
  Pack,
  Decode,
  Submit,
  Phases
};
struct Stamp {
  double wall, cpu;
  void split(Phase phase);
};
static Stamp elapsed[Phases];
static int pairs;
static size_t decoded;
static Stamp stamp() {
  if (!profile)
    return {};
  timespec t;
  TEST(!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t));
  return {now(), t.tv_sec * 1000. + t.tv_nsec / 1e6};
}
void Stamp::split(Phase phase) {
  if (!profile)
    return;
  auto t = stamp();
  elapsed[phase].wall += t.wall - wall;
  elapsed[phase].cpu += t.cpu - cpu;
  *this = t;
}
// One pair of clocks per pass boundary. Keep per-draw profiling off.
enum Stage { Drain, Record, Queue, Retain, StageCount };
static Stamp sections[FightRecords][StageCount];
static Stamp *section = sections[0];
static bool section_times;
struct Measure {
  Stage stage;
  Stamp start{};
  static Stamp read() {
    timespec t;
    TEST(!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t));
    return {now(), t.tv_sec * 1000. + t.tv_nsec / 1e6};
  }
  Measure(Stage s) : stage(s) {
    if (section_times)
      start = read();
  }
  ~Measure() {
    if (!section_times)
      return;
    auto stop = read();
    section[stage].wall += stop.wall - start.wall;
    section[stage].cpu += stop.cpu - start.cpu;
  }
};
static ReplayTimes times;

static uint32_t pending;
static Colour active;
static std::vector<Debt> debts;
static int copied_draws;
static unsigned prefix_reads, panel_reads;
static int rebuilt, vertices;
static bool mixed, keep_commands, refit;
static int refitted;
static int indexed_draws, saved_vertices, packed_vertices, packed_draws;
static kept::Cache meshes;

struct Mesh {
  pica::Attribute attr[12];
  uint32_t count, offset, length, generation, last, index;
  bool packed;
  hud_art::Page layout;
#ifdef PLUS_HUD
  unsigned item_page;
#endif
};
static Mesh table[2048];
static bool stable;
static uint32_t previous_mesh[2][MaxDraws];
static uint32_t used, end;
struct Source {
  pica::TexUnit t;
  int id;
};
static std::vector<Source> sources;
static constexpr size_t PixelLimit = 64u << 20;
static std::unique_ptr<uint8_t[]> play_pixels;
static size_t pixel_bytes, retained_bytes;
#ifdef LIVE_CATALOG
static bool white_rgb[MaxTextures], display_layer[MaxTextures];
#ifdef PLUS_HUD
struct HudSource {
  hud_art::Page page;
  int image;
};
static HudSource artwork[MaxTextures];
static std::vector<hud_art::ItemPage> item_pages;
static unsigned hud_uploads, hud_pages, hud_strips;
static float hud_right[MaxDraws];
#endif
static std::unique_ptr<Dialogue> letters;
#endif
static int reserve_image(Texture t, size_t bytes, bool overlay) {
  auto &s = *buffers->frame;
  TEST(s.textures < MaxTextures && bytes <= PixelLimit - pixel_bytes);
  if (!play_pixels) play_pixels.reset(new (std::nothrow) uint8_t[PixelLimit]);
  TEST(play_pixels);
  // Count every upload against the GPU budget. Font codes and HUD
  // source IDs identify overlays. Reuse their scratch bytes after staging.
  t.offset = int(retained_bytes);
  if (!overlay) retained_bytes += bytes;
  pixel_bytes += bytes;
  buffers->textures = play_pixels.get();
  int id = s.textures++;
  s.t[id] = t;
#ifdef LIVE_CATALOG
  display_layer[id] = overlay;
#ifdef PLUS_HUD
  artwork[id] = {hud_art::None, -1};
#endif
  white_rgb[id] = false;
#endif
  return id;
}

static int add_image(Texture t, std::span<const uint8_t> pixels, bool overlay = false) {
  int id = reserve_image(t, pixels.size(), overlay);
  if (!overlay) {
    auto *dst = play_pixels.get() + buffers->frame->t[id].offset;
    if (dst != pixels.data()) memcpy(dst, pixels.data(), pixels.size());
#ifdef LIVE_CATALOG
    white_rgb[id] = t.texel_bytes == 4 && intensity::white(pixels);
#endif
  }
  PLAY_START(beginCost);
  play_upload(id, pixels.data(), pixels.size());
  PLAY_END(UploadCost, beginCost);
  return id;
}
static int refreshes;
static bool page_filter;
// A bit remains set for the lifetime of the renderer. A positive result
// still requires the exact byte-range test, including all decoded levels.
static std::bitset<1 << 20> texture_pages;
static unsigned writes, skipped_scans;

static bool may_touch_texture(uint32_t addr, uint32_t size) {
  const uint64_t last = (uint64_t(addr) + size - 1) >> 12;
  if (last >= texture_pages.size())
    return true;
  for (uint32_t page = addr >> 12; page <= last; ++page)
    if (texture_pages[page])
      return true;
  return false;
}

static void add_source(const pica::TexUnit &t, int id) {
  if (page_filter) {
    const uint64_t last = (uint64_t(t.addr) + t.bytes - 1) >> 12;
    TEST(t.bytes && last < texture_pages.size());
    for (uint32_t page = t.addr >> 12; page <= last; ++page)
      texture_pages[page] = true;
  }
  sources.push_back({t, id});
}

static void invalidate(uint32_t addr, uint32_t size) {
  meshes.written(addr, size);
  ++writes;
  if (page_filter && !may_touch_texture(addr, size)) {
    ++skipped_scans;
    return;
  }
  for (auto &s : sources)
    if (s.id >= 0 && addr < uint64_t(s.t.addr) + s.t.bytes &&
        s.t.addr < uint64_t(addr) + size)
      s.id = -1;
}

void written(uint32_t addr, uint32_t size) {
  if (!buffers || !size)
    return;
  if (pending && addr < active.end() && uint64_t(addr) + size > pending) {
    VK_LOG("pica: STOP write %08x+%x into pending Vulkan colour %08x\n",
            addr, size, pending);
    exit(1);
  }
  replace_range(debts, addr, size);
  invalidate(addr, size);
}

static int wrap(int w) {
  TEST(w == pica::kWrapRepeat || w == pica::kWrapMirror ||
       w == pica::kWrapEdge);
  return w == pica::kWrapRepeat   ? scene_format::kRepeat
         : w == pica::kWrapMirror ? scene_format::kMirror
                                  : scene_format::kClamp;
}

// Reuse a texture only if its sampling state and every decoded mip match.
// Free play can also upload a previously unseen image.
static int texture(const pica::TexUnit &t, const uint8_t *src,
                   size_t *hint, const char *&failure) {
  auto same = [&](const Source &s) {
    auto &a = s.t;
    return a.addr == t.addr && a.format == t.format && a.width == t.width &&
           a.height == t.height && a.levels == t.levels &&
           a.min_level == t.min_level && a.min_linear == t.min_linear &&
           a.mag_linear == t.mag_linear && a.mip_linear == t.mip_linear &&
           a.wrap_s == t.wrap_s && a.wrap_t == t.wrap_t;
  };
  // Keep indices, never pointers into the growing source vector. A write
  // invalidates id in place, including sources reached through this hint.
  if (hint && *hint < sources.size()) {
    const auto &s = sources[*hint];
    if (s.id >= 0 && same(s))
      return s.id;
  }
  auto found = std::find_if(sources.begin(), sources.end(), same);
  if (hint)
    *hint = found - sources.begin();
  if (found != sources.end() && found->id >= 0)
    return found->id;
  const int min = t.min_linear ? (t.mip_linear ? scene_format::kLinearMipLinear
                                               : scene_format::kLinearMipNearest)
                               : (t.mip_linear ? scene_format::kNearestMipLinear
                                               : scene_format::kNearestMipNearest);
  int texel = 4;
  if (play_alpha && (t.format == pica::kTexA4 || t.format == pica::kTexA8)) texel = 1;
  if (play_rgba4 && t.format == pica::kTexRGBA4) texel = 2;
  Texture key = {int(t.width),
                 int(t.height),
                 min,
                 t.mag_linear ? scene_format::kLinear : scene_format::kNearest,
                 wrap(t.wrap_s),
                 wrap(t.wrap_t),
                 int(t.min_level),
                 int(t.levels) - 1,
                 0,
                 texel,
  };
#ifdef LIVE_CATALOG
  if (letters && t.format == pica::kTexA4 && t.width == 256 && t.height == 256 &&
      t.levels == 1 && t.bytes == 256 * 256 / 2) {
    Dialogue::Page page;
    if (letters->font.identify(src, page.codes)) {
      key.w = key.h = 1024;
      key.min = scene_format::kLinearMipNearest;
      key.mag = scene_format::kLinear;
      page.id = letters->find(*buffers->frame, key, page);
      if (page.id < 0) {
        size_t bytes = key.w * key.h * texel;
        if (buffers->frame->textures >= MaxTextures || bytes > PixelLimit - pixel_bytes) {
          failure = "dialogue texture cache exhausted";
          return -1;
        }
        auto *dst = play_pixels.get() + retained_bytes;
        letters->atlas.render(letters->font, page.codes, dst, texel);
        page.id = add_image(key, {dst, bytes}, true);
        letters->pages.push_back(page);
        ++letters->uploads;
      }
      if (found == sources.end()) add_source(t, page.id);
      else found->id = page.id;
      return page.id;
    }
  }
#endif
  PLAY_START(tDecodeCost);
  auto decode = stamp();
  size_t size = 0;
  for (uint32_t j = 0; j < t.levels; ++j)
    size += (t.width >> j) * (t.height >> j) * texel;
  // Decode into the unused tail. Only a miss commits the bytes. A match
  // must still be possible when the cache is too full to hold another copy.
  std::unique_ptr<uint8_t[]> scratch;
  if (size > PixelLimit - pixel_bytes) {
    scratch.reset(new (std::nothrow) uint8_t[size]);
    if (!scratch) {
      failure = "texture scratch allocation failed";
      return -1;
    }
  }
  std::span<uint8_t> pixels(scratch ? scratch.get() : play_pixels.get() + retained_bytes, size);
  uint32_t off = 0;
  size_t at = 0;
  for (uint32_t j = 0; j < t.levels; ++j) {
    auto w = t.width >> j, h = t.height >> j;
    const auto bytes = pica::texture_bytes(t.format, w, h);
    auto result = pica::TexResult::kOk;
    if (texel == 1)
      result = pica::texture_alpha(t.format, w, h, src + off, t.bytes - off,
                                   pixels.data() + at, true);
    else if (texel == 2)
      result = pica::texture_rgba4(w, h, src + off, t.bytes - off,
                                   pixels.data() + at, true);
    else if (t.format == pica::kTexRGBA8 && bytes && off + bytes <= t.bytes)
      decode_colour(pixels.data() + at, src + off, w, h);
    else
      result = pica::texture_decode(t.format, w, h, src + off, t.bytes - off,
                                    pixels.data() + at, true);
    if (result != pica::TexResult::kOk) return -1;
    off += bytes;
    at += w * h * texel;
  }
  decode.split(Decode);
  PLAY_END(DecodeCost, tDecodeCost);
  decoded += pixels.size();
  ++refreshes;
  for (int id = 0; id < buffers->frame->textures; ++id) {
#ifdef LIVE_CATALOG
    if (display_layer[id]) continue;
#endif
    const auto &image = buffers->frame->t[id];
    key.offset = image.offset;
    if (memcmp(&key, &image, sizeof key))
      continue;
    const auto *old = buffers->textures + image.offset;
    // Successive framebuffer copies can share many rows of padding.
    // Reject a changed centre quickly. A hit still requires every byte.
    const size_t mid = pixels.size() / 2;
    if (mid >= 64 && memcmp(pixels.data() + mid, old + mid, 64))
      continue;
    if (memcmp(pixels.data(), old, pixels.size()))
      continue;
    if (found == sources.end())
      add_source(t, id);
    else
      found->id = id;
    return id;
  }
  if (buffers->frame->textures >= MaxTextures || size > PixelLimit - pixel_bytes) {
    failure = "texture cache exhausted";
    return -1;
  }
  const int id = add_image(key, pixels);
#ifdef PLUS_HUD
  if (letters) artwork[id].page = hud_art::identify(t, src);
#endif
  if (found == sources.end()) add_source(t, id);
  else found->id = id;
  return id;
}

#ifdef PLUS_HUD
// Keep the small original for non-HUD draws. The original texture ID
// includes both decoded pixels and sampler state. Its lifetime and
// invalidation rules apply to the derived image as well.
static int hud_image(int source, const pica::TexUnit &t, const uint8_t *data,
                     const char *&failure) {
  auto &entry = artwork[source];
  if (entry.image >= 0)
    return entry.image;
  const auto &page = hud_art::pages[entry.page];
  Texture key = buffers->frame->t[source];
  key.w = page.width;
  key.h = page.height;
  key.texel_bytes = 4;
  const size_t size = size_t(key.w) * key.h * 4;
  if (buffers->frame->textures >= MaxTextures || size > PixelLimit - pixel_bytes) {
    failure = "HUD texture cache exhausted";
    return -1;
  }
  const Texture &original = buffers->frame->t[source];
  const auto *pixels = buffers->textures + original.offset;
  auto *dst = play_pixels.get() + retained_bytes;
  // Only a packed 4444 source needs a second decode for the RGBA sheet.
  if (original.texel_bytes != 4 && hud_art::packed(entry.page)) {
    if (size + size_t(t.width) * t.height * 4 > PixelLimit - retained_bytes) {
      failure = "HUD texture scratch exhausted";
      return -1;
    }
    if (pica::texture_decode(t.format, t.width, t.height, data, t.bytes, dst + size, true) !=
        pica::TexResult::kOk) {
      failure = "HUD texture decode";
      return -1;
    }
    pixels = dst + size;
  }
  if (entry.page == hud_art::Field)
    hud_map::render(pixels, dst);
  else {
    hud_art::assemble(page, hud_art::cells, hud_art::art,
                      hud_art::packed(entry.page) ? pixels : nullptr, dst);
    for (unsigned i = page.first; i < page.first + page.count; ++i) {
      const auto &c = hud_art::cells[i];
      if (c.offset != hud_art::from_source) continue;
      auto *out = dst + 4 * ((page.height - c.top - c.h * hud_art::scale) * page.width + c.left);
      hud_art::soft_filter(pixels, page.w, page.h, c.x, c.y, c.w, c.h, out, page.width * 4);
    }
  }
  entry.image = add_image(key, {dst, size}, true);
  ++hud_uploads;
  hud_pages |= 1u << entry.page;
  return entry.image;
}

// Select one image for the whole draw. Prefer a complete hit, then a page
// with room for all missing cells. Old descriptors and UVs remain valid.
static int item_image(int source, const hud_art::ItemSet &used) {
  using namespace hud_art;
  size_t selected = item_pages.size();
  size_t missing = used.size() + 1;
  for (size_t i = 0; i < item_pages.size(); ++i) {
    const auto &p = item_pages[i];
    if (p.source != source) continue;
    size_t add = (used & ~p.present).count();
    if (!add) return int(i);
    if (add < missing && p.layout.count + add <= p.capacity()) {
      selected = i;
      missing = add;
    }
  }
  const Texture &original = buffers->frame->t[source];
  const auto *pixels = buffers->textures + original.offset;
  auto *dst = play_pixels.get() + retained_bytes;
  if (selected == item_pages.size()) {
    ItemPage page(source, used.count());
    Texture key = original;
    key.w = page.layout.width;
    key.h = page.layout.height;
    const size_t size = size_t(key.w) * key.h * 4;
    if (buffers->frame->textures >= MaxTextures || size > PixelLimit - pixel_bytes) return -1;
    page.image = reserve_image(key, size, true);
    // Charge the full image but only stage its bordered source and the
    // cells actually used. Even the largest draw fits in small transfers.
    constexpr Layout copy{item_sheet, item_sheet, item_border, item_border, 0, 0};
    assemble(copy, nullptr, nullptr, pixels, dst);
    play_upload_region(page.image, dst, 0, key.h - item_border, item_border, item_border, true);
    item_pages.push_back(page);
    ++hud_uploads;
    hud_pages |= 1u << Items;
  }
  auto &page = item_pages[selected];
  constexpr int pitch = item_pitch;
  for (unsigned slot = 0; slot < used.size(); ++slot) {
    if (!used[slot] || page.present[slot]) continue;
    const auto &c = page.append(slot);
    memset(dst, 0, 4 * pitch * pitch);
    soft_filter(pixels, item_sheet, item_sheet, c.x, c.y, c.w, c.h, dst + 4 * (pitch + 1), 4 * pitch);
    play_upload_region(page.image, dst, c.left - 1, page.layout.height - (c.top - 1) - pitch,
                       pitch, pitch, false);
  }
  return int(selected);
}
#endif

static int match_sources(const char *vert, const char *frag) {
  return play_shader(vert, frag);
}

static bool direct_vertex_uniforms;

// Cache shader generation inputs separately from uniform values.
struct VertexKey {
  uint64_t program;
  uint32_t entry, outputs;
  uint8_t mapping[pica::kShaderOutputs], position[4];
};
struct VertexSource {
  VertexKey key;
  std::string source;
  uint32_t inputs;
};
static std::vector<VertexSource> vertex_sources;

static uint32_t vertex_key(const pica::Gpu &gpu, const pica::VshConfig &v,
                           uint32_t *inputs, uint32_t &vertex) {
  VertexKey key{};
  key.program = gpu.vsh_program_hash();
  key.entry = v.entry;
  key.outputs = v.outputs;
  memcpy(key.mapping, v.out_reg, sizeof key.mapping);
  memcpy(key.position, v.position, sizeof key.position);
  for (uint32_t i = 0; i < vertex_sources.size(); ++i) {
    auto &source = vertex_sources[i];
    if (source.key.program == key.program && source.key.entry == key.entry &&
        source.key.outputs == key.outputs &&
        !memcmp(source.key.mapping, key.mapping, sizeof key.mapping) &&
        !memcmp(source.key.position, key.position, sizeof key.position)) {
      *inputs = source.inputs;
      vertex = i;
      return pica::kNumRegs;
    }
  }
  char *vert;
  PLAY_START(beginCost);
  const auto stop = pica::vsh_glsl(gpu, v, &vert, inputs);
  if (stop != pica::kNumRegs) return stop;
  PLAY_END(SourceCost, beginCost);
  vertex_sources.push_back({key, vert, *inputs});
  free(vert);
  vertex = vertex_sources.size() - 1;
  return pica::kNumRegs;
}

struct FragmentKey {
  uint32_t vertex, sources, zeros, semantics;
  pica::TevStage stages[6];
  uint32_t shape;
  uint8_t lit, normquat[4], view[3];
  uint8_t coordinates[3][2], colour[4], buffer[2], alpha, fog, fragment_depth;
};
struct NativePair {
  FragmentKey key;
  int id;
};

static std::vector<NativePair> native_pairs;
static uint32_t native_pair(uint32_t vertex, const pica::VshConfig &v,
                            const pica::Combiner &c, uint32_t units, uint8_t alpha,
                            bool fragment_depth, int &id) {
  auto &entries = native_pairs;
  static size_t last;
  FragmentKey key;
  memset(&key, 0, sizeof key);
  key.vertex = vertex;
  key.sources = c.sources;
  key.zeros = c.zeros;
  key.semantics = v.semantics;
  memcpy(key.stages, c.stage, sizeof key.stages);
  memcpy(key.coordinates, v.texcoord, sizeof key.coordinates);
  memcpy(key.colour, v.colour, sizeof key.colour);
  memcpy(key.buffer, c.buffer_input, sizeof key.buffer);
  key.alpha = alpha;
  key.fog = c.fog;
  key.fragment_depth = fragment_depth;
  if (c.lit) {
    key.lit = 1;
    key.shape = c.lit_shape;
    memcpy(key.normquat, v.normquat, sizeof key.normquat);
    memcpy(key.view, v.view, sizeof key.view);
  }
  if (!entries.empty() && !memcmp(&entries[last].key, &key, sizeof key)) {
    id = entries[last].id;
    return pica::kNumRegs;
  }
  for (size_t i = 0; i < entries.size(); ++i)
    if (!memcmp(&entries[i].key, &key, sizeof key)) {
      last = i;
      id = entries[i].id;
      return pica::kNumRegs;
    }
  ++pairs;
  PLAY_START(sourceStart);
  char text[4096], *frag;
  if (units && !pica::texunit_glsl(c, v, units, text, sizeof text)) return 0x050;
  const auto stop = pica::combiner_glsl(c, v, units ? text : nullptr, &frag, alpha,
                                        pica::kCountNone, fragment_depth);
  if (stop != pica::kNumRegs) return stop;
  PLAY_END(SourceCost, sourceStart);
  id = match_sources(vertex_sources[vertex].source.c_str(), frag);
  free(frag);
  last = entries.size();
  entries.push_back({key, id});
  return pica::kNumRegs;
}

static bool layout(const Mesh &m, const pica::Draw &d) {
  if (m.count != d.attributes)
    return false;
  for (uint32_t k = 0; k < d.attributes; k++) {
    auto &a = m.attr[k], &b = d.attr[k];
    if (a.reg != b.reg || a.fixed != b.fixed)
      return false;
    if (a.fixed) {
      if (memcmp(a.value, b.value, sizeof a.value))
        return false;
    } else if (a.type != b.type || a.size != b.size || a.offset != b.offset ||
               a.buffer != b.buffer)
      return false;
  }
  return true;
}

static uint32_t expand(const pica::Draw &d, const hud::Vertices &m,
                       const kept::Arrays *held, bool bottom, hud_art::Page page,
                       [[maybe_unused]] int source, const char *&failure) {
  bool packed = buffers->packed_stride && packable(d);
  uint32_t stride = packed ? buffers->packed_stride : uint32_t(Stride);
  // The old frame has completed. Refresh a dirty mesh at its former
  // address only if no draw in the current frame still needs those bytes.
  // Generation and layout checks exclude recycled or repurposed entries.
  uint32_t slot = 0;
  if (refit && held && table[held->index_at].generation == held->vertex_at[0] &&
      table[held->index_at].last < uint32_t(buffers->frame->frame) &&
      table[held->index_at].packed == packed &&
      layout(table[held->index_at], d)) {
    slot = held->index_at;
    TEST(table[slot].length == d.count);
    ++refitted;
  } else {
    auto available = [&](uint32_t j) {
      return j < used && table[j].length == d.count &&
             table[j].packed == packed &&
             table[j].last + 1 < uint32_t(buffers->frame->frame);
    };
    // Try the same offset seen by the previous command buffer for this
    // uniform bank. Rebuild dirty inputs even if that offset is free.
    if (stable && !bottom) {
      auto &f = *buffers->frame;
      auto prior = previous_mesh[f.frame & 1][f.draws];
      if (available(prior))
        slot = prior;
    }
    while (slot < used && !available(slot))
      ++slot;
  }
  if (slot == used) {
    if (used == std::size(table) || end + d.count * stride > uint32_t(buffers->capacity)) {
      failure = "vertex buffer exhausted";
      return UINT32_MAX;
    }
    table[slot].offset = MaxDraws * Block + end;
    table[slot].offset += MaxDraws * Block;
    end += d.count * stride;
    ++used;
  }
  auto &mesh = table[slot];
  ++mesh.generation;
  mesh.length = d.count;
  mesh.packed = packed;
  mesh.layout = page;
  mesh.count = d.attributes;
  memcpy(mesh.attr, d.attr, sizeof mesh.attr);
  auto *dst = buffers->mapped + mesh.offset;
  mesh.index = 0;
  if (packed) {
    pack_vertices(d, m, dst, stride);
    rebuilt += d.count;
    return slot;
  }
  // Test the 1100-entry threshold from the Plus boss replay (README.md).
  // The two qualifying draws were slower, so this stays opt-in.
  // Keep the index list in the space saved inside this mesh's allocation.
  uint32_t span = m.hi - m.lo + 1;
  bool indexed = mixed && d.count >= span + 1100;
  if (hud_art::packed(page)) indexed = false;
  if (indexed) {
    TEST(span * Stride + 2 * d.count <= d.count * Stride);
    mesh.index = mesh.offset + span * Stride;
    for (uint32_t j = 0; j < d.count; j++) {
      uint16_t relative = index_at(m.indices, j) - m.lo;
      memcpy(buffers->mapped + mesh.index + 2 * j, &relative, 2);
    }
  }
  // Build unpacked meshes in cached RAM and stream them to the
  // coherent mapping. Keep this copy for address changes too.
  if (buffers->shadow)
    dst = buffers->shadow + (mesh.offset - 2 * MaxDraws * Block);
  uint32_t count = indexed ? span : d.count;
  rebuilt += count;
  for (uint32_t j = 0; j < count; j++, dst += Stride) {
    auto ix = indexed ? j : index_at(m.indices, j) - m.lo;
    for (uint32_t k = 0; k < d.attributes; k++) {
      auto &a = d.attr[k];
      float val[4] = {0, 0, 0, 1};
      if (a.fixed)
        memcpy(val, a.value, 16);
      else {
        auto stride = d.buffer[a.buffer].stride;
        unsigned width = 1u << (a.type == 0 ? 0 : a.type - 1);
        TEST(a.type <= 3 && a.size <= 4 &&
             ix * stride + a.offset + width * a.size <= m.bytes[a.buffer]);
        auto *src = m.array[a.buffer] + ix * stride + a.offset;
        for (int l = 0; l < a.size; l++) {
          if (a.type == 3)
            memcpy(val + l, src + 4 * l, 4);
          else if (a.type == 2) {
            int16_t x;
            memcpy(&x, src + 2 * l, 2);
            val[l] = x;
          } else
            val[l] = a.type ? int(src[l]) : int(int8_t(src[l]));
        }
      }
      memcpy(dst + 16 * a.reg, val, 16);
    }
  }
#ifdef PLUS_HUD
  if (hud_art::packed(page)) {
    // The verified UV input is a float2 in register 3. Remap the
    // expanded triangles before flushing a staged mesh to the GPU.
    auto *uv = dst - count * Stride + 3 * 16;
    if (page == hud_art::Items) {
      int id = item_image(source, hud_art::used_items(uv, count, Stride));
      if (id < 0) {
        failure = "HUD item texture cache exhausted";
        return UINT32_MAX;
      }
      mesh.item_page = id;
      const auto &items = item_pages[id];
      hud_art::remap(items.layout, items.cells.data(), uv, count, Stride);
    } else {
      hud_art::remap(hud_art::pages[page], hud_art::cells, uv, count, Stride);
    }
  }
#endif
  if (buffers->shadow)
    memcpy(buffers->mapped + mesh.offset, dst - count * Stride, count * Stride);
  return slot;
}

// The selector only predicts a slot. DrawState::same checks the full key,
// including fog, even when two draws use the same texture addresses.
static bool reuse_state, state_table;
static struct DrawSet {
  DrawState entries[4];
  uint32_t selector[4], seen[4];
} draw_sets[32];
static DrawState &select_state(const pica::Gpu &gpu, bool &repeat) {
  auto &sets = draw_sets;
  if (!state_table) {
    auto &last = sets[0].entries[0];
    repeat = reuse_state && last.same(gpu);
    return last;
  }
  uint32_t h = gpu.reg(0x085) ^ (gpu.reg(0x095) * 31u);
  h ^= gpu.reg(0x0C0) + gpu.reg(0x0C2) * 17u;
  h ^= gpu.reg(0x2B0) * 53u + gpu.reg(0x104);
  auto &set = sets[(h * 2654435761u) >> 27];
  static uint32_t stamp;
  ++stamp;
  unsigned oldest = 0;
  for (unsigned i = 0; i < 4; ++i) {
    if (set.selector[i] == h && set.entries[i].same(gpu)) {
      repeat = true;
      set.seen[i] = stamp;
      return set.entries[i];
    }
    if (set.seen[i] < set.seen[oldest])
      oldest = i;
  }
  repeat = false;
  set.selector[oldest] = h;
  set.seen[oldest] = stamp;
  return set.entries[oldest];
}
static unsigned state_hits, state_total;

// A miss reuses a cache entry. Invalidate its old key before any decoder
// can return early with only part of the new state written.
static uint32_t decode_state(const pica::Gpu &gpu, DrawState &state, uint32_t &vertex) {
  state.valid = false;
  auto &v = state.v;
  auto &c = state.c;
  auto &f = state.f;
  auto stop = pica::fragment_config(gpu, &f);
  if (stop != pica::kNumRegs || !f.alpha_func) return stop;
  stop = pica::vsh_config(gpu, &v);
  if (stop != pica::kNumRegs) return stop;
  stop = pica::combiner_config(gpu, &c);
  if (stop != pica::kNumRegs) return stop;
  stop = pica::fragment_ops(gpu);
  if (stop != pica::kNumRegs) return stop;
  stop = pica::fog_config(gpu, &state.fog);
  if (stop != pica::kNumRegs) return stop;
  c.fog = state.fog.on;
  if (c.lit && c.lit_light[1][3] && !pica::combiner_lit_mapped(c, v)) return 0x050;
  if (c.unknown_rgb) return c.unknown_reg;
  stop = pica::lighting_off_shown(c, f);
  if (stop != pica::kNumRegs) return stop;
  stop = vertex_key(gpu, v, &state.inputs, vertex);
  if (stop != pica::kNumRegs) return stop;
  const uint32_t units = c.sources >> pica::kSrcTexture0 & 7;
  for (int j = 0; j < 3; ++j) {
    if (!(units >> j & 1)) continue;
    stop = pica::texunit_config(gpu, j, &state.tex[j]);
    if (stop != pica::kNumRegs) return stop;
    uint8_t uv[2];
    if (!pica::texunit_coords(v, j, uv)) return 0x050;
  }
  return pica::kNumRegs;
}

DrawResult draw(const pica::Gpu &gpu, const pica::Draw &d,
                const pica::Framebuffer &fb, const uint8_t *vram,
                const uint8_t *linear,
                hud::Classifier &hud, const uint32_t *depth,
                const uint32_t *factors, const uint32_t *eq) {
  auto &frame = *buffers->frame;
  auto drawTime = stamp();
  if (!d.count || d.count > 65536) return {0x228};
  const bool bottom = fb.height == 320;
  if (!(bottom ? dual : fb.height == 400) || (fb.width != 240 && fb.width != 480))
    return {0x11E};
  bool repeat;
  auto &state = select_state(gpu, repeat);
  state_hits += repeat;
  ++state_total;
  uint32_t vertex = 0;
  // Never discards every fragment. Leave the source in VRAM or in
  // its retained panel until a drawable command actually replaces it.
  if (!repeat) {
    const auto stop = decode_state(gpu, state, vertex);
    if (stop != pica::kNumRegs || !state.f.alpha_func) return {stop};
  }
  uint32_t fed = 0;
  for (uint32_t k = 0; k < d.attributes; k++) {
    if (d.attr[k].reg >= 8) return {k < 8 ? 0x2BBu : 0x2BCu};
    fed |= 1u << d.attr[k].reg;
  }
  if (state.inputs & ~fed) return {0x2BB};
  if (pending && pending != fb.colour_addr) return {0x11D};
  if (pending && (active.width != fb.width || active.height != fb.height)) return {0x11E};
  if (frame.draws >= MaxDraws) return {.failure = "draw buffer exhausted"};
  int vp[4];
  panel_viewport(vp, bottom, fb.width, d.viewport_x, d.viewport_y,
                 d.viewport_w, d.viewport_h);
  if (vp[2] <= 0) return {0x041};
  if (vp[3] <= 0) return {0x043};
  if (auto stop = pipeline::depth_range_stop(d); stop != pica::kNumRegs) return {stop};
  const pipeline::DepthRange range(d);
  drawTime.split(ConfigVS);
  auto at = [&](uint64_t addr, uint32_t bytes) -> const uint8_t * {
    if (addr >= pica::kVramPhysical &&
        uint64_t(addr - pica::kVramPhysical) + bytes <= pica::kVramBytes)
      return vram + (addr - pica::kVramPhysical);
    if (addr >= targets::kFcramPhysical &&
        addr - targets::kFcramPhysical + bytes <= targets::kFcramBytes)
      return linear + (addr - targets::kFcramPhysical);
    return nullptr;
  };
  const auto *held = meshes.find(d);
  bool hit = held && meshes.good(*held) &&
             held->vertex_at[0] == table[held->index_at].generation &&
             layout(table[held->index_at], d);
  hud::Vertices m = {at(d.index_addr, d.count * 2), d.count, 65535, 0, {}, {}};
  if (!m.indices) return {0x227};
  if (hit) {
    m.lo = held->lo;
    m.hi = held->hi;
  } else
    for (uint32_t j = 0; j < d.count; j++) {
      uint32_t ix = index_at(m.indices, j);
      m.lo = std::min(m.lo, ix);
      m.hi = std::max(m.hi, ix);
    }
  for (uint32_t b = 0; b < 12; b++)
    if (d.buffer[b].used) {
      auto &a = d.buffer[b];
      m.bytes[b] = (m.hi - m.lo + 1) * a.stride;
      m.array[b] = at(uint64_t(a.addr) + m.lo * a.stride, m.bytes[b]);
      if (!m.array[b]) return {0x203 + 3 * b};
    }
  drawTime.split(Geometry);
  auto &v = state.v;
  auto &c = state.c;
  auto &fog = state.fog;
  auto &f = state.f;
  auto &tex_units = state.tex;
  size_t *source_hint = nullptr;
  int *material_hint = nullptr;
  if (state_table) {
    source_hint = state.source;
    material_hint = &state.material;
  }
  const auto *floats = gpu.vsh_floats();
  const bool classify = (pipeline::levers & pipeline::kLeverHud) &&
                        hud::top_2d(fb.width, fb.height, floats[3]);
  // Leave v.c stale unless a CPU reader needs the full configuration.
  if (repeat && (!direct_vertex_uniforms || classify))
    memcpy(v.c, floats, sizeof v.c);
  const uint32_t units = c.sources >> pica::kSrcTexture0 & 7;
  // Check every source range before texture() can cache or upload any unit.
  const uint8_t *pixels[3] = {};
  for (int j = 0; j < 3; ++j) {
    if (!(units >> j & 1)) continue;
    const auto &t = tex_units[j];
    pixels[j] = at(t.addr, t.bytes);
    if (!pixels[j]) return {pica::texunit_reg(j, 4)};
  }
  int tex[3] = {-1, -1, -1};
  float bias[3] = {};
  for (int j = 0; j < 3; j++)
    if (pixels[j]) {
      const auto &t = tex_units[j];
      const char *failure = nullptr;
      tex[j] = texture(t, pixels[j], source_hint ? source_hint + j : nullptr, failure);
      if (failure) return {.failure = failure};
      if (tex[j] < 0) return {pica::texunit_reg(j, 4)};
      bias[j] = t.bias;
    }
  hud_art::Page page = hud_art::None;
#ifdef PLUS_HUD
  if (units == 1 && artwork[tex[0]].page != hud_art::None &&
      (bottom || hud::top_2d(fb.width, fb.height, floats[3])) && hud_art::compatible(d)) {
    page = artwork[tex[0]].page;
    if (page != hud_art::Items) {
      const char *failure = nullptr;
      tex[0] = hud_image(tex[0], tex_units[0], pixels[0], failure);
      if (failure) return {.failure = failure};
    }
  }
  // The same mesh can be drawn again with a different sheet or the
  // original guest texture. It then needs different UV coordinates.
  if (hit && table[held->index_at].layout != page) hit = false;
  if (hit && page == hud_art::Items &&
      item_pages[table[held->index_at].item_page].source != tex[0])
    hit = false;
#endif
  drawTime.split(Textures);
  if (!repeat) {
    const auto stop = native_pair(vertex, v, c, units, f.alpha_func, range.fragment, state.id);
    if (stop != pica::kNumRegs) return {stop};
    if (reuse_state)
      state.remember(gpu);
  }
  int id = state.id;
#ifdef LIVE_CATALOG
  // A texture write can change the choice even on a DrawState hit.
  // Keep the original program and constants in the cached state.
  const int white = units == 1 && tex_units[0].format == pica::kTexIA8 &&
                    white_rgb[tex[0]] ? intensity_program(id) : 0;
  if (white) id = white;
#endif
  drawTime.split(Catalogue);
  uint32_t mesh;
  if (hit)
    mesh = held->index_at;
  else {
    const char *failure = nullptr;
    mesh = expand(d, m, held, bottom, page, tex[0], failure);
    if (mesh == UINT32_MAX) return {.failure = failure};
    uint32_t generation[12] = {table[mesh].generation};
    meshes.put(d, m.lo, m.hi, mesh, generation);
  }
#ifdef PLUS_HUD
  if (page == hud_art::Items) tex[0] = item_pages[table[mesh].item_page].image;
#endif
  if (stable && !bottom)
    previous_mesh[frame.frame & 1][frame.draws] = mesh;
  table[mesh].last = frame.frame;
  vertices += d.count;
  drawTime.split(Geometry);
  // All guest checks have passed. Only now change the pending pass.
  // The title can populate both buffers of one screen in a single
  // record. Complete the old pass before recycling its command buffer.
  if (!pending && destination[bottom] >= 0) {
    const uint8_t *initial[2] = {};
    submit_screens(destination, shown, initial);
    finish_top();
    destination[0] = destination[1] = -1;
    submitted = -1;
  }
  drawing = bottom;
  draw_mask |= bottom ? 2 : 1;
  const int cull = d.cull == 1 ? 2 : int(bool(d.cull));
  if (!pending) {
    if (early && submitted < 0 && first_draw && destination[!bottom] >= 0) {
      double begin = now();
      int other = !bottom;
      Measure measure(Queue);
      submit_first(other, destination[other]);
      (other ? lower : times).render += now() - begin;
      submitted = other;
    }
    pending = fb.colour_addr;
    active = {pending, fb.width, fb.height, false};
    copied_draws = -1;
    replace_range(debts, pending, active.end() - pending);
  }
  active.unknown |= d.colour_write[3] && c.unknown_alpha;
  int mask = 0;
  for (int k = 0; k < 4; k++)
    if (d.colour_write[k] && !(k == 3 && c.unknown_alpha))
      mask |= 1 << k;
  auto matches = [&](int slot) {
    auto &mat = buffers->materials[slot];
    auto &s = mat.state;
    if (s.program != id || memcmp(mat.tex, tex, sizeof tex) || s.mask != mask ||
#ifdef LIVE_CATALOG
        (play_sampler_bias && memcmp(mat.sampler_bias, bias, sizeof bias)) ||
#endif
        s.mode != (d.primitive == pica::Primitive::kTriangles
                       ? scene_format::kTriangles
                       : scene_format::kTriangleStrip) ||
        s.depth != int(d.depth_test ? depth[d.depth_func] : scene_format::kAlways) ||
        s.cull != cull || s.write != d.depth_write ||
        s.blend != f.blend)
      return false;
    return !f.blend ||
        (s.sr == int(factors[f.src[0]]) && s.dr == int(factors[f.dst[0]]) &&
         s.sa == int(factors[f.src[1]]) && s.da == int(factors[f.dst[1]]) &&
         s.eq == int(eq[f.eq[0]]) && s.ae == int(eq[f.eq[1]]));
  };
  // The draw and the current texture contents can change independently
  // of the decoded state. Recheck every binding even on a state hit.
  int slot = material_hint ? *material_hint : 0;
  if (slot >= buffers->states || !matches(slot)) {
    slot = 0;
    while (slot < buffers->states && !matches(slot))
      ++slot;
  }
  if (slot == buffers->states) {
    State s = {id, d.primitive == pica::Primitive::kTriangles ? scene_format::kTriangles : scene_format::kTriangleStrip,
               cull, int(d.depth_test ? depth[d.depth_func] : scene_format::kAlways),
               int(d.depth_write), int(f.blend), scene_format::kOne, scene_format::kZero, scene_format::kOne, scene_format::kZero,
               scene_format::kAdd, scene_format::kAdd, mask};
    if (f.blend) {
      s.sr = factors[f.src[0]];
      s.dr = factors[f.dst[0]];
      s.sa = factors[f.src[1]];
      s.da = factors[f.dst[1]];
      s.eq = eq[f.eq[0]];
      s.ae = eq[f.eq[1]];
    }
    play_material(slot, s, tex, bias);
  }
  TEST(slot < buffers->states);
  if (material_hint)
    *material_hint = slot;
  int i = frame.draws++;
  memcpy(frame.viewport[i].rect, vp, sizeof vp);
  frame.viewport[i].min_depth = range.min;
  frame.viewport[i].max_depth = range.max;
  // Only a hit in the very same DrawState as the previous draw preserves
  // all fragment constants, texture biases and active fog data. A lit
  // material always misses. Recheck the live texture bindings at record time.
  static const DrawState *previous;
  frame.same_fragment[i] = i > first_draw && repeat && previous == &state &&
                           instance_material(buffers->materials[slot].state);
  previous = &state;
  memcpy(frame.blend[i], f.colour, sizeof f.colour);
  buffers->slots[i] = slot;
  buffers->offsets[i] = table[mesh].offset;
  frame.d[i].count = d.count;
  frame.d[i].index = table[mesh].index;
  buffers->packed[i] = table[mesh].packed;
  if (table[mesh].packed) {
    packed_draws++;
    packed_vertices += d.count;
  }
  if (frame.d[i].index) {
    indexed_draws++;
    saved_vertices += d.count - (m.hi - m.lo + 1);
  }
  // Keep the bottom bindings stable when the upper draw count changes.
  int uniform = i;
  if (overlap && (frame.frame & 1))
    uniform += MaxDraws;
  frame.d[i].uniform = uniform * Block;
  auto *u = buffers->mapped + frame.d[i].uniform;
  memcpy(u, direct_vertex_uniforms ? floats : v.c, sizeof v.c);
  memcpy(u + 96 * 16, c.constant, sizeof c.constant);
#ifdef LIVE_CATALOG
  if (white) {
    float rgb[3];
    for (int j = 0; j < 3; ++j)
      rgb[j] = intensity::channel(c.constant[0][j], c.constant[1][j]);
    memcpy(u + 96 * 16, rgb, sizeof rgb);
  }
#endif
  if (fog.on) {
    memcpy(u + 102 * 16, fog.lut, sizeof fog.lut);
    float colour[] = {fog.colour[0], fog.colour[1], fog.colour[2],
                      fog.flip ? 1.f : 0.f};
    memcpy(u + 166 * 16, colour, sizeof colour);
  }
  for (int j = 0; j < 3; j++)
    memcpy(u + (167 + j) * 16, bias + j, 4);
  float z[] = {d.depth_scale, d.depth_offset}, squash[2] = {},
        ref = f.alpha_ref;
  float right = 1;
  if (classify)
    hud::squash_of(hud.classify(gpu, v, d, m, nullptr, &right), squash);
#ifdef PLUS_HUD
  // The classifier already computed this clip-space bound. Unknown
  // bounds and non-2D draws conservatively retain the whole display.
  hud_right[i] = (1 + (1 + squash[0]) * right + squash[1]) * .5f;
#endif
  memcpy(u + 170 * 16, z, 8);
  memcpy(u + 171 * 16, squash, 8);
  memcpy(u + 172 * 16, &v.bools, 4);
  memcpy(u + 173 * 16, &ref, 4);
  memcpy(u + 174 * 16, c.buffer_colour, sizeof c.buffer_colour);
  if (c.lit) {
    memcpy(u + 175 * 16, c.lit_primary, sizeof c.lit_primary);
    memcpy(u + 176 * 16, c.lit_light, sizeof c.lit_light);
    memcpy(u + 192 * 16, c.lit_spec, sizeof c.lit_spec);
    memcpy(u + 208 * 16, c.lit_lut, sizeof c.lit_lut);
  }
#ifndef __ANDROID__
  if (bottom && track_lower) {
    // Read the inputs to expansion from ordinary RAM. A recycled mesh can
    // have the same offset and different bytes, or vice versa.
    auto &key = lower_picture;
    if (c.lit || fog.on || frame.d[i].index || instance_material(buffers->materials[slot].state))
      key.reject();
    // Material slots, including the sampled mip chains, stay immutable
    // until play_clear_textures. Include all live unlit uniforms.
    key.add(slot);
    key.add(frame.viewport[i]);
    key.add(frame.blend[i]);
    key.add(buffers->packed[i]);
    static_assert(sizeof v.c == pica::kFloatUniforms * sizeof *gpu.vsh_floats());
    key.append(gpu.vsh_floats(), sizeof v.c);
#ifdef LIVE_CATALOG
    // Shader deduplication can share a slot with an unmodified constant.
    key.add(white);
#endif
    key.add(c.constant);
    key.add(c.buffer_colour);
    key.add(bias);
    if (range.fragment) key.add(z);
    key.add(squash);
    key.add(v.bools);
    key.add(ref);
    key.geometry(d, m);
  }
#endif
  drawTime.split(Pack);
  return {};
}

// The lower panel has two guest addresses. Keep their saved BGR uploads
// in slots 0 and 1. The others hold completed, fully cleared draw passes.
// Every input is checked, including the resolved bytes of recycled meshes.
// The material index identifies immutable descriptors, textures and shaders.
static struct LowerCache {
  struct Entry {
    std::vector<uint8_t> key;
    unsigned stamp;
  } entries[MaxPanelImages];
  std::vector<uint8_t> key;
  int physical[2] = {0, 1};
  bool enabled;
  unsigned hits, lookups;

  void append(const void *p, size_t n) {
    auto *bytes = static_cast<const uint8_t *>(p);
    key.insert(key.end(), bytes, bytes + n);
  }

  int resolve(int logical, int first) {
    ++lookups;
    key.clear();
    for (int i = first; i < buffers->frame->draws; ++i) {
      auto &d = buffers->frame->d[i];
      TEST(!d.index);
      int header[] = {buffers->slots[i], d.count, buffers->packed[i]};
      append(header, sizeof header);
      append(buffers->mapped + d.uniform, Block);
      append(buffers->mapped + buffers->offsets[i],
             size_t(d.count) *
                 (buffers->packed[i] ? int(PackedStride) : int(Stride)));
    }
    int victim = -1;
    for (int i = 2; i < MaxPanelImages; ++i) {
      auto &e = entries[i];
      if (e.stamp && e.key == key) {
        ++hits;
        e.stamp = lookups;
        physical[logical] = i;
        return -1;
      }
      if (i != physical[1 - logical] &&
          (victim < 0 || e.stamp < entries[victim].stamp))
        victim = i;
    }
    TEST(victim >= 0);
    entries[victim].key = key;
    entries[victim].stamp = lookups;
    physical[logical] = victim;
    return victim;
  }
} lower_cache;

static void transfer_empty(const pica::Transfer &t, uint32_t src, uint8_t *vram,
                           uint8_t *dst, int screen, int slot, uint8_t crop_mode);

void display_transfer(const pica::Transfer &t, uint32_t src,
                      uint8_t *vram, uint8_t *dst) {
  // At the Plus 2x scale the upper target already has the destination
  // width. Both transfers fetch one texel and reverse the row order.
  bool bottom = t.in_h == 320;
  // The title crops the first half of a wide attachment. Keep the
  // visible extent with the address until FBINFO selects it.
  const bool crop = t.flags == 0x1004 && t.in_w == 480 && t.out_w == 240;
  const bool full = t.in_w == t.out_w &&
                    ((t.in_w == 240 && t.flags == 0x1000) ||
                     (t.in_w == 480 && t.flags == 0x1001000));
  const bool empty = !pending;
  const uint32_t bytes = t.in_w * t.in_h * 4;
  if (!dst || src < pica::kVramPhysical ||
      uint64_t(src) + bytes > pica::kVramPhysical + pica::kVramBytes ||
      (!empty && (pending != src || drawing != int(bottom))) ||
      (!bottom && t.in_h != 400) || t.in_h != t.out_h || (!crop && !full)) {
    fprintf(stderr,
            "pica: STOP Vulkan DisplayTransfer %ux%u to %ux%u flags %08x src "
            "%08x pending %08x\n",
            t.in_w, t.in_h, t.out_w, t.out_h, t.flags, src, pending);
    exit(1);
  }
  const int slot = screen_slot(bottom, dst, nullptr);
  const uint8_t crop_mode = crop ? 1 : t.in_w == 480 && panel_halves(bottom) ? 2 : 0;
  if (empty) {
    transfer_empty(t, src, vram, dst, bottom, slot, crop_mode);
    return;
  }
  destination[bottom] = slot;
  cropped[bottom][slot] = crop_mode;
  // With two recordings a miss always resets the one not submitted
  // last. A hit only selects a buffer. Delay the wait until both the
  // CPU and the GPU have finished, before any new submission.
  auto wait_previous = [] {
    drain_game();
  };
  if (overlap && !record_ahead && !first_draw)
    wait_previous();
  bool retained = false;
#ifndef __ANDROID__
  if (bottom && track_lower) {
    const bool same = lower_picture.transfer(slot, crop_mode);
    // The upper pass is already in the queue. Its fence still belongs
    // to submit_screens. Keep the lower attachment and its readback slot
    // when the complete cleared pass matches the pixels in this slot.
    retained = same && !crop_mode && submitted == 0;
  }
#endif
  if (bottom && lower_cache.enabled) {
    // The upper submit already drained all older work. Its fence is
    // still signalled by submit_screens when the lower pass is reused.
    TEST(first_draw && submitted == 0);
    Measure measure(Retain);
    destination[1] = lower_cache.resolve(destination[1], first_draw);
  }
  if (!retained && destination[bottom] >= 0) {
    Measure measure(Record);
#ifdef LIVE_CATALOG
    auto &frame = *buffers->frame;
    frame.dialogue_first = -1;
    frame.hud_strip = 0;
    if (letters && dialogue_pass(*buffers, display_layer, bottom, first_draw, crop_mode, t.in_w)) {
      ++letters->passes[bottom];
#ifdef PLUS_HUD
      if (!bottom && !crop_mode && hud_uploads) {
        frame.hud_strip = hud_strip(frame, hud_right, first_draw);
        hud_strips += frame.hud_strip != 0;
      }
#endif
    }
#endif
    record_screen(bottom, destination[bottom], first_draw,
                  bottom ? &lower : &times);
  }
  if (record_ahead && !first_draw)
    wait_previous();
  for (auto &d : debts)
    if (d.screen == bottom && d.slot == destination[bottom])
      d.slot = -1;
  if (copied_draws != buffers->frame->draws)
    debts.push_back({active, pending, active.end(), bottom, destination[bottom]});
  if (retained) destination[1] = -1;
  first_draw = buffers->frame->draws;
  pending = 0;
  drawing = -1;
}


static void configure(ReplayBuffers *b) {
  buffers = b;
  profile = getenv("PROFILE_DRAWS") != nullptr;
  direct_vertex_uniforms = !play_option("VK_COPY_VERTEX_UNIFORMS");
  keep_commands = b && play_option("KEEP_COMMANDS");
  refit = b && getenv("REFIT_MESH");
  bool pair = keep_commands && play_option("SECOND_COMMAND");
  TEST(!refit || pair);
  TEST(dual && pair && !refit);
  mixed = b && getenv("MIXED_INDEX");
  TEST(!mixed || !b->packed_stride);
  early = play_option("SUBMIT_FIRST") != nullptr;
  TEST(!early || dual);
}

static void begin_frame(ReplayBuffers *b, uint32_t k) {
  times = {};
  lower = {};
  first_draw = 0;
  submitted = -1;
  destination[0] = destination[1] = -1;
  rebuilt = vertices = refreshes = refitted = 0;
  indexed_draws = saved_vertices = packed_draws = packed_vertices = 0;
  if (b) {
    b->frame->frame = k;
    b->frame->draws = 0;
  }
  pairs = decoded = 0;
  std::fill_n(elapsed, Phases, Stamp{});
  gpu_frame = k;
  draw_mask = 0;
}

#include "game.inc"
} // namespace boss

extern "C" void replay_boss(ReplayBuffers *b) { boss::play_game(b); }
