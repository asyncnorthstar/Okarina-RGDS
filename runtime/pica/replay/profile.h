// Where a replayed frame's time goes: the time of each stage
// of the replay, summed, for the per-stage breakdown in docs/perf.md. Off unless a caller turns it
// on (the app with --ei profile 1 or 2); then each Scope adds the time spent in its stage,
// exclusive: entering a stage pauses the one around it, so the stages add up to the time spent
// in them. CPU times include waits for GPU completion.
#pragma once

#include <stdint.h>

namespace profile {

enum Stage : int {
  kParse,         // session_frame() outside every stage below: records, command lists, registers
  kDraw,          // Pipeline::draw() on the CPU: vertex and index uploads, state, Vulkan calls
  kFlush,         // framebuffer flush
  kLoad,          // loading render targets from VRAM: tiled to linear, upload
  kGpuWait,       // GPU completion
  kReadColour,    // readback of a colour buffer
  kDetileColour,  // linear to tiled, colour
  kDepthPass,     // depth readback
  kDetileDepth,   // linear to tiled, depth and stencil
  kTransfer,      // DisplayTransfer
  kShader,        // round 111: a vertex or fragment shader not in its cache: translated,
                  // compiled and linked (the cache's misses only)
  kTexUpload,     // round 111: a texture not in its cache: decoded and uploaded
  // Round 119: parts of kDraw (Pipeline::draw), which is what is left of it.
  kDrawArrays,    // the index scan and the index and vertex arrays' copies into the streams
  kDrawConfig,    // the shader, combiner, texture unit and fragment registers decoded, the caches
                  // looked up (a miss's build is kShader)
  kDrawVk,        // pipeline and descriptor binding, draw submission
  kStages
};

extern bool on;      // accumulate (default false)
extern uint64_t ns[kStages];
extern uint64_t count[kStages];  // round 111: how often each stage was entered (a Scope's start)
uint64_t now_ns();
// Clears every stage's sum and count.
void reset();

class Scope {
 public:
  explicit Scope(Stage s);
  ~Scope();
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;

 private:
  int previous_ = -1;
  bool active_ = false;
};

}  // namespace profile
