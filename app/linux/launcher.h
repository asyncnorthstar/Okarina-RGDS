// The standalone launcher's software panels. Android supplies a bitmap,
// BananaOS supplies a staging buffer for its display.
#pragma once

#include "text.h"

namespace state_picture { struct Picture; }

namespace launcher {
constexpr int kPauseMs = 3000;

// Geist for the in-game menu. Lines are UTF-8. The ink and the opaque
// canvas use the same byte order. Align x to the left (0), centre (.5) or right (1).
float geist_width(const char* line, float size, bool bold);
void geist_put(const text::Canvas& canvas, const char* line, float size, bool bold,
               float x, float center_y, uint32_t color, float align);

struct Home {
  const char* model;
  const char* version;
  const char* region;
  int language;
  bool card = false;
  const char* last_save = "";  // Local time of the last in-game save, if available.
  bool autostart = false;
  const char* free_space = "";  // Localized, for the same volume as the storage label.
};

// Hit testing uses the same physical pixel rows as the drawing code.
struct Rows {
  int y, height, left;  // left is the label column. Zero for buttons without a pointer.
};

// Keep the two row indices across redraws. The last full redraw retires the
// old highlight, even if the display skipped the end of the transition.
struct Selection {
  int row = -1, previous = -1;
  uint32_t start_ms = 0;
  bool moving() const { return previous >= 0; }
  float frame(int selected, uint32_t now_ms);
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
// Each line on the lower panel is one action. A leading tab starts a group.
// Two leading tabs on the second of two actions mark a destructive confirmation.
// A tab after the label introduces detail inside the same touch row.
// A negative selection shows a passive hint. A progress value of 0..100 adds a bar.
// Only Options passes a language without a Home. Pass a thumbnail only
// while Continue has focus. It shares the row's existing touch target.
Rows draw(const text::Canvas& canvas, const char* label, bool top, const Home* home,
          int64_t elapsed_ms, int paused_ms, int progress = -1, int selected = 0,
          int options_language = -1, Selection* transition = nullptr,
          const state_picture::Picture* thumbnail = nullptr);
// After the countdown fades and the selection settles, only the pointer moves.
text::Rect animate_pointer(const text::Canvas& canvas, Rows rows, int selected, int64_t elapsed_ms);
void load_picture(const char* path, state_picture::Picture* out);
void preview(const text::Canvas& canvas, const char* label, const char* path);
void guide(const text::Canvas& canvas, const char* heading, const char* copy,
           const char* folder, const char* search, const char* note);
}  // namespace launcher
