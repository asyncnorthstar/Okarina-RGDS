// Capture and live frames share validation, memory, and ordered Vulkan draws.
#include "replay.h"
#include "../../shared/live-list.h"

#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef BOSS_REPLAY
#include "replay-native.h"
#endif
#include "pica.h"
#include "pipeline.h"
#include "png.h"
#include "profile.h"
#include "targets.h"
#include "transfer.h"
#ifdef PLUS_VULKAN
#include "panel-state.h"
#endif

namespace {

// docs/pica-capture.md: the headers, the frame record and the record types.
constexpr uint32_t kFrameMagic = 0x4D415246;  // "FRAM"
constexpr uint32_t kGx = 1, kList = 2, kMemory = 3, kFbInfo = 4;
constexpr uint32_t kFbInfoBytes = 0x80;
// docs/reference/Memory layout - 3dbrew.html: VRAM at 0x1F000000, 0x600000 bytes; the linear
// heap from 0x14000000, 0x08000000 bytes (the Old3DS kernel's range).
constexpr uint32_t kVramBase = 0x1F000000, kVramSize = 0x00600000;
constexpr uint32_t kLinearBase = 0x14000000, kLinearSize = 0x08000000;
// docs/reference/GSP Shared Memory - 3dbrew.html, "Commands": the GX command ids 0-5.
const char* const kGxNames[] = {"RequestDMA",      "ProcessCommandList", "MemoryFill",
                                "DisplayTransfer", "TextureCopy",        "FlushCacheRegions"};

// Includes room for a full path and error message.
char g_line[8192];

__attribute__((format(printf, 1, 2))) bool bad(const char* format, ...) {
  va_list args;
  va_start(args, format);
  vsnprintf(g_line, sizeof g_line, format, args);
  va_end(args);
  return false;
}

uint32_t u32(const uint8_t* p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

// A record that the last GX command causes and that must come next.
struct Expected {
  uint32_t type, addr, size;
};

struct ReplayState {
  uint8_t* vram = nullptr;
  uint8_t* linear = nullptr;
  pica::Gpu gpu;
  pipeline::Pipeline* pipeline = nullptr;
  Expected expected[3];
  int expect_next = 0, expect_end = 0;
  uint32_t gx = 0;  // the GX command whose records are expected
  // Each screen's framebuffer in our memory as GSP last loaded it (top, bottom), or nullptr,
  // and its address (as the framebuffer info gives it).
  const uint8_t* screen[2] = {nullptr, nullptr};
  uint32_t screen_addr[2] = {0, 0};
  // The events that can change what the screens show (session_screen_changes()).
  uint32_t screen_changes = 0;
  // Per screen (top, bottom): the events that can change what that screen shows
  // (session_screen_changes_of()).
  uint32_t screen_changes_of[2] = {0, 0};
  uint32_t k = 0;  // the frame being replayed (one_frame)
  // Player mode (session_leave_out_draws, leave_out_draw()): the
  // draws left out, and the first STOP line of each kind (the line without " frame <n>"), at
  // most kKinds kinds; draws of a kind beyond them are left out and counted only.
  static constexpr uint32_t kKinds = 32, kKindBytes = 320;
  uint64_t left_out = 0;
  uint32_t kinds = 0;
  char kind[kKinds][kKindBytes] = {};
  uint32_t kind_len[kKinds] = {};
  // Item 158's test hook (session_force_draw_stop): the renderer of the frames from force_from
  // to the first draw, which it refuses (forced is then its case); nullptr when none is due.
  pica::Renderer* force = nullptr;
  uint32_t force_from = 0;
  bool force_done = false;
  const char* forced = nullptr;
};

// The STOP line of `st` (a register's or the vertex shader's) as the replay ends with it: the
// register's line (pica::format_stop), or in its place the case the targets, the
// pipeline or the test hook named. One place for both the hard stop (act())
// and the line of a draw left out (leave_out_draw()), so that the two cannot differ.
void stop_line(const ReplayState& s, const pica::Status& st, uint32_t k, char* buf, size_t size) {
  pica::format_stop(st, buf, size);
#ifndef BOSS_REPLAY
  // A draw stopped for a pipeline case (Pipeline::stop_case): the case.
  if (st.stop == pica::Stop::kRegister && s.pipeline->stop_case() != nullptr)
    snprintf(buf, size, "pica: STOP %s frame %u", s.pipeline->stop_case(), k);
#endif
  if (st.stop == pica::Stop::kRegister && s.forced != nullptr)
    snprintf(buf, size, "pica: STOP %s frame %u", s.forced, k);
}

// The player mode response to pica::Renderer::left_out (pipeline.h,
// leave_out). A draw that would stop is left out, its STOP line kept once per kind; true.
// A renderer failure always ends the replay.
bool leave_out_draw(void* ctx, const pica::Gpu&, uint32_t stop) {
  ReplayState& s = *static_cast<ReplayState*>(ctx);
  if (stop == 0x110 || stop == 0x111) return false;
  pica::Status st;
  st.stop = stop >= pica::kVertexShader ? pica::Stop::kVertexShader : pica::Stop::kRegister;
  st.id = stop;
  st.frame = s.k;
  char line[ReplayState::kKindBytes];
  stop_line(s, st, s.k, line, sizeof line);
#ifndef BOSS_REPLAY
  s.pipeline->forget_stop_case();
#endif
  s.forced = nullptr;
  ++s.left_out;
  // The kind: the line up to its last " frame " (every STOP line ends with " frame <n>").
  size_t len = strlen(line);
  for (const char* f = strstr(line, " frame "); f != nullptr; f = strstr(f + 1, " frame "))
    len = size_t(f - line);
  for (uint32_t i = 0; i < s.kinds; ++i)
    if (s.kind_len[i] == len && memcmp(s.kind[i], line, len) == 0) return true;
  if (s.kinds < ReplayState::kKinds) {
    memcpy(s.kind[s.kinds], line, sizeof line);
    s.kind_len[s.kinds++] = uint32_t(len);
  }
  return true;
}

// Item 158's test hook (session_force_draw_stop): the pipeline's renderer, but the first draw it
// is given stops naming GPUREG_DRAWELEMENTS with the hook's case, as a draw the renderer has no
// implementation for: left out in the player's mode, ending the replay otherwise.
class Forced final : public pica::Renderer {
 public:
  explicit Forced(ReplayState& s) : s_(s) {}
  bool flush(const pica::Gpu& gpu, uint32_t* stop) override { return s_.pipeline->flush(gpu, stop); }
  bool invalidate(const pica::Gpu& gpu, uint32_t* stop) override {
    return s_.pipeline->invalidate(gpu, stop);
  }
  bool draw(const pica::Gpu& gpu, const pica::Draw& d, uint32_t* stop) override {
    if (s_.force_done) return s_.pipeline->draw(gpu, d, stop);
    s_.force_done = true;
    s_.forced = "DRAWELEMENTS (0x22F) forced by the test hook pica_stop_frame";
    *stop = 0x22F;
    return false;
  }
  bool left_out(const pica::Gpu& gpu, uint32_t stop) override {
    return s_.pipeline->left_out(gpu, stop);
  }

 private:
  ReplayState& s_;
};

// The screens' framebuffers: rows of 240 RGB8 pixels (the framebuffer info's stride, 0x2D0
// bytes), 400 rows on the top screen and 320 on the bottom ("800x240, with only 400 usable pixels
// per eye per line", "320x240", Hardware - 3dbrew.html). A row is a column of the panel as the
// 3DS is held: "If the 3DS is held normally, the first pixel is in the bottom-left corner"
// (GPU_External Registers - 3dbrew.html, "LCD Source Framebuffer Setup"; the rows are the
// panel's 240-pixel lines, which run up from there, and the next row is the next column to the
// right). Images are written as the screen shows them (write_screens, ledger A164).
constexpr uint32_t kRowPixels = 240, kRows[2] = {400, 320};
const char* const kScreen[2] = {"top", "bottom"};

// The frame record at `frame` (its header included, `size` bytes): every record's type and size
// as docs/pica-capture.md allows them, the count in the header, and an FBINFO last.
bool check_frame(const uint8_t* frame, uint32_t size, uint32_t k, bool live_lists) {
  if (size < 16 || u32(frame) != kFrameMagic || u32(frame + 4) != k || u32(frame + 8) != size)
    return bad("frame %u: the frame header is not \"FRAM\", %u, %u bytes", k, k, size);
  uint32_t count = 0, last = 0;
  for (uint32_t p = 16; p < size; ++count) {
    const uint32_t left = size - p;
    const uint32_t type = left >= 8 ? u32(frame + p) : 0, rsize = left >= 8 ? u32(frame + p + 4) : 0;
    if (left < 8 || rsize < 8 || rsize % 4 != 0 || rsize > left)
      return bad("frame %u record %u: size %u", k, count, rsize);
    if (type == kGx && rsize != 40) return bad("frame %u record %u: GX of %u bytes", k, count, rsize);
    if (type == kList || type == kMemory) {
      const uint64_t n = rsize >= 16 ? u32(frame + p + 12) : 0, pad = (4 - n % 4) % 4;
      if (rsize < 16 || rsize != 16 + n + pad || (type == kList && (n == 0 || n % 8 != 0)))
        return bad("frame %u record %u: %s of %u bytes holds %u bytes", k, count,
                   type == kList ? "LIST" : "MEMORY", rsize, uint32_t(n));
      for (uint64_t i = 16 + n; i < rsize; ++i)
        if (frame[p + i] != 0) return bad("frame %u record %u: padding is not zero", k, count);
    }
    if (type == kFbInfo && rsize != 8 + kFbInfoBytes)
      return bad("frame %u record %u: FBINFO of %u bytes", k, count, rsize);
    if (live_lists && type == live_list::kReference) {
      if (rsize != 16) return bad("frame %u record %u: LIST reference of %u bytes", k, count, rsize);
    } else if (type < kGx || type > kFbInfo) {
      return bad("frame %u record %u: unknown type %u", k, count, type);
    }
    last = type;
    p += rsize;
  }
  if (count != u32(frame + 12))
    return bad("frame %u: the header says %u records, it holds %u", k, u32(frame + 12), count);
  if (last != kFbInfo) return bad("frame %u: does not end with an FBINFO record", k);
  return true;
}

bool mapped(uint32_t addr, uint32_t size) {
  if (addr >= kVramBase && addr - kVramBase <= kVramSize && size <= kVramSize - (addr - kVramBase))
    return true;
  if (addr >= kLinearBase && addr - kLinearBase <= kLinearSize &&
      size <= kLinearSize - (addr - kLinearBase))
    return true;
  return false;
}

uint8_t* place(ReplayState& s, uint32_t addr, uint32_t size) {
  if (!mapped(addr, size)) return nullptr;
  return addr >= kVramBase ? s.vram + (addr - kVramBase) : s.linear + (addr - kLinearBase);
}

// The physical address of `addr` in VRAM or the linear heap (place() found it there): VRAM from
// pica::kVramPhysical, the linear heap from the start of FCRAM (Memory layout - 3dbrew.html).
uint32_t physical(uint32_t addr) {
  return addr >= kVramBase ? addr - kVramBase + pica::kVramPhysical
                           : addr - kLinearBase + targets::kFcramPhysical;
}



// Bytes [addr, addr + size) written (a MEMORY record, a DisplayTransfer's output): each loaded
// screen whose framebuffer they overlap may show another picture (session_screen_changes_of).
void screen_written(ReplayState& s, uint32_t addr, uint32_t size) {
  for (int i = 0; i < 2; ++i)
    if (s.screen[i] != nullptr && addr < s.screen_addr[i] + kRowPixels * 3 * kRows[i] &&
        s.screen_addr[i] < addr + size)
      ++s.screen_changes_of[i];
}

// The FBINFO a DisplayTransfer causes: GSP "loads this framebuffer info entry data into GSP state
// once the GPU finishes processing GX commands 3 or 4" when the header's flag (byte 1 bit 0) is
// set. The entry is the one header byte 0 names ("it sets index to (index+1) & 1. Then it writes
// the framebuffer info entry"), 0x1C bytes from +4: word 1 the left framebuffer, 2 the right,
// 3 the stride, 4 the format (GSP Shared Memory - 3dbrew.html; format bits: GPU_External
// Registers - 3dbrew.html, "Framebuffer format"). Implemented, the game's (ledger A125): format
// RGB8 (bits 0-2 = 1), interlacing A, or on the top screen AB with the right framebuffer the
// left one (the same picture for both eyes), DMA size 0-2 (bits 8-9), no other bit; stride
// 0x2D0. Anything else stops, and so does a clear flag (GSP then "toggles the active
// framebuffer", which is not modelled).
bool load_screens(ReplayState& s, const uint8_t* info, uint32_t k) {
  for (int i = 0; i < 2; ++i) {
    const uint8_t* b = info + 0x40 * i;
    if ((b[1] & 1) == 0 || b[0] > 1)
      return bad("pica: STOP FBINFO %s header 0x%08X frame %u", kScreen[i], u32(b), k);
    const uint8_t* e = b + 4 + 0x1C * b[0];
    const uint32_t left = u32(e + 4), right = u32(e + 8), stride = u32(e + 12), format = u32(e + 16);
    const uint32_t mode = format >> 4 & 3;
    if ((format & ~0x337u) != 0 || (format & 7) != 1 || (format >> 8 & 3) == 3 ||
        !(mode == 0 || (i == 0 && mode == 2 && right == left)))
      return bad("pica: STOP FBINFO %s format 0x%08X frame %u", kScreen[i], format, k);
    if (stride != kRowPixels * 3)
      return bad("pica: STOP FBINFO %s stride 0x%X frame %u", kScreen[i], stride, k);
    // A screen shown from another framebuffer (or for the first time) may show another picture.
    if (s.screen[i] == nullptr || s.screen_addr[i] != left) ++s.screen_changes_of[i];
    s.screen[i] = place(s, left, stride * kRows[i]);
    s.screen_addr[i] = left;
    if (s.screen[i] == nullptr)
      return bad("pica: STOP FBINFO %s 0x%08X outside VRAM and the linear heap frame %u",
                 kScreen[i], left, k);
  }
  return true;
}

// One record. Returns false with g_line set: *stop tells a STOP line from a FAIL.
bool act(ReplayState& s, const uint8_t* r, uint32_t k, uint32_t index, bool* stop,
         const uint8_t* referenced) {
  const uint32_t type = referenced ? kList : u32(r), addr = u32(r + 8), size = u32(r + 12);
  const bool expecting = s.expect_next < s.expect_end;
  const Expected* want = expecting ? &s.expected[s.expect_next] : nullptr;
  const char* gx = s.gx < 6 ? kGxNames[s.gx] : "";
  if (type == kGx || type == kFbInfo) {
    if (type == kFbInfo && want != nullptr && want->type == kFbInfo) {
      ++s.expect_next;
      *stop = true;
      if (!load_screens(s, r + 8, k)) return false;
      ++s.screen_changes;  // a DisplayTransfer's output, now on the screens
      *stop = false;
      return true;
    }
    if (expecting)
      return bad("frame %u record %u: GX %s is not followed by the records it causes", k, index, gx);
    if (type == kFbInfo) return true;
    uint32_t w[8];
    memcpy(w, r + 8, sizeof w);
    s.gx = w[0] & 0xFF;
    s.expect_next = s.expect_end = 0;
    *stop = true;
    if (s.gx == 0) {  // RequestDMA: word 2 the destination, word 3 the size
      s.expected[s.expect_end++] = {kMemory, w[2], w[3]};
    } else if (s.gx == 1) {  // ProcessCommandList: word 1 the address, 2 the size, 3 gas update
      if (w[3] != 0) return bad("pica: STOP GX ProcessCommandList gas update frame %u", k);
      s.expected[s.expect_end++] = {kList, w[1], w[2]};
    } else if (s.gx == 5) {  // FlushCacheRegions: three (address, size), up to the first size 0
      for (int b = 0; b < 3 && w[2 + 2 * b] != 0; ++b)
        s.expected[s.expect_end++] = {kMemory, w[1 + 2 * b], w[2 + 2 * b]};
    } else if (s.gx == 3) {  // DisplayTransfer: word 1 the source, 2 the destination
      const pica::Transfer t = {w[3] & 0xFFFF, w[3] >> 16, w[4] & 0xFFFF, w[4] >> 16, w[5]};
      uint32_t in_bytes, out_bytes;
      if (!pica::transfer_sizes(t, &in_bytes, &out_bytes))
        return bad("pica: STOP GX DisplayTransfer %ux%u to %ux%u flags 0x%08X frame %u", t.in_w,
                   t.in_h, t.out_w, t.out_h, t.flags, k);
      const uint8_t* from = place(s, w[1], in_bytes);
      uint8_t* to = place(s, w[2], out_bytes);
      if (from == nullptr || to == nullptr || (from < to + out_bytes && to < from + in_bytes))
        return bad("pica: STOP GX DisplayTransfer 0x%08X+0x%X to 0x%08X+0x%X frame %u", w[1],
                   in_bytes, w[2], out_bytes, k);
#ifdef BOSS_REPLAY
      boss::display_transfer(t, physical(w[1]), s.vram, to);
#else
      if (!s.pipeline->sync(physical(w[1]), in_bytes, false) ||
          !s.pipeline->sync(physical(w[2]), out_bytes, true)) {
        if (const char* why = s.pipeline->stop_case())
          return bad("pica: STOP GX DisplayTransfer %s frame %u", why, k);
        return bad("pica: STOP GX DisplayTransfer into render targets not flushed frame %u", k);
      }
      profile::Scope transfer(profile::kTransfer);
      pica::display_transfer(t, from, to);
#endif
      s.pipeline->written(physical(w[2]), out_bytes);
#ifndef BOSS_REPLAY
      s.pipeline->display_transfer(t, physical(w[1]), physical(w[2]));
#endif
      screen_written(s, w[2], out_bytes);  // its output into a framebuffer a screen shows
      s.expected[s.expect_end++] = {kFbInfo, 0, 0};
    } else if (s.gx == 4) {  // TextureCopy: word 1 the source, 2 the destination (transfer.h)
      const pica::TextureCopy c = {w[3], w[4], w[5], w[6]};
      uint32_t in_bytes, out_bytes;
      if (!pica::texture_copy_sizes(c, &in_bytes, &out_bytes))
        return bad("pica: STOP GX TextureCopy size 0x%X in 0x%08X out 0x%08X flags 0x%08X frame %u",
                   c.size, c.in_dim, c.out_dim, c.flags, k);
      const uint8_t* from = place(s, w[1], in_bytes);
      uint8_t* to = place(s, w[2], out_bytes);
      if (from == nullptr || to == nullptr || (from < to + out_bytes && to < from + in_bytes))
        return bad("pica: STOP GX TextureCopy 0x%08X+0x%X to 0x%08X+0x%X frame %u", w[1], in_bytes,
                   w[2], out_bytes, k);
#ifdef BOSS_REPLAY
      // Resolve pending Vulkan colour writes before copying tiled bytes on the CPU.
      const bool gaps = (c.flags & 4) && (c.out_dim >> 16);
      if (const char* why = boss::copy_colour(s.vram, physical(w[1]), in_bytes,
                                              physical(w[2]), out_bytes, gaps))
        return bad("pica: STOP GX TextureCopy %s frame %u", why, k);
#else
      if (!s.pipeline->sync(physical(w[1]), in_bytes, false) ||
          !s.pipeline->sync(physical(w[2]), out_bytes, true)) {
        if (const char* why = s.pipeline->stop_case())
          return bad("pica: STOP GX TextureCopy %s frame %u", why, k);
        return bad("pica: STOP GX TextureCopy into render targets not flushed frame %u", k);
      }
#endif
      {
        profile::Scope transfer(profile::kTransfer);
        pica::texture_copy(c, from, to);
        s.pipeline->written(physical(w[2]), out_bytes);
      }
#ifdef BOSS_REPLAY
      boss::framebuffer_written(s.vram, to, out_bytes, &c);
#endif
      screen_written(s, w[2], out_bytes);
      // GSP loads the framebuffer info "once the GPU finishes processing GX commands 3 or 4".
      s.expected[s.expect_end++] = {kFbInfo, 0, 0};
    } else if (s.gx < 6) {  // MemoryFill
      return bad("pica: STOP GX %s frame %u", kGxNames[s.gx], k);
    } else {
      return bad("pica: STOP GX 0x%02X frame %u", s.gx, k);
    }
    *stop = false;
    return true;
  }
  // Every MEMORY record is applied where it stands, in recording order, whatever caused it: the
  // next one the last GX command announced is checked off, any other is memory the GPU sees from
  // now on (FlushDataCache; bytes the game changed without a flush, which the recorder writes
  // before the GX command that reads them, ledger A111; anything else it may add).
  // A LIST must be the one ProcessCommandList announced; only MEMORY records may come before it.
  const bool matches =
      want != nullptr && want->type == type && want->addr == addr && want->size == size;
  if (matches) ++s.expect_next;
  if (type == kList) {
    if (want == nullptr)
      return bad("frame %u record %u: a LIST that no ProcessCommandList announced", k, index);
    if (!matches)
      return bad("frame %u record %u: LIST 0x%08X+0x%X, but GX %s names %s 0x%08X+0x%X", k, index,
                 addr, size, gx, want->type == kList ? "LIST" : "MEMORY", want->addr, want->size);
    const uint8_t* payload = referenced ? referenced : r + 16;
    const pica::Status& st =
        s.gpu.submit_list(reinterpret_cast<const uint32_t*>(payload), size / 4);
    if (st.stop == pica::Stop::kNone) return true;
    *stop = true;
    if (const char* why = s.pipeline->failure()) {
      *stop = false;
      return bad("Vulkan: frame %u: %s", k, why);
    }
    stop_line(s, st, k, g_line, sizeof g_line);
    return false;
  }
  uint8_t* to = place(s, addr, size);
  if (to == nullptr) {
    *stop = true;
    return bad("pica: STOP MEMORY 0x%08X+0x%X outside VRAM and the linear heap frame %u", addr,
               size, k);
  }
#ifndef BOSS_REPLAY
  if (!s.pipeline->sync(physical(addr), size, true)) {
    *stop = true;
    return bad("pica: STOP MEMORY 0x%08X+0x%X into render targets not flushed frame %u", addr,
               size, k);
  }
#endif
  memcpy(to, r + 16, size);
  s.pipeline->written(physical(addr), size);
#ifdef BOSS_REPLAY
  boss::framebuffer_written(s.vram, to, size, nullptr);
#endif
  for (int i = 0; i < 2; ++i)  // bytes written into a screen's framebuffer
    if (s.screen[i] != nullptr && addr < s.screen_addr[i] + kRowPixels * 3 * kRows[i] &&
        s.screen_addr[i] < addr + size)
      ++s.screen_changes;
  screen_written(s, addr, size);
  return true;
}

}  // namespace

// The screen as the 3DS held normally shows it (replay.h; card 077, ledger A164): image pixel
// (x, y) (y from the top) is the framebuffer's row x, pixel 239 - y; its bytes B, G, R (A125)
// become R, G, B and an opaque A.
void screen_shown(const uint8_t* framebuffer, uint32_t rows, uint8_t* rgba) {
  for (uint32_t y = 0; y < kRowPixels; ++y)
    for (uint32_t x = 0; x < rows; ++x) {
      const uint8_t* q = framebuffer + 3 * (size_t(x) * kRowPixels + (kRowPixels - 1 - y));
      uint8_t* o = rgba + 4 * (size_t(y) * rows + x);
      o[0] = q[2], o[1] = q[1], o[2] = q[0], o[3] = 255;
    }
}

namespace {

#ifndef BOSS_REPLAY
bool write_screens(ReplayState& s, const Shot& shot, uint32_t k) {
  for (int i = 0; i < 2; ++i) {
    if (s.screen[i] == nullptr)
      return bad("frame %u: no DisplayTransfer has loaded the %s screen", k, kScreen[i]);
    png::Image image;
    image.width = kRows[i], image.height = kRowPixels;
    s.pipeline->screen_size(image.width, image.height);
    const uint32_t w = image.width, h = image.height;
    image.rgba = static_cast<uint8_t*>(malloc(size_t(w) * h * 4));
    if (image.rgba == nullptr) return bad("out of memory");
    if (h == kRowPixels) {
      screen_shown(s.screen[i], kRows[i], image.rgba);
    } else if (!s.pipeline->screen(physical(s.screen_addr[i]), kRows[i], image.rgba)) {
      // A screen supplied directly by guest memory only has 1x samples.
      for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
          uint32_t sx = (2 * x + 1) * kRows[i] / (2 * w);
          uint32_t sy = (2 * y + 1) * kRowPixels / (2 * h);
          auto* q = s.screen[i] + 3 * (sx * kRowPixels + kRowPixels - 1 - sy);
          auto* out = image.rgba + 4 * (y * w + x);
          out[0] = q[2], out[1] = q[1], out[2] = q[0], out[3] = 255;
        }
    }
    const char* why;
    const bool ok = png::write(shot.path[i], image, &why);
    png::release(&image);
    if (!ok) return bad("%s: %s", shot.path[i], why);
    printf("pica-replay: wrote %s %ux%u\n", shot.path[i], w, h);
  }
  return true;
}
#endif

// Frame record k (`size` bytes at `frame`, read whole): checked, then each record acted on, then
// the screens written if `shot` names frame k. False with g_line set, *stop as in act().
bool one_frame(ReplayState& s, const uint8_t* frame, uint32_t size, uint32_t k, const Shot* shot,
               bool* stop, bool live_lists = false) {
  bool ok = check_frame(frame, size, k, live_lists);
  s.gpu.begin_frame(k);
  s.k = k;
  if (s.force != nullptr && k >= s.force_from) s.gpu.set_renderer(s.force);
#ifdef BOSS_REPLAY
  if (shot) return bad("frame %u: use the Vulkan panel capture for screenshots", k);
#endif
  live_list::Source source;
  for (uint32_t p = 16, n = 0; ok && p < size; p += u32(frame + p + 4), ++n) {
    const uint8_t* r = frame + p;
    const uint8_t* referenced = nullptr;
    if (live_lists) {
      const uint32_t type = u32(r);
      if (type == kMemory) source.memory(u32(r + 8), u32(r + 12), p + 16);
      if (type == live_list::kReference) {
        if (!source.matches(u32(r + 8), u32(r + 12)))
          return bad("frame %u record %u: LIST reference without matching MEMORY", k, n);
        referenced = frame + source.offset;
      }
      if (type == kList || referenced) source = {};
    }
    ok = act(s, r, k, n, stop, referenced);
  }
  if (s.force != nullptr && s.force_done) {  // the test hook has stopped its draw
    s.gpu.set_renderer(s.pipeline);
    s.force = nullptr;
  }
  if (ok && s.expect_next < s.expect_end)
    ok = bad("frame %u: GX %s is not followed by the records it causes", k, kGxNames[s.gx]);
#ifndef BOSS_REPLAY
  if (ok && shot != nullptr && k == shot->frame) {
    ok = write_screens(s, *shot, k);
    if (!ok) *stop = false;
  }
#endif
  return ok;
}

#ifndef BOSS_REPLAY
// The whole replay; false with g_line set, *stop as in act().
bool run(ReplayState& s, FILE* data, FILE* index, const Shot* shot, uint32_t* frames, bool* stop) {
  constexpr uint32_t kVersion = 1;
  uint8_t head[16];
  if (fread(head, 1, 16, data) != 16 || memcmp(head, "PICACAP", 8) != 0 || u32(head + 8) != kVersion ||
      u32(head + 12) != 16)
    return bad("capture.bin: the header is not \"PICACAP\", version 1, first frame at 16");
  if (fread(head, 1, 16, index) != 16 || memcmp(head, "PICAIDX", 8) != 0 || u32(head + 8) != kVersion ||
      u32(head + 12) != 16)
    return bad("index.bin: the header is not \"PICAIDX\", version 1, 16 bytes per entry");
  if (fseek(data, 0, SEEK_END) != 0) return bad("capture.bin: cannot seek");
  const uint64_t data_size = uint64_t(ftell(data));
  uint64_t at = 16;
  uint8_t* frame = nullptr;
  bool ok = true;
  uint32_t k = 0;
  for (uint8_t entry[16]; ok; ++k) {
    const size_t got = fread(entry, 1, 16, index);
    if (got == 0 && k > 0) break;
    if (got != 16) {
      ok = bad(k == 0 ? "index.bin: no frame was recorded" : "index.bin: entry %u is cut", k);
      break;
    }
    const uint32_t size = u32(entry + 4);
    const uint64_t offset = u32(entry + 8) | uint64_t(u32(entry + 12)) << 32;
    if (u32(entry) != k) ok = bad("index.bin: entry %u names frame %u", k, u32(entry));
    else if (offset != at)
      ok = bad("frame %u: index offset 0x%llX, the frame before ends at 0x%llX", k,
               (unsigned long long)offset, (unsigned long long)at);
    else if (size < 16 || size > data_size - at)
      ok = bad("frame %u: %u bytes do not fit in capture.bin", k, size);
    if (!ok) break;
    // Whole frames only: a frame record is read, then checked, then replayed.
    uint8_t* grown = static_cast<uint8_t*>(realloc(frame, size));
    if (grown == nullptr) {
      ok = bad("frame %u: out of memory", k);
      break;
    }
    frame = grown;
    if (fseek(data, long(at), SEEK_SET) != 0 || fread(frame, 1, size, data) != size) {
      ok = bad("frame %u: cannot read capture.bin", k);
      break;
    }
    ok = one_frame(s, frame, size, k, shot, stop);
    at += size;
  }
  free(frame);
  *frames = k;
  if (ok && shot != nullptr && shot->frame >= k)
    ok = bad("frame %u: the recording has %u frames", shot->frame, k);
  return ok;
}
#endif

}  // namespace

#ifndef BOSS_REPLAY
int replay(const char* dir, const Shot* shot) {
  char path[4096];
  snprintf(path, sizeof path, "%s/capture.bin", dir);
  FILE* data = fopen(path, "rb");
  snprintf(path, sizeof path, "%s/index.bin", dir);
  FILE* index = fopen(path, "rb");
  ReplayState s;
  s.vram = static_cast<uint8_t*>(calloc(kVramSize, 1));
  s.linear = static_cast<uint8_t*>(calloc(kLinearSize, 1));
  pipeline::Pipeline pipeline(s.vram, s.linear);
  s.pipeline = &pipeline;
  s.gpu.set_renderer(&pipeline);
  uint32_t frames = 0;
  bool stop = false, ok = false;
  if (data == nullptr || index == nullptr)
    bad("%s: cannot open capture.bin and index.bin", dir);
  else if (s.vram == nullptr || s.linear == nullptr)
    bad("out of memory");
  else
    ok = run(s, data, index, shot, &frames, &stop);
  if (data != nullptr) fclose(data);
  if (index != nullptr) fclose(index);
  pipeline.finish();
  if (ok && pipeline.after_flush()) {
    bad("pica: STOP the end of the replay after draws that follow a FLUSH after %u frames", frames);
    ok = false;
    stop = true;
  }
  int code = 2;
  if (ok || stop) {
    printf("pica-replay: memory VRAM crc32 %08X linear heap crc32 %08X\n",
           png::crc32(s.vram, kVramSize), png::crc32(s.linear, kLinearSize));
    if (ok) printf("pica: END after %u frames\n", frames);
    else printf("%s\n", g_line);
    code = ok ? 0 : 3;
  } else {
    printf("pica-replay: FAIL %s\n", g_line);
  }
  free(s.vram);
  free(s.linear);
  return code;
}
#endif

// --- one frame at a time (replay.h, Session) ----------------------------------------
struct Session {
  ReplayState s;
  pipeline::Pipeline pipeline;
  uint32_t next = 0;  // the frame record expected next
  bool over = false;  // a STOP or FAIL ended the replay
  Forced forced{s};   // the test hook (session_force_draw_stop)
  Session(uint8_t* vram, uint8_t* linear) : pipeline(vram, linear) {
    s.vram = vram;
    s.linear = linear;
    s.pipeline = &pipeline;
    s.gpu.set_renderer(&pipeline);
  }
};

Session* session_open() {
  uint8_t* vram = static_cast<uint8_t*>(calloc(kVramSize, 1));
  uint8_t* linear = static_cast<uint8_t*>(calloc(kLinearSize, 1));
  if (vram == nullptr || linear == nullptr) {
    free(vram);
    free(linear);
    return nullptr;
  }
  return new Session(vram, linear);
}

int session_frame(Session* session, const uint8_t* frame, uint32_t size, uint32_t k,
                  const Shot* shot, bool live_lists) {
  if (session->over) {
    bad("the replay has ended");
    return 2;
  }
  bool stop = false;
  if (k != session->next) {
    bad("frame %u: frame %u was expected", k, session->next);
  } else if (profile::Scope parse(profile::kParse); one_frame(session->s, frame, size, k, shot, &stop, live_lists)) {
    ++session->next;
    return 0;
  }
  session->over = true;
  return stop ? 3 : 2;
}

#ifndef BOSS_REPLAY
bool session_shot(Session* session, const Shot* shot) {
  return session->next > 0 && shot->frame + 1 == session->next &&
         write_screens(session->s, *shot, shot->frame);
}
#endif

const char* session_line(const Session*) { return g_line; }

void session_leave_out_draws(Session* session) {
  session->pipeline.leave_out(&leave_out_draw, &session->s);
}
uint32_t session_left_out_kinds(const Session* session) { return session->s.kinds; }
const char* session_left_out_line(const Session* session, uint32_t i) {
  return i < session->s.kinds ? session->s.kind[i] : nullptr;
}
uint64_t session_left_out_draws(const Session* session) { return session->s.left_out; }
void session_force_draw_stop(Session* session, uint32_t frame) {
  ReplayState& s = session->s;
  s.force = &session->forced;
  s.force_from = frame;
  s.force_done = false;
}

const uint8_t* session_screen(Session* session, int screen, uint32_t* rows) {
  if (screen < 0 || screen > 1) return nullptr;
  ReplayState& s = session->s;
  *rows = kRows[screen];
  if (s.screen[screen] == nullptr) return nullptr;
  return s.screen[screen];
}

uint32_t session_screen_changes(const Session* session) { return session->s.screen_changes; }
uint32_t session_screen_changes_of(const Session* session, int screen) {
  return screen >= 0 && screen <= 1 ? session->s.screen_changes_of[screen] : 0;
}

bool session_screen_loaded(const Session* session, int screen) {
  return screen >= 0 && screen <= 1 && session->s.screen[screen] != nullptr;
}


// --- the renderer's part of a savestate (docs/savestate.md, "The renderer's part") -------------
namespace {

// renderer.bin: the header, then records (u32 type, u32 payload size, the payload), all
// little-endian, the last one END.
constexpr char kStateMagic[8] = {'O', 'O', 'T', '3', 'D', 'S', 'R', 'N'};
constexpr uint32_t kStateVersion = 1;
#ifdef PLUS_VULKAN
constexpr uint32_t kPanelVersion = 2;
#endif
constexpr uint32_t kStateEnd = 0, kStateGpu = 1, kStateScreens = 2, kStateVram = 3, kStateLinear = 4;
constexpr uint32_t kStatePage = 0x1000;

bool page_zero(const uint8_t* p) {
  // Empty pages dominate the renderer's linear heap. Compare whole
  // pages while the guest is stopped for the shared copy.
  static const uint8_t zero[kStatePage] = {};
  return memcmp(p, zero, sizeof zero) == 0;
}

// The runs of pages of `mem` (`size` bytes) that are not all zero, each a record of `type`:
// u32 offset, then the pages.
bool put_pages(FILE* f, uint32_t type, const uint8_t* mem, uint32_t size) {
  for (uint32_t at = 0; at < size;) {
    if (page_zero(mem + at)) {
      at += kStatePage;
      continue;
    }
    uint32_t end = at + kStatePage;
    while (end < size && !page_zero(mem + end)) end += kStatePage;
    const uint32_t head[3] = {type, 4 + (end - at), at};
    if (fwrite(head, 4, 3, f) != 3 || fwrite(mem + at, 1, end - at, f) != end - at) return false;
    at = end;
  }
  return true;
}

}  // namespace

namespace {

bool save_ready(Session* session) {
  if (session->over) return bad("renderer state: the replay has ended");
  ReplayState& s = session->s;
  if (s.gpu.status().stop != pica::Stop::kNone) return bad("renderer state: the processor stopped");
  if (s.expect_next < s.expect_end) return bad("renderer state: a GX command's records are pending");
#ifndef BOSS_REPLAY
  if (const char* why = session->pipeline.save_refusal())
    return bad("renderer state: %s", why);
  session->pipeline.finish();
#endif
  return true;
}

// renderer.bin's bytes (docs/savestate.md, "The renderer's part").
bool put_session(Session* session, FILE* f) {
  ReplayState& s = session->s;
  const uint32_t gpu_bytes = uint32_t(pica::Gpu::state_bytes());
  uint8_t* gpu = static_cast<uint8_t*>(calloc(gpu_bytes, 1));
  bool ok = gpu != nullptr;
  if (ok) s.gpu.save_state(gpu);
  uint32_t head[2] = {kStateVersion, session->next};
  const uint32_t screens[4] = {s.screen[0] != nullptr ? 1u : 0u, s.screen_addr[0],
                               s.screen[1] != nullptr ? 1u : 0u, s.screen_addr[1]};
  const uint32_t gpu_head[2] = {kStateGpu, gpu_bytes}, screens_head[2] = {kStateScreens, 16},
                 end[2] = {kStateEnd, 0};
#ifdef PLUS_VULKAN
  boss::PanelState panels;
  if (boss::dual) {
    head[0] = kPanelVersion;
    boss::describe_panels(panels);
    for (int i = 0; i < 2; ++i)
      for (unsigned j = 0; j < panels.count[i]; ++j) {
        const uintptr_t p = uintptr_t(boss::panel_address(i, j));
        const uint32_t n = kRowPixels * 3 * kRows[i];
        if (p - uintptr_t(s.vram) <= kVramSize - n)
          panels.address[i][j] = kVramBase + (p - uintptr_t(s.vram));
        else if (p - uintptr_t(s.linear) <= kLinearSize - n)
          panels.address[i][j] = kLinearBase + (p - uintptr_t(s.linear));
        else ok = false;
      }
    ok = ok && panels.valid(screens);
  }
#endif
  ok = ok && fwrite(kStateMagic, 1, 8, f) == 8 && fwrite(head, 4, 2, f) == 2 &&
       fwrite(gpu_head, 4, 2, f) == 2 && fwrite(gpu, 1, gpu_bytes, f) == gpu_bytes &&
       fwrite(screens_head, 4, 2, f) == 2 && fwrite(screens, 4, 4, f) == 4 &&
       put_pages(f, kStateVram, s.vram, kVramSize) && put_pages(f, kStateLinear, s.linear, kLinearSize) &&
#ifdef PLUS_VULKAN
       (!boss::dual || boss::write_panels(f, panels)) &&
#endif
       fwrite(end, 4, 2, f) == 2;
  free(gpu);
  return fflush(f) == 0 && ok;
}

}  // namespace

bool session_save(Session* session, FILE* f) {
  return save_ready(session) && (put_session(session, f) || bad("renderer state: cannot write it"));
}

bool session_save(Session* session, const char* path) {
  if (!save_ready(session)) return false;
  char tmp[4200];
  if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= int(sizeof tmp)) return bad("renderer state: the path is too long");
  FILE* f = fopen(tmp, "wb");
  if (f == nullptr) return bad("renderer state: cannot create %s", tmp);
  bool ok = put_session(session, f);
  ok = fsync(fileno(f)) == 0 && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok || rename(tmp, path) != 0) {
    remove(tmp);
    return bad("renderer state: cannot write %s", path);
  }
  return true;
}

// With no destination, read every memory record through the GPU record buffer.
static bool read_memory(FILE* f, uint8_t* dest, uint8_t* scratch, size_t n) {
  if (dest != nullptr) return fread(dest, 1, n, f) == n;
  while (n != 0) {
    const size_t chunk = n < sizeof(pica::Gpu) ? n : sizeof(pica::Gpu);
    if (fread(scratch, 1, chunk, f) != chunk) return false;
    n -= chunk;
  }
  return true;
}

#ifdef PLUS_VULKAN
using CheckLayout = PanelSizes;
#else
struct CheckLayout;
#endif

// A launcher worker has no session. Do not write its failures to the
// live player's diagnostic buffer after a cancelled search.
static bool read_session(const char* path, uint32_t* frame, Session* session,
                         const CheckLayout* layout = nullptr) {
  FILE* f = fopen(path, "rb");
  if (f == nullptr) return !layout && bad("renderer state: cannot open %s", path);
  auto* scratch = session == nullptr ? new (std::nothrow) pica::Gpu : nullptr;
  auto* processor = session == nullptr ? scratch : &session->s.gpu;
  uint8_t* gpu = static_cast<uint8_t*>(malloc(pica::Gpu::state_bytes()));
  const char* why = processor == nullptr || gpu == nullptr ? "out of memory" : nullptr;
  char magic[8];
  uint32_t head[2] = {};
  if (why == nullptr && (fread(magic, 1, 8, f) != 8 || fread(head, 4, 2, f) != 2 ||
                         memcmp(magic, kStateMagic, 8) != 0))
    why = "not a renderer state of this version";
#ifdef PLUS_VULKAN
  const bool vulkan = (layout || boss::dual) && head[0] == kPanelVersion;
  bool seen_panels = false;
  boss::PanelState panels;
  const uint8_t* address[2][boss::PanelState::slots] = {};
#else
  constexpr bool vulkan = false;
#endif
  if (why == nullptr && head[0] != kStateVersion && !vulkan)
    why = "not a renderer state of this version";
  uint32_t seen_gpu = 0, seen_screens = 0;
  uint32_t screens[4] = {};
  for (bool end = false; why == nullptr && !end;) {
    uint32_t rec[2];
    if (fread(rec, 4, 2, f) != 2) {
      why = "the file ends early";
      break;
    }
    const uint32_t type = rec[0], n = rec[1];
    if (type == kStateEnd) {
      end = n == 0;
      if (!end) why = "an END record with a payload";
    } else if (type == kStateGpu) {
      if (n != pica::Gpu::state_bytes() || seen_gpu++ != 0 || fread(gpu, 1, n, f) != n ||
          !processor->load_state(gpu, n))
        why = "the GPU record is not this build's or holds what no list leaves";
    } else if (type == kStateScreens) {
      if (n != 16 || seen_screens++ != 0 || fread(screens, 4, 4, f) != 4 || screens[0] > 1 || screens[2] > 1)
        why = "the SCREENS record is malformed";
#ifdef PLUS_VULKAN
    } else if (type == boss::PanelState::record && vulkan) {
      // The validation pass has no session. Consume even the raw pixels
      // without changing any live bindings or submitting GPU work.
      std::vector<uint8_t> pixels;
      auto image = [&](int i, unsigned j, uint32_t size) {
        if (!session) return read_memory(f, nullptr, gpu, size);
        pixels.resize(size);
        if (fread(pixels.data(), 1, size, f) != size) return false;
        address[i][j] = place(session->s, panels.address[i][j], kRowPixels * 3 * kRows[i]);
        boss::upload_panel(i, j, pixels.data());
        return true;
      };
      if (seen_panels || !seen_screens ||
          !panels.read(f, n, screens, mapped, image, layout ? *layout : panel_sizes))
        why = "the Vulkan panel record is malformed";
      seen_panels = true;
#endif
    } else if (type == kStateVram || type == kStateLinear) {
      const uint32_t size = type == kStateVram ? kVramSize : kLinearSize;
      uint8_t* mem = session == nullptr ? nullptr : type == kStateVram ? session->s.vram : session->s.linear;
      uint32_t at = 0;
      if (n < 4 + kStatePage || (n - 4) % kStatePage != 0 || fread(&at, 4, 1, f) != 1 ||
          at % kStatePage != 0 || n - 4 > size || at > size - (n - 4) ||
          !read_memory(f, mem ? mem + at : nullptr, gpu, n - 4))
        why = "a memory record is malformed or lies outside its memory";
    } else {
      why = "a record of unknown type";
    }
  }
  if (why == nullptr && (seen_gpu != 1 || seen_screens != 1)) why = "the GPU or SCREENS record is missing";
#ifdef PLUS_VULKAN
  if (!why && vulkan && !seen_panels) why = "the Vulkan panel record is missing";
#endif
  if (why == nullptr && fgetc(f) != EOF) why = "bytes after the END record";
  if (why == nullptr && ferror(f)) why = "read error";
  fclose(f);
  delete scratch;
  free(gpu);
  // Each screen loaded at the save is shown again from the same framebuffer, as load_screens()
  // placed it (its whole framebuffer inside VRAM or the linear heap).
  for (int i = 0; why == nullptr && i < 2; ++i) {
    if (screens[2 * i] == 0) continue;
    const uint32_t addr = screens[2 * i + 1], size = kRowPixels * 3 * kRows[i];
    if (!mapped(addr, size)) why = "a screen's framebuffer lies outside VRAM and the linear heap";
    else if (session != nullptr) {
      session->s.screen_addr[i] = addr;
      session->s.screen[i] = place(session->s, addr, size);
    }
  }
  if (why != nullptr) return !layout && bad("renderer state: %s: %s", path, why);
#ifdef PLUS_VULKAN
  if (session && vulkan) boss::load_panels(panels, address);
#endif
  *frame = head[1];
  return true;
}

bool session_check_state(const char* path, uint32_t expected) {
  uint32_t frame;
  if (!read_session(path, &frame, nullptr)) return false;
  return frame == expected || bad("renderer state: frame %u differs from guest frame %u", frame, expected);
}

#ifdef PLUS_VULKAN
bool session_check_panels(const char* path, uint32_t expected, int native, const int w[2], const int h[2]) {
  const auto layout = boss::panel_layout(native, w, h);
  uint32_t frame;
  return read_session(path, &frame, nullptr, &layout) && frame == expected;
}
#endif

Session* session_open_state(const char* path, uint32_t* frame) {
  Session* session = session_open();
  if (session == nullptr) {
    bad("renderer state: %s: out of memory", path);
    return nullptr;
  }
  if (!read_session(path, frame, session)) {
    session_close(session);
    return nullptr;
  }
  session->next = *frame;
  return session;
}

uint32_t session_next(const Session* session) { return session->next; }

void session_close(Session* session) {
  uint8_t* vram = session->s.vram;
  uint8_t* linear = session->s.linear;
  delete session;
  free(vram);
  free(linear);
}
