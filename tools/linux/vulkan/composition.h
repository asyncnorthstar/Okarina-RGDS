#pragma once
#include <stdbool.h>
#include <stdint.h>

// Placement and counter rectangles count from the bottom left. The menu
// canvas is RGBA, top row first. Change its sequence whenever repainted.
// Optional readbacks are full-size RGBA, bottom row first. Grab precedes
// the menu, shot includes it. The caller owns all buffers.
typedef struct {
  int x, y, w, h, filter;
  const int (*rects)[4];
  int rect_count;
  const uint32_t *overlay;
  int overlay_w, overlay_h;
  uint64_t overlay_sequence;
  uint8_t *grab, *shot;
  bool wait;
  uint64_t *acquire_ns; // Optional time until the display slot can be reused.
  bool average; // The guest requests a 2x1 box average before panel filtering.
  // Extra transparency, 0 leaves the canvas unchanged. With no CPU
  // canvas, a nonzero fade reuses the matching uploaded menu texture.
  uint8_t overlay_fade;
} PanelComposition;

#ifdef __cplusplus
namespace boss {
using Composition = PanelComposition;
bool compose(int index, const Composition &picture);
bool flip(int index);
void release_display();
void wait_game();
} // namespace boss
extern "C" {
#endif
bool compose_screen(int index, int slot, int visible_width, const PanelComposition *picture);
bool flip_screen(int index);
void close_display(void);
void wait_display(void);
#ifdef __cplusplus
}
#endif
