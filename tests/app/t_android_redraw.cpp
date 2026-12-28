// Android render decisions on the host. Exercise present() with a simulated
// pair of windows and no presentation timestamps (submission FPS fallback).
#include <cassert>
#include "app.cpp"

static bool missing[2], timeout, lose, resized;
static bool menu_drawn[2];

bool android_stale(int i) { return missing[i]; }
int android_begin(int i, int* width, int* height, bool* changed) {
  *changed = missing[i];
  missing[i] = false;
  if (timeout) return 0;
  *width = resized ? 800 : 640;
  *height = 480;
  return 1;
}

namespace boss {
bool compose(int i, const Composition& c) {
  menu_drawn[i] = c.overlay != nullptr;
  return true;
}
bool flip(int i) {
  missing[i] = lose;
  return true;
}
}  // namespace boss

void app_log(const char*, ...) {}
void input_place(int, int, int, int, int) {}
namespace platform {
bool frame_times_on(void*, void*) { return false; }
bool frame_time_supported(void*, void*, Stamp) { return false; }
bool frame_times(void*, void*, uint64_t, int, const Stamp*, int64_t*) { return false; }
bool compositor_timing(void*, void*, int64_t*) { return false; }
bool next_frame(void*, void*, uint64_t*) { return false; }
bool present_at(void*, void*, int64_t) { return false; }
}  // namespace platform

int main() {
  Screen screen[2];
  DisplayClock clock;
  g_surface[0] = &screen[0];
  g_surface[1] = &screen[1];
  auto draw = [&](int i, bool picture = false) {
    uint64_t swap = 0, buffer = 0;
    assert(present({}, screen[i], 1, 240, 240, i ? 320 : 400, i,
                   &swap, clock, picture, &buffer, nullptr));
  };
  auto skip_static = [&] { return skip_present(kSkipChanged, 0, 0, redraw_pending(screen), false); };
  draw(0, true);
  draw(1);
  assert(skip_static() && clock.rate.open == 1);

  timeout = true;
  draw(0, true);
  assert(!skip_static() && clock.rate.open == 1);
  timeout = false;
  draw(0, true);
  assert(skip_static() && clock.rate.open == 2);

  lose = true;
  draw(1);
  assert(!skip_static());
  lose = false;
  // Reopening the bottom swapchain also retired the already drawn top.
  missing[0] = true;
  draw(1);
  assert(!skip_static() && !panel_current(screen[0], 0));
  draw(0);
  assert(skip_static() && clock.rate.open == 2);

  // The resize callback finishes before the sleeping menu sees the pause.
  g_overlay.menu = true;
  resized = true;
  ++g_surfaces_made;
  assert(needs_redraw(screen));
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < 2; ++i) {
      overlay_canvas(i, screen[i].width, screen[i].height, i ? 2 : 1);
      draw(i);
      assert(menu_drawn[i] == (pass == 1));
    }
    assert(needs_redraw(screen) == (pass == 0));
  }
  for (auto* p : g_overlay.px) free(p);
  puts("ok:   Android static panel retry, paired swapchain loss and menu resize");
}
