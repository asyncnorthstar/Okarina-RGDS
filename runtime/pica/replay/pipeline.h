// Device and headless implementations of the PICA renderer interface.
#pragma once
#include "hud.h"
#include "kept.h"
#include "targets.h"
#include "transfer.h"
#include "combiner.h"
#include "fog.h"
#include "texunit.h"

namespace reference {
struct Renderer;
}
namespace boss {
void written(uint32_t addr, uint32_t size);
}
namespace pipeline {
constexpr uint32_t kLeverHud = 1u << 4, kLeverWords = 1u << 11;
constexpr uint32_t kRendererLevers = kLeverHud | kLeverWords;
constexpr uint32_t renderer_levers(uint32_t lever, bool top_fills_panel) {
  return lever & (kLeverWords | (top_fills_panel ? kLeverHud : 0u));
}
extern uint32_t levers;

// z_ndc = -z/w. Vulkan interpolates between offset and offset - scale,
// in either order. Neither renderer enables unrestricted depth ranges.
inline uint32_t depth_range_stop(const pica::Draw& d) {
  if (!(d.depth_offset >= 0 && d.depth_offset <= 1)) return 0x04E;
  const float end = d.depth_offset - d.depth_scale;
  if (!(end >= 0 && end <= 1)) return 0x04D;
  return pica::kNumRegs;
}

#ifdef BOSS_REPLAY
// The Vulkan player owns both panels and all mesh and shader caches. PICA flush
// and invalidate refer to the framebuffer cache. There is no staged write-back
// here: display_transfer and copy_colour resolve the ordered draws themselves.
class Pipeline final : public pica::Renderer {
 public:
  Pipeline(const uint8_t* vram, const uint8_t* linear) : vram_(vram), linear_(linear) {}
  bool flush(const pica::Gpu&, uint32_t*) override { return true; }
  bool invalidate(const pica::Gpu&, uint32_t*) override { return true; }
  bool draw(const pica::Gpu& gpu, const pica::Draw& d, uint32_t* stop) override;
  void written(uint32_t addr, uint32_t size) { boss::written(addr, size); }
  using LeftOut = bool (*)(void*, const pica::Gpu&, uint32_t);
  void leave_out(LeftOut fn, void* ctx) { left_out_ = fn, left_out_ctx_ = ctx; }
  bool left_out(const pica::Gpu& gpu, uint32_t stop) override {
    return !failure_ && left_out_ && left_out_(left_out_ctx_, gpu, stop);
  }
  const char* failure() const { return failure_; }

 private:
  const char* failure_ = nullptr;
  const uint8_t* vram_;
  const uint8_t* linear_;
  hud::Classifier hud_;
  LeftOut left_out_ = nullptr;
  void* left_out_ctx_ = nullptr;
};
#else
class Pipeline final : public pica::Renderer {
 public:
  Pipeline(uint8_t* vram, const uint8_t* linear);
  ~Pipeline();
  Pipeline(const Pipeline&) = delete;
  Pipeline& operator=(const Pipeline&) = delete;
  bool flush(const pica::Gpu&, uint32_t*) override;
  bool invalidate(const pica::Gpu&, uint32_t*) override;
  bool draw(const pica::Gpu&, const pica::Draw&, uint32_t*) override;
  bool sync(uint32_t addr, uint32_t size, bool write);
  void written(uint32_t addr, uint32_t size);
  void finish();
  void display_transfer(const pica::Transfer&, uint32_t src, uint32_t dst);
  void screen_size(uint32_t& width, uint32_t& height) const;
  bool screen(uint32_t addr, uint32_t rows, uint8_t* rgba) const;
  bool after_flush() const;
  const char* save_refusal() const;
  const char* stop_case() const { return stop_[0] ? stop_ : nullptr; }
  void forget_stop_case() { stop_[0] = 0; }
  const char* failure() const;
  using LeftOut = bool (*)(void*, const pica::Gpu&, uint32_t);
  void leave_out(LeftOut fn, void* ctx) { left_out_ = fn, left_out_ctx_ = ctx; }
  bool left_out(const pica::Gpu& gpu, uint32_t stop) override {
    return left_out_ && left_out_(left_out_ctx_, gpu, stop);
  }

 private:
  reference::Renderer* renderer_;
  char stop_[320] = {};
  LeftOut left_out_ = nullptr;
  void* left_out_ctx_ = nullptr;
};
#endif
}  // namespace pipeline
