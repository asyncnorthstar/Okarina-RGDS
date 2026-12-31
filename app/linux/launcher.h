// The standalone launcher's software panels. Android supplies a bitmap,
// BananaOS supplies a staging buffer for its display.
#pragma once

#include "text.h"

namespace launcher {
constexpr int kPauseMs = 3000;

struct Home {
  const char* model;
  const char* version;
  const char* region;
  int language;
  bool card = false;
  const char* last_save = "";  // Local time of the last in-game save, if available.
  bool autostart = true;
};

// Hit testing uses the same physical pixel rows as the drawing code.
struct Rows {
  int y, height, left;
};

// Android starts at Game. Both platforms use the same upper panel throughout startup.
enum class Step { Package, Game, Install, Graphics, Start };
void startup_title(const text::Canvas& canvas, const char* model, const char* version,
                   int64_t elapsed_ms, text::Startup startup, Step step);
// For Package, Game and Install. Negative progress means the total is unknown.
// Only the Android game check returns a row for Cancel.
Rows import_progress(const text::Canvas& canvas, Step step, int percent, int64_t elapsed_ms,
                     text::Startup startup, const char* location = "");
constexpr int kFlashMs = 450;
void graphics_progress(const text::Canvas& canvas, text::Progress progress, int64_t elapsed_ms,
                       text::Startup startup, int finish_ms);

// Home is absent in the installer and the options menu. With autostart
// enabled, the countdown runs while paused_ms is negative. The animation
// clock is independent of the countdown.
// Each line on the lower panel is an action. A negative selection shows
// a passive hint instead. A progress value of 0..100 adds a progress bar.
Rows draw(const text::Canvas& canvas, const char* label, bool top, const Home* home,
          int64_t elapsed_ms, int paused_ms, int progress = -1, int selected = 0);
// After the countdown fades, only the pointer needs a new frame.
text::Rect animate_pointer(const text::Canvas& canvas, Rows rows, int selected, int64_t elapsed_ms);
void preview(const text::Canvas& canvas, const char* label, const char* path);
void guide(const text::Canvas& canvas, const char* heading, const char* copy,
           const char* folder, const char* search, const char* note);
}  // namespace launcher
