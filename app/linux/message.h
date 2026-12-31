// okarina-linux --message: a text on the panels and a key to answer it,
// for BananaOS, whose menu shows nothing of what a program it starts prints. Okarina.sh and run.sh
// use it for a refused dump, the install's result and the uninstall question; it is also callable
// from okarina-linux itself (show()) for a later text such as a first start's progress.
//
// The panels: each gets a dumb buffer (a linear XRGB8888 buffer the CPU draws into, "suitable for
// scanout", made with DRM_IOCTL_MODE_CREATE_DUMB, added as a framebuffer and mapped with
// DRM_IOCTL_MODE_MAP_DUMB: `docs/reference/drm dumb buffers (excerpts) - kernel.org.txt`) shown by
// a mode set (drmModeSetCrtc, `docs/reference/drm-kms.7 - libdrm.html`), no GPU. The
// text goes on the top panel, the keys that answer it on the bottom one. When the answer has come
// each framebuffer is removed, which disables its CRTC ("removing a framebuffer currently in-use
// on an enabled plane will disable that plane", the same page), and the device is closed: the
// panels are left off, as okarina-linux leaves them after a game, for BananaOS's menu to set its
// own mode when it takes them back.
//
// The answer: a press (EV_KEY value 1; not a repeat, not a release) of one of the asked joypad
// keys, by the labels pad_bit (evdev.h) gives them, or of the home key, read from the evdev
// devices classify() names (`docs/reference/Linux input event codes - kernel.org.txt`). Presses
// made before the text is shown are not read: the devices are opened after it. Nothing is grabbed.
#ifndef APP_LINUX_MESSAGE_H
#define APP_LINUX_MESSAGE_H

#include <linux/input.h>
#include <stddef.h>
#include <stdint.h>

#include <vector>

#include "drm_ops.h"
#include "kms.h"
#include "pad_repeat.h"
#include "text.h"

namespace kms {
struct Device;
}

namespace message {

// The home key's answer, beside the joypad's PAD bits (evdev.h pad_bit).
constexpr uint32_t kHome = 1u << 31;

// "a,y" or "any" into PAD bits: a b x y l r start select up down left right, comma-separated;
// "any" all of them. False on an unknown name or an empty list.
bool parse_keys(const char* list, uint32_t* mask);
// The name of one answer bit ("a", "home", ...); "none" for 0.
const char* key_name(uint32_t bit);
// The answer an event of a device with `role` (evdev.h Role) gives, `pad` being the PAD bit of its
// code (evdev::pad_bit): that bit for a joypad key pressed that is in `mask`, kHome for a press of
// the home device's key; 0 otherwise.
uint32_t answer(int role, const struct input_event& e, uint32_t pad, uint32_t mask);
// The bottom panel's default text for `mask`: "Press A" or "Press A or Y" and so on.
void keys_text(uint32_t mask, char* out, size_t out_size);

// Shows `top` and `bottom` on the two panels (already chosen, kms::choose) and waits up to
// timeout_s seconds (0: no limit) for an answer from `mask` or the home key, read from the evdev
// devices under `input_dir`. 1 with *key the answer, 0 when the time ran out (*key 0), -1 with
// `err` when the panels cannot be shown.
int show(kms::Device* device, const kms::Panel panels[2], const char* top, const char* bottom,
         uint32_t mask, int timeout_s, const char* input_dir, uint32_t* key, char* err,
         size_t err_size);

// Up/Down move the cursor and pause automatic start. SELECT only pauses.
// Left/Right change a value once, and only on adjustable rows.
// A confirms the selected row. B goes back from any row. Ordinary player
// messages still wait for one of the keys in their mask.
struct Selection {
  static constexpr uint32_t kConfirm = 1u << 0, kBack = 1u << 1;  // A and B in evdev::pad_bit.
  static constexpr uint32_t kPrevious = 1u << 5, kNext = 1u << 4;
  static constexpr uint32_t kKeys = kConfirm | kBack;
  int count = 0, index = 0;
  int64_t paused_at = -1;
  PadRepeat repeat{};
  std::vector<bool> adjustable{};
  bool move(const input_event& event, int64_t elapsed);
  bool tick(int64_t elapsed);
  uint32_t change(const input_event& event) const;
};

// The callback receives milliseconds since the start of the wait.
int wait_for_key(uint32_t mask, int timeout_s, const char* input_dir, uint32_t* key,
                 void (*redraw)(void*, int64_t) = nullptr, void* data = nullptr,
                 Selection* selection = nullptr);

// Text on the panels that the program changes while it works (including the first start's
// progress), without waiting for a key: open() makes and shows a dumb buffer on each panel,
// draw() redraws them, close() removes them (the panels go off, as after show()). Each text is
// drawn whole into memory first and then copied into the scanned-out buffer, so a panel shows the
// old text or the new one, never a cleared one between them.
// The standalone renderer returns the panel area that changed.
using Paint = text::Rect (*)(void*, const text::Canvas&, const char*, bool top, int64_t elapsed_ms);
struct Board {
  kms::Dumb b[2];
  uint32_t* canvas[2] = {nullptr, nullptr};
  bool open = false;
  int64_t opened_ms = 0;
  // Keep the lights in sync across installer and player processes. Limit
  // the time passed to the floating-point animation on long-running devices.
  int64_t title_ms(int64_t elapsed) const { return opened_ms % 86400000 + elapsed; }
  text::Progress progress;
  Paint paint = nullptr;
  void* data = nullptr;
};
// False with `err` when the panels cannot be shown (nothing is left made).
bool board_open(kms::Device* device, const kms::Panel panels[2], Board* board, char* err,
                size_t err_size, Paint paint = nullptr, void* data = nullptr,
                const char* top = "", const char* bottom = "");
bool board_open_graphics(kms::Device* device, const kms::Panel panels[2], Board* board,
                         text::Progress initial, char* err, size_t err_size);
void board_animate(Board* board, const kms::Panel panels[2]);
void board_finish(Board* board, const kms::Panel panels[2]);
void board_draw(Board* board, const kms::Panel panels[2], const char* top, const char* bottom,
                int64_t elapsed_ms = 0);
void board_close(kms::Device* device, Board* board);

}  // namespace message

#endif  // APP_LINUX_MESSAGE_H
