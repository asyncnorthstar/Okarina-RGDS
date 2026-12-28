// The ALSA thread and the AAudio callback each own one reader. Only the
// counters are shared with the render thread.
#pragma once

#include <stdlib.h>
#include <time.h>

#include <algorithm>
#include <atomic>

#include "../../runtime/shared/boundary.h"
#include "resample.h"

namespace audio {

struct RingReader {
  std::atomic<uint32_t> blocks{0};
  std::atomic<uint64_t> first_ns{0}, last_ns{0};
  std::atomic<bool> bad{false};

  void reset_counts() {
    blocks.store(0);
    first_ns.store(0);
    last_ns.store(0);
    bad.store(false);
  }

  // A route change starts a new stream but keeps the run's counters.
  bool init(uint32_t rate) {
    pos = count = 0;
    single = getenv("AUDIO_SINGLE_BLOCK") != nullptr;
    return resample::init(&rs, boundary::kAudioRate, rate);
  }

  bool pending() const { return pos < count; }

  size_t pull(boundary::Map* m, int16_t* out, size_t limit) {
    if (!m || bad.load(std::memory_order_relaxed)) return 0;
    size_t done = 0;
    while (done < limit) {
      // Use any leftover samples before sizing the next read. Never free
      // blocks for a later period, since the read position paces the guest.
      if (!pending()) {
        bool broken;
        const uint32_t n = boundary::read_audio(*m, samples, blocks_for(limit - done), &broken);
        if (!n) {
          if (broken) bad.store(true, std::memory_order_relaxed);
          break;
        }
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        const uint64_t now = uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec);
        if (!blocks.fetch_add(n, std::memory_order_relaxed))
          first_ns.store(now, std::memory_order_relaxed);
        last_ns.store(now, std::memory_order_relaxed);
        pos = 0;
        count = n * kFrame;
      }
      size_t used;
      done += resample::run(&rs, samples + pos * 2, count - pos, out + done * 2,
                            limit - done, &used);
      pos += used;
    }
    return done;
  }

 private:
  static constexpr uint32_t kFrame = boundary::kAudioFrameSamples;
  // Enough for the RG DS's 960-frame burst at 48 kHz. Larger requests
  // and short reads continue in the same loop.
  static constexpr uint32_t kBatch = 8;
  bool single = false;
  resample::Linear rs;
  int16_t samples[kBatch * kFrame * resample::kChannels];
  size_t pos = 0, count = 0;

  uint32_t blocks_for(size_t frames) const {
    if (single) return 1;
    // Take the input still owed for the first output position, then
    // advance to the last. Its right neighbour also has to be present
    // even at frac 0, so we need one more sample than 'left'.
    const uint64_t steps = frames - 1;
    const uint64_t left = rs.owed + (rs.frac + steps * rs.in_rate) / rs.out_rate;
    return uint32_t(std::min<uint64_t>(1 + left / kFrame, kBatch));
  }
};

}  // namespace audio
