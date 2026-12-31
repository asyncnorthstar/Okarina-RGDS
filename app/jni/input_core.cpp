// The app's input half, without the platform: the platform's input
// events (Android: Input.java through the JNI entry points of input.cpp; okarina-linux: the evdev
// reader, app/linux/evdev.cpp) become one sample in the boundary's input block
// (runtime/shared/boundary.h, "Input"), written by the platform's input thread and (its angles)
// the sensor thread, one at a time under g_mu (below). The guest copies the latest sample into
// HID's shared memory once per frame (runtime/hle/ipc_hid.cpp).
//
// A touch is mapped to the 3DS bottom screen as the app draws it (app.cpp, present():
// the image at the largest size its surface holds, centred, blit.h; on the RG DS 2.0x,
// the whole lower panel): input.h, touch_pixel. A finger off the image, or before the first
// frame placed it, is no touch: the 3DS has no touch outside its screen, and nothing is clamped
// onto the edge.
//
// The left stick is the circle pad (input.h, stick_cpad), and every sample goes
// through boundary::write_sample, whose latch keeps a press shorter than one guest frame for the
// next frame the guest reads.
//
// The control page is used only under g_mu: input_attach (the render thread) swaps it under the
// lock, so once input_attach(nullptr) has returned no input-thread write into the old page is in
// flight, and the render thread may unmap it - as it does between the runs of a savestate's load
// (app.cpp, run()) while the input thread goes on taking events.
//
// The sensor thread (motion.cpp) writes the sample's angles (input_gyro). The
// sample's two writers take turns under g_mu: each changes its own fields of g_sample and writes
// the whole sample (boundary::write_sample) inside the lock, so the boundary's input block still
// has one writer at a time (its sequence lock needs no more), every sample holds the newest
// buttons, stick, touch and angles together, and the latch sees every sample in order. A field is
// read outside the lock only by the thread that writes it: the functions of namespace input are
// called by one thread, the platform's input thread (input.h).
#include <math.h>

#include <atomic>
#include <mutex>

#include "app_core.h"
#include "app_log.h"
#include "input.h"
#include "menu.h"

namespace {

std::mutex g_mu;                         // g_control, and every write through it
boundary::Control* g_control = nullptr;  // under g_mu: set by the render thread, used by the input thread
int g_place[5];                          // x, y, w, h, width; valid once g_placed is 1
uint32_t g_placed = 0;
boundary::Input g_sample;                // the input thread's latest sample
boundary::Latch g_latch;                 // latched buttons, under g_mu
uint32_t g_pad_held = 0;                 // the pad as the platform gave it last, SELECT included
// The in-game menu (menu.h; input thread only). While it is open the game gets nothing: at its
// opening the buttons, the stick and the touch are released for the game, and the pad's presses
// become the menu's keys. g_menu_mask holds the buttons that were down when it closed: they stay
// up for the game until released, so the A that chose "Resume" is not the game's A.
bool g_menu_was = false;
std::atomic<int> g_menu_direction{-1};
uint32_t g_menu_mask = 0;
bool g_touching = false;                 // a finger is on the bottom screen, as the platform says
bool g_touch_mask = false;               // it was there when the menu opened or closed: nobody's
                                         // until it is lifted
float g_stick[2] = {0, 0};               // the stick as the platform gave it last
uint32_t g_finger_xy = 0, g_finger = 0;  // the real finger (input thread only)
// Remember physical presses even across a menu. Releasing the most recent
// mapped touch restores the previous one.
enum Binding { kL2, kR2, kL3, kR3, kUp, kDown, kLeft, kRight, kBindings };
std::atomic<int> g_binding[kBindings] = {};
struct Button { bool down; uint32_t boots; };
Button g_button[kUp] = {};  // L2 through R3. Directions are in g_pad_held.
struct Contact { Binding key; uint32_t xy; };
Contact g_contacts[kBindings];
int g_count = 0;

void contact(Binding key, uint32_t xy) {
  for (int i = 0; i < g_count; ++i) {
    if (g_contacts[i].key != key) continue;
    for (int j = i + 1; j < g_count; ++j) g_contacts[j - 1] = g_contacts[j];
    --g_count;
    break;
  }
  if (xy) g_contacts[g_count++] = {key, xy};
}

std::atomic<int> g_dead_zone{10};        // percent (input_dead_zone)

// Changes the sample by `set` and writes it, under g_mu.
template <class F>
void publish(F set) {
  std::lock_guard<std::mutex> l(g_mu);
  set(g_sample);
  if (g_control != nullptr) boundary::write_sample(*g_control, g_latch, g_sample);
  // Before the boundary exists the sample is only kept: it is written with the next event.
}

uint32_t cpad_now() {
  return stick_cpad(g_stick[0], g_stick[1], float(g_dead_zone.load(std::memory_order_relaxed)) / 100.0f);
}

// Publish a direction and its touch together. Physical directions still reach
// the game's own menus. The real finger takes priority over all mapped touches.
void set_buttons() {
  uint32_t pad = g_pad_held & ~g_menu_mask;
  for (const auto& button : g_button) pad |= button.boots;
  const uint32_t xy = g_finger ? g_finger_xy : g_count ? g_contacts[g_count - 1].xy : 0;
  const uint32_t down = g_finger || g_count;
  if (pad == g_sample.pad && xy == g_sample.touch_xy && down == g_sample.touch_down) return;
  if (pad != g_sample.pad) LOG("input: pad 0x%03x", unsigned(pad));
  publish([pad, xy, down](boundary::Input& in) {
    in.pad = pad;
    in.touch_xy = xy;
    in.touch_down = down;
  });
}

// Drop unconsumed boot requests as well as held ones. The game's own pad
// buttons retain their normal short-press latch.
void release_buttons() {
  g_count = 0;
  for (auto& button : g_button) button.boots = 0;
  publish([](boundary::Input& in) {
    g_latch.pressed &= boundary::kPadMask;
    in.pad = in.cpad = 0;
    in.touch_xy = g_finger_xy;
    in.touch_down = g_finger;
  });
}

void enter_menu() {
  g_menu_was = true;
  g_menu_direction = -1;
  g_finger_xy = g_finger = 0;
  g_touch_mask = g_touching;
  release_buttons();
  LOG("input: the menu is open: the buttons, the stick and the touch released for the game");
}

// Whether the menu has the input, with what its opening and closing do to the game's sample.
// Called at each event: the render thread closes the menu by itself ("Resume"), so its closing
// is seen at the first event after it.
bool menu_has_input() {
  const bool open = core::menu_showing();
  if (open && !g_menu_was) {
    enter_menu();
  } else if (!open && g_menu_was) {
    g_menu_was = false;
    g_menu_direction = -1;
    g_menu_mask = g_pad_held;
    g_touch_mask = g_touching;
    const uint32_t cpad = cpad_now();
    if (cpad != g_sample.cpad) publish([cpad](boundary::Input& in) { in.cpad = cpad; });
    LOG("input: the menu is closed: the game has the input again (held 0x%03x kept up until released)",
        unsigned(g_menu_mask));
  }
  return open;
}

// Apply each edge once. A shortcut that opens the menu releases the game's
// input immediately. The caller publishes all other changes in one sample.
bool binding_edge(Binding key, bool down) {
  const int what = down ? g_binding[key].load(std::memory_order_relaxed) : int(kTriggerOff);
  // The guest already handles boots on the physical D-pad. Use separate
  // flags for the other buttons so a press cannot move an in-game cursor.
  if (key < kUp)
    g_button[key].boots = what == kTriggerIron ? boundary::kInputIron :
                          what == kTriggerHover ? boundary::kInputHover : 0;
  if (what == kTriggerQuickSave || what == kTriggerQuickLoad) {
    if (!core::menu_toggle(what == kTriggerQuickSave ? menu::kKeyQuickSave : menu::kKeyQuickLoad))
      return false;
    // An empty slot can finish before we next observe menu_showing().
    // Suppress the initiating direction until release even then.
    enter_menu();
    return true;
  }
  if (what == kTriggerCounter) core::counter();
  else contact(key, trigger_xy(what));
  return false;
}

}  // namespace

void input_attach(boundary::Control* control) {
  std::lock_guard<std::mutex> l(g_mu);
  g_control = control;
}

void input_gyro(uint32_t yaw, uint32_t pitch, uint32_t roll, const int32_t grav[3]) {
  const int32_t gx = grav[0], gy = grav[1], gz = grav[2];
  publish([yaw, pitch, roll, gx, gy, gz](boundary::Input& in) {
    in.gyro_yaw = yaw;
    in.gyro_pitch = pitch;
    in.gyro_roll = roll;
    in.grav_x = gx;
    in.grav_y = gy;
    in.grav_z = gz;
  });
}

void input_place(int x, int y, int w, int h, int width) {
  const int v[5] = {x, y, w, h, width};
  for (int i = 0; i < 5; ++i) __atomic_store_n(&g_place[i], v[i], __ATOMIC_RELAXED);
  __atomic_store_n(&g_placed, 1u, __ATOMIC_RELEASE);
  LOG("input: bottom screen %dx240 drawn at x=%d y=%d size %dx%d takes the touches", width, x, y,
      w, h);
}

void input_dead_zone(int percent) {
  g_dead_zone.store(percent < 0 ? 0 : percent > 100 ? 100 : percent, std::memory_order_relaxed);
}

int input_menu_direction() { return g_menu_direction.load(); }

void input_triggers(int l2, int r2, int l3, int r3, int up, int down, int left, int right) {
  const int values[kBindings] = {l2, r2, l3, r3, up, down, left, right};
  for (int i = 0; i < kBindings; ++i) {
    g_binding[i].store(values[i] >= 0 && values[i] < kTriggers ? values[i] : int(kTriggerOff),
                       std::memory_order_relaxed);
  }
}

namespace input {

void pad(uint32_t bits) {
  bits &= boundary::kPadMask;
  const bool in_menu = menu_has_input();
  const uint32_t changed = bits ^ g_pad_held;
  if (in_menu) {
    // PAD bits ("PAD State"): A 0, B 1, right 4, left 5, up 6, down 7.
    static const struct { uint32_t bit; int key; } keys[] = {
        {1u << 6, menu::kKeyUp},   {1u << 7, menu::kKeyDown},  {1u << 5, menu::kKeyLeft},
        {1u << 4, menu::kKeyRight}, {1u << 0, menu::kKeyAccept}, {1u << 1, menu::kKeyBack},
        {1u << 9, menu::kKeyPrevTen}, {1u << 8, menu::kKeyNextTen}, {1u << 10, menu::kKeySlots}};
    const uint32_t pressed = bits & ~g_pad_held;
    g_pad_held = bits;
    constexpr uint32_t directions = 0xf0u;
    if (changed & directions) g_menu_direction = -1;
    for (const auto& k : keys) {
      if (!(pressed & k.bit)) continue;
      if ((bits & directions) == k.bit) g_menu_direction = k.key;
      core::menu_key(k.key);
    }
    return;
  }
  g_menu_mask &= bits;  // a button released is the game's again
  g_pad_held = bits;
  static constexpr struct { uint32_t bit; Binding key; } directions[] = {
      {1u << 6, kUp}, {1u << 7, kDown}, {1u << 5, kLeft}, {1u << 4, kRight}};
  for (const auto& d : directions)
    if ((changed & d.bit) && binding_edge(d.key, (bits & d.bit) != 0)) return;
  set_buttons();
}

void menu_button(bool down) {
  if (!down) return;
  const bool open = core::menu_toggle();
  LOG("input: the menu key: the menu %s", open ? "opens" : "closes, or cannot open yet");
  menu_has_input();
}

static void button(Binding key, bool down) {
  const bool in_menu = menu_has_input();
  if (down == g_button[key].down) return;
  g_button[key].down = down;
  if (!in_menu && !binding_edge(key, down)) set_buttons();
}

void thumb(int which, bool down) {
  if (which == 0 || which == 1) button(which == 0 ? kL3 : kR3, down);
}

void trigger(int which, bool down) {
  if (which == 0 || which == 1) button(which == 0 ? kL2 : kR2, down);
}

static void touch_event(menu::Finger what, float x, float y) {
  const bool down = what == menu::kFingerDown || what == menu::kFingerMove;
  const bool menu = menu_has_input(), was = g_touching;
  g_touching = down;
  if (g_touch_mask) {
    g_touch_mask = down;
    return;
  }
  if (menu) {
    if (down || was) core::menu_touch(what, x, y);
    return;
  }
  uint32_t xy = 0, touched = 0;
  if (down && __atomic_load_n(&g_placed, __ATOMIC_ACQUIRE) != 0) {
    int p[5];
    for (int i = 0; i < 5; ++i) p[i] = __atomic_load_n(&g_place[i], __ATOMIC_RELAXED);
    touched = touch_pixel(p, x, y, &xy) ? 1 : 0;
  }
  if (xy == g_finger_xy && touched == g_finger) return;
  if (touched != g_finger)
    LOG("input: touch %s at %.1f %.1f -> %u %u", touched ? "down" : "up", double(x), double(y),
        unsigned(xy & 0xFFFF), unsigned(xy >> 16));
  g_finger_xy = xy, g_finger = touched;
  set_buttons();
}

void touch(bool down, float x, float y) {
  touch_event(!down ? menu::kFingerUp : g_touching ? menu::kFingerMove : menu::kFingerDown, x, y);
}

void cancel_touch() { touch_event(menu::kFingerCancel, 0, 0); }

void stick(float x, float y) {
  g_stick[0] = x, g_stick[1] = y;
  if (menu_has_input()) return;
  const uint32_t cpad = cpad_now();
  if (cpad == g_sample.cpad) return;
  if (cpad == 0 || g_sample.cpad == 0)  // a line when the stick leaves or reaches the centre
    LOG("input: stick %.2f %.2f -> cpad %d %d", double(x), double(y), int(int16_t(cpad & 0xFFFF)),
        int(int16_t(cpad >> 16)));
  publish([cpad](boundary::Input& in) { in.cpad = cpad; });
}

// The platform's buttons stopped reaching the app (Android: the window lost the
// focus). What is held now would stay held for the game until the same control moves again:
// release every button and centre the stick. The real finger has its own end event.
void lost(const char* why) {
  g_pad_held = g_menu_mask = 0;
  g_menu_direction = -1;
  g_stick[0] = g_stick[1] = 0;
  for (auto& button : g_button) button.down = false;
  const bool held = g_sample.pad != 0 || g_sample.cpad != 0;
  release_buttons();
  LOG("input: %s: %s", why, held ? "the buttons and the stick released" : "nothing held");
}

// The app_event word's one writer, as for the input block: HOME
// (boundary::kEventHome) or SLEEP (kEventSleep) for the game, taken by the guest at a later frame
// once APT can take a notification (runtime/shared/boundary.h, "System events"). Before the
// boundary exists there is no game to tell; after the run's end the word is written and nobody
// reads it.
void system_event(uint32_t event) {
  const char* name = event == boundary::kEventHome    ? "HOME"
                     : event == boundary::kEventSleep ? "SLEEP"
                                                      : nullptr;
  if (name == nullptr) {
    LOG("FAIL system event %d: not HOME or SLEEP, not sent", int(event));
    return;
  }
  std::lock_guard<std::mutex> l(g_mu);
  boundary::Control* c = g_control;
  if (c == nullptr) {
    LOG("system event %s: no run to tell", name);
    return;
  }
  boundary::send_event(*c, event);
  LOG("system event %s written for the guest (app_event 0x%08x)", name,
      unsigned(boundary::load(c->app_event)));
}

}  // namespace input
