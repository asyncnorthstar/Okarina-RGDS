#pragma once

#include <stdint.h>

// Match the Android launcher's D-pad timing. A slow frame must never
// turn a held direction into a burst of steps.
struct PadRepeat {
  int key = 0;
  int64_t pressed_ms = 0, next_ms = 0;

  void press(int direction, int64_t now_ms) {
    key = direction;
    pressed_ms = now_ms;
    next_ms = now_ms + 350;
  }

  bool due(int64_t now_ms) {
    if (!next_ms || now_ms < next_ms) return false;
    next_ms = now_ms + (now_ms - pressed_ms >= 1500 ? 55 : 90);
    return true;
  }
};
