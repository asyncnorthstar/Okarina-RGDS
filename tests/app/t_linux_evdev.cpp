// okarina-linux's input on the host (app/linux/evdev.cpp over app/jni/input_core.cpp): the devices'
// roles by their capabilities (the RG DS Plus's seven devices under BananaOS 0.5.0), then fake
// devices - pipes of struct input_event records - read by the reader thread into a boundary
// control page: the joypad's buttons and d-pad as Android maps them, a packet applied only at
// its SYN_REPORT, a record split over two writes, the stick as the circle pad, the bottom touch
// in and off the drawn image, the lid (SLEEP for the game, the buttons released, the main loop's
// flag), the home key, SYN_DROPPED on a device without EVIOCG* (released), and a device that
// disappears (named, what it held released, the others go on). Usage: t_linux_evdev; prints
// "PASS linux_evdev" last.
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "app_core.h"
#include "evdev.h"
#include "input.h"
#include "menu.h"

namespace {
std::mutex g_log_mu;
std::vector<std::string> g_log;
int g_fail = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    printf("FAIL %s\n", what);
    ++g_fail;
  }
}
bool logged(const char* part) {
  std::lock_guard<std::mutex> l(g_log_mu);
  for (const std::string& s : g_log)
    if (s.find(part) != std::string::npos) return true;
  return false;
}
}  // namespace

void app_log(const char* fmt, ...) {
  char line[1024];
  va_list a;
  va_start(a, fmt);
  vsnprintf(line, sizeof line, fmt, a);
  va_end(a);
  std::lock_guard<std::mutex> l(g_log_mu);
  g_log.push_back(line);
  printf("log: %s\n", line);
}
// The core's two calls the input half makes (app.cpp): counted here.
std::atomic<int> g_counter{0};
// The core's menu (app.cpp), as far as the input half sees it: the menu key opens and closes it,
// its keys are kept in order.
std::atomic<bool> g_menu{false};
std::mutex g_menu_mu;
std::vector<int> g_menu_keys;
struct TouchEvent {
  menu::Finger what;
  int x, y;
};
std::vector<TouchEvent> g_touches;
namespace core {
void counter() { ++g_counter; }
bool menu_toggle(int shortcut) {
  if (shortcut >= 0) menu_key(shortcut);
  g_menu.store(!g_menu.load());
  return g_menu.load();
}
bool menu_showing() { return g_menu.load(); }
void menu_key(int key) {
  std::lock_guard<std::mutex> l(g_menu_mu);
  g_menu_keys.push_back(key);
}
void menu_touch(menu::Finger what, float x, float y) {
  std::lock_guard<std::mutex> l(g_menu_mu);
  g_touches.push_back({what, int(x), int(y)});
}
}  // namespace core

namespace {
boundary::Control* g_c = nullptr;

boundary::Input sample() {
  boundary::Input in;
  check(boundary::read_input(*g_c, &in), "a whole sample read");
  return in;
}
// Exercise the shared input core synchronously so we see the sample at each menu transition.
void menu_stick() {
  auto open_menu = [] {
    input::menu_button(true);
    input::menu_button(false);
    check(sample().cpad == 0, "the menu centres the stick for the game");
  };
  auto resume = [] {
    g_menu.store(false);  // Resume on the render thread
    input::pad(0);        // first event after Resume
  };

  input::stick(0.5f, -0.5f);
  check(sample().cpad == (78u | 78u << 16), "both stick axes held before focus loss");
  input::lost("focus lost");
  check(sample().cpad == 0, "focus loss centres both axes");
  open_menu();
  resume();
  check(sample().cpad == 0, "Resume cannot restore the stick after focus loss in play");

  open_menu();
  input::stick(0.05f, -0.05f);  // inside the original dead zone
  input::lost("focus lost");
  input_dead_zone(0);
  resume();
  check(sample().cpad == 0, "a smaller dead zone cannot restore stick input lost in the menu");

  input::stick(0.05f, -0.05f);
  check(sample().cpad == (8u | 8u << 16), "fresh stick input uses the new dead zone");
  open_menu();
  resume();
  check(sample().cpad == (8u | 8u << 16), "a held stick survives Resume without focus loss");
  input::stick(0, 0);
  input_dead_zone(10);
}

template <class Contact>
void menu_contact(Contact contact, uint32_t xy, bool finger = false) {
  auto expect = [](uint32_t down, uint32_t pos, const char* what) {
    const boundary::Input in = sample();
    check(in.touch_down == down && in.touch_xy == pos, what);
  };
  contact(true);
  expect(1, xy, "contact before opening the menu");
  input::menu_button(true);
  expect(0, 0, "opening the menu releases the contact and clears its coordinates");
  input::menu_button(false);
  g_menu.store(false);  // Resume on the render thread
  input::pad(0);        // first event after Resume
  expect(0, 0, "the held contact stays released after Resume");
  input::touch(true, 514, 384);
  if (finger) {
    expect(0, 0, "moving the held finger does not start a new touch");
  } else {
    input::touch(false, 514, 384);
    expect(0, 0, "lifting a finger cannot restore a held trigger");
  }
  contact(false);
  contact(true);
  expect(1, xy, "a new contact after release reaches the game");
  contact(false);
}

void direction_bindings() {
  input_triggers(kTriggerOff, kTriggerOff, kTriggerOff, kTriggerOff,
                 kTriggerView, kTriggerOcarina, kTriggerSlot1, kTriggerSlot2);
  menu_contact([](bool down) { input::pad(down ? 0x20 : 0); }, trigger_xy(kTriggerSlot1));
  menu_contact([](bool down) { input::pad(down ? 0x10 : 0); }, trigger_xy(kTriggerSlot2));
  input::pad(0x20);
  input::pad(0x60);
  check(sample().pad == 0x60 && sample().touch_xy == trigger_xy(kTriggerView),
        "the second direction on a diagonal has the touch");
  input::pad(0x20);
  check(sample().pad == 0x20 && sample().touch_xy == trigger_xy(kTriggerSlot1),
        "lifting Up restores Left's touch and keeps Left held");
  input::lost("test");
  check(!sample().pad && !sample().touch_down, "focus loss releases directions and their touches");

  for (uint32_t bit : {0x10u, 0x20u, 0x40u, 0x80u}) {
    auto assign = [](int action) {
      input_triggers(kTriggerOff, kTriggerOff, kTriggerOff, kTriggerOff, action, action, action, action);
    };
    assign(kTriggerCounter);
    input::pad(bit);
    input::pad(bit | 1);
    input::pad(bit);
    check(sample().pad == bit && !sample().touch_down && g_counter == 1,
          "each direction toggles the counter once and still reaches the game");
    input::pad(0);
    g_counter = 0;
    for (int action : {kTriggerQuickSave, kTriggerQuickLoad}) {
      assign(action);
      input::pad(bit);
      input::pad(bit);
      check(g_menu && !sample().pad && !sample().touch_down, "Quick opens without sending the press to play");
      g_menu = false;
      input::pad(bit);
      check(!g_menu && !sample().pad && g_menu_keys == std::vector<int>{
                action == kTriggerQuickSave ? menu::kKeyQuickSave : menu::kKeyQuickLoad},
            "a held direction cannot repeat Quick after the menu closes");
      input::pad(0);
      g_menu_keys.clear();
    }
  }
  input::pad(0x60);
  check(g_menu && input_menu_direction() == -1 &&
            g_menu_keys == std::vector<int>{menu::kKeyQuickLoad},
        "a simultaneous diagonal opens at most one prompt");
  input::pad(0);
  input::pad(0x10);
  check(g_menu && input_menu_direction() == menu::kKeyRight &&
            g_menu_keys == std::vector<int>{menu::kKeyQuickLoad, menu::kKeyRight},
        "the D-pad navigates the prompt instead of firing its shortcut");
  input::pad(0x50);
  check(input_menu_direction() == -1, "a diagonal cannot repeat in the menu");
  input::pad(0x10);
  check(input_menu_direction() == -1, "release does not start a hold");
  input::pad(0x40);
  check(input_menu_direction() == menu::kKeyUp, "a new direction can repeat");
  input::lost("focus lost");
  check(input_menu_direction() == -1, "lost focus cancels the hold");
  g_menu = false;
  input::pad(0);
  g_menu_keys.clear();
}

void boot_bindings() {
  input_triggers(kTriggerIron, kTriggerHover, kTriggerIron, kTriggerHover,
                 kTriggerIron, kTriggerHover, kTriggerIron, kTriggerHover);
  for (uint32_t bit : {0x10u, 0x20u, 0x40u, 0x80u}) {
    input::pad(bit);
    check(sample().pad == bit && !sample().touch_down, "D-pad boots keep only the original direction");
    input::pad(0);
  }
  input::trigger(0, true);
  check(sample().pad == boundary::kInputIron && !sample().touch_down, "L2 requests Iron without a D-pad press");
  input::thumb(0, true);
  input::trigger(0, false);
  check(sample().pad == boundary::kInputIron, "L3 still holds Iron");
  input::thumb(1, true);
  check(sample().pad == (boundary::kInputIron | boundary::kInputHover), "R3 independently requests Hover");
  input::thumb(0, false);
  input::pad(0x40);
  check(sample().pad == (0x40 | boundary::kInputHover), "the physical direction remains independent");
  input::pad(0);
  input::menu_button(true);
  check(!sample().pad && !(sample().pressed & ~boundary::kPadMask), "opening the menu releases boots");
  g_menu = false;
  input::thumb(1, true);
  input::pad(1);
  check(sample().pad == 1, "held boots stay released after Resume");
  input::thumb(1, false);
  input::pad(0);
  input::trigger(1, true);
  check(sample().pad == boundary::kInputHover, "R2 requests Hover");
  input::trigger(1, false);
  check(!sample().pad && (sample().pressed & boundary::kInputHover), "a short boot request is latched");
  input::lost("test");
  check(!sample().pad && !(sample().pressed & ~boundary::kPadMask), "focus loss cancels a latched request");
  input::trigger(1, true);
  input::lost("test");
  check(!sample().pad && !(sample().pressed & ~boundary::kPadMask), "focus loss also releases held boots");
}

// Waits up to 2 s for `ok`.
template <class F>
bool until(F ok) {
  const struct timespec t = {0, 2000000};
  for (int i = 0; i < 1000; ++i) {
    if (ok()) return true;
    nanosleep(&t, nullptr);
  }
  return ok();
}
void settle() {
  const struct timespec t = {0, 50000000};
  nanosleep(&t, nullptr);
}
void send(int fd, int type, int code, int value) {
  struct input_event e{};
  e.type = uint16_t(type), e.code = uint16_t(code), e.value = value;
  (void)!write(fd, &e, sizeof e);
}
void syn(int fd) { send(fd, EV_SYN, SYN_REPORT, 0); }

// A fake device: the reader reads p[0], the test writes p[1].
int fake(evdev::Reader& r, const char* name, const evdev::Caps& caps, int role) {
  int p[2];
  if (pipe2(p, O_CLOEXEC) != 0) return -1;
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  check(r.add(p[0], name, caps, role, 1024, 768), "a fake device added");
  return p[1];
}
// Feed the same panel events to both occupied-slot prompts without accessing any saves.
void interrupted_confirmation(bool drop) {
  const menu::Canvas panel{nullptr, 1024, 768};
  const auto yes = menu::confirm_button(panel, 1);
  evdev::Caps caps;
  caps.set_abs(ABS_X, 0, panel.w - 1, yes.x + 1);
  caps.set_abs(ABS_Y, 0, panel.h - 1, yes.y + 1);
  evdev::Reader reader;
  const int fd = fake(reader, drop ? "overrun" : "disconnect", caps, evdev::kTouch);
  g_menu = true;
  check(reader.start(), "start the confirmation reader");
  auto finger = [&](int value) {
    send(fd, EV_KEY, BTN_TOUCH, value);
    syn(fd);
  };
  finger(1);
  if (drop) {
    send(fd, EV_SYN, SYN_DROPPED, 0);
    finger(0);  // ignored packet, then the state read on the pipe fails
    send(fd, EV_ABS, ABS_X, yes.x + 2);
    finger(2);  // a repeat cannot start a gesture
    finger(0);
    finger(1);  // a fresh tap
    finger(0);
    syn(fd);
  }
  close(fd);
  const char* eof = drop ? "overrun (bottom touchscreen) gone" : "disconnect (bottom touchscreen) gone";
  check(until([&] { return logged(eof); }), "touchscreen EOF");
  reader.stop();
  g_menu = false;
  if (drop) check(logged("bottom touchscreen: its state cannot be read"), "failed touch state read");
  check(g_touches.size() == (drop ? 4u : 2u) && g_touches[0].what == menu::kFingerDown &&
            g_touches[1].what == menu::kFingerCancel,
        drop ? "overrun cancels the gesture before the next tap" : "disconnect cancels the gesture");
  for (int item : {menu::kSaveState, menu::kLoadState}) {
    menu::State state;
    state.open = true;
    state.sel = item;
    menu::check_slot(state, true);
    const auto expected = item == menu::kSaveState ? menu::kSave : menu::kLoad;
    for (size_t i = 0; i < g_touches.size(); ++i) {
      const auto& e = g_touches[i];
      const auto action = menu::touch(state, {}, e.what, e.x, e.y, panel);
      check(action == (drop && i == 3 ? expected : menu::kNone),
            "only lifting a fresh tap can confirm a save or load");
    }
  }
  g_touches.clear();
}
}  // namespace

int main() {
  // --- The roles of the RG DS Plus's devices (/proc/bus/input/devices, BananaOS 0.5.0). ---
  {
    evdev::Caps joy;
    for (int c : {BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2,
                  BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR, BTN_DPAD_UP,
                  BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT})
      joy.set_key(c);
    joy.set_abs(ABS_X, 0, 4095, 2048);
    joy.set_abs(ABS_Y, 0, 4095, 2048);
    check(evdev::classify(joy, "retrogame_joypad", "/sys/devices/platform/rocknix-singleadc-joypad",
                          "fe5e0000.i2c") == evdev::kJoypad,
          "retrogame_joypad is the joypad");
    evdev::Caps ts;
    ts.set_prop(INPUT_PROP_DIRECT);
    ts.set_key(BTN_TOUCH);
    ts.set_abs(ABS_X, 0, 1023, 0);
    ts.set_abs(ABS_Y, 0, 767, 0);
    ts.set_abs(ABS_MT_POSITION_X, 0, 1023, 0);
    const char* bottom = "/sys/devices/platform/fe5e0000.i2c/i2c-5/5-0014/input/input1/event1";
    const char* top = "/sys/devices/platform/fe5c0000.i2c/i2c-4/4-0014/input/input2/event2";
    check(evdev::classify(ts, "Goodix Capacitive TouchScreen", bottom, "fe5e0000.i2c") ==
              evdev::kTouch,
          "the touchscreen at fe5e0000.i2c is the bottom touchscreen");
    check(evdev::classify(ts, "Goodix Capacitive TouchScreen", top, "fe5e0000.i2c") == evdev::kNone,
          "a touchscreen at another path is not used");
    evdev::Caps hall;
    hall.set_sw(SW_LID);
    check(evdev::classify(hall, "gpio-keys-hall", "/x", "fe5e0000.i2c") == evdev::kLid,
          "gpio-keys-hall is the lid");
    evdev::Caps back;
    back.set_key(BTN_Z);
    check(evdev::classify(back, "adc-keys-back", "/x", "fe5e0000.i2c") == evdev::kHome,
          "adc-keys-back (BTN_Z) is the home key");
    evdev::Caps vol;
    vol.set_key(KEY_VOLUMEDOWN);
    vol.set_key(KEY_VOLUMEUP);
    check(evdev::classify(vol, "gpio-keys-volume", "/x", "fe5e0000.i2c") == evdev::kNone,
          "the volume keys are left to BananaOS");
    evdev::Caps pwr;
    pwr.set_key(KEY_POWER);
    check(evdev::classify(pwr, "rk805 pwrkey", "/x", "fe5e0000.i2c") == evdev::kNone,
          "the power key is not used");
    evdev::Caps hp;
    hp.set_sw(SW_HEADPHONE_INSERT);
    check(evdev::classify(hp, "rk817_hp Headphones", "/x", "fe5e0000.i2c") == evdev::kNone,
          "the headphone jack is not used");
  }

  // --- Fake devices into a control page. ---
  g_c = static_cast<boundary::Control*>(aligned_alloc(4096, sizeof(boundary::Control)));
  memset(static_cast<void*>(g_c), 0, sizeof(boundary::Control));
  input_attach(g_c);
  // The ship layout's bottom image: 320x240 at 2x, centred on the 1024x768 panel.
  input_place(192, 144, 640, 480, 320);

  interrupted_confirmation(false);
  interrupted_confirmation(true);
  menu_stick();
  input_triggers(kTriggerSlot1, kTriggerSlot2);
  input::touch(true, 512, 384);
  check(sample().touch_down == 1, "finger down before cancellation");
  input::cancel_touch();
  const boundary::Input released = sample();
  check(released.touch_down == 0 && released.touch_xy == 0, "cancel releases the game's finger");
  menu_contact([](bool down) { input::touch(down, 512, 384); }, 160u | 120u << 16, true);
  menu_contact([](bool down) { input::trigger(0, down); }, 292u | 27u << 16);
  menu_contact([](bool down) { input::trigger(1, down); }, 292u | 212u << 16);
  input_triggers(kTriggerSlot1, kTriggerSlot2, kTriggerOcarina, kTriggerSlot2, kTriggerView, kTriggerOcarina);
  menu_contact([](bool down) { input::thumb(0, down); }, trigger_xy(kTriggerOcarina));
  menu_contact([](bool down) { input::thumb(1, down); }, trigger_xy(kTriggerSlot2));
  menu_contact([](bool down) { input::pad(down ? 0x40 : 0); }, trigger_xy(kTriggerView));
  menu_contact([](bool down) { input::pad(down ? 0x80 : 0); }, trigger_xy(kTriggerOcarina));
  input::trigger(0, true);
  input::thumb(0, true);
  input::pad(0x40);
  check(sample().pad == 0x40 && sample().touch_xy == trigger_xy(kTriggerView), "Up also holds View");
  input::touch(true, 512, 384);
  check(sample().touch_xy == (160u | 120u << 16), "finger wins over the D-pad");
  input::touch(false, 0, 0);
  input::pad(0);
  check(sample().touch_xy == trigger_xy(kTriggerOcarina), "L3 is still held");
  input::thumb(0, false);
  check(sample().touch_xy == trigger_xy(kTriggerSlot1), "L2 is still held");
  input::lost("test");
  check(!sample().touch_down, "focus loss releases mapped touches");
  input_triggers(kTriggerQuickLoad, kTriggerCounter, kTriggerQuickSave, kTriggerQuickLoad);
  input::thumb(0, true);
  input::thumb(0, true);
  input::thumb(0, false);
  input::trigger(1, true);
  input::trigger(1, false);
  check(g_menu && g_counter == 0 && !sample().touch_down, "no counter or touch under the prompt");
  g_menu = false;
  input::trigger(0, true);
  input::trigger(0, false);
  g_menu = false;
  input::thumb(1, true);
  g_menu = false;  // Dismiss the prompt with R3 still held.
  input::thumb(1, true);
  input::thumb(1, false);
  check(g_menu_keys == std::vector<int>{menu::kKeyQuickSave, menu::kKeyQuickLoad, menu::kKeyQuickLoad},
        "each shortcut opens only its own prompt once");
  g_menu_keys.clear();
  g_menu = false;
  input::trigger(1, true);
  input::trigger(1, true);
  input::trigger(1, false);
  check(g_counter == 1 && !sample().touch_down, "counter fires once on press without a touch");
  g_counter = 0;
  direction_bindings();
  boot_bindings();
  input_triggers(kTriggerOff, kTriggerOff);
  input::pad(0x80);
  check(sample().pad == 0x80 && !sample().touch_down, "unmapped Down is only a direction");
  input::pad(0);

  evdev::Reader r;
  evdev::Caps joy;
  joy.set_key(BTN_SOUTH);
  joy.set_abs(ABS_X, 0, 4096, 2048);
  joy.set_abs(ABS_Y, 0, 4096, 2048);
  joy.set_abs(ABS_HAT0X, -1, 1, 0);
  joy.set_abs(ABS_HAT0Y, -1, 1, 0);
  evdev::Caps ts;
  // The touchscreen's last touch was at x 512, y 300 (EVIOCGABS's values when it is opened).
  ts.set_abs(ABS_X, 0, 1023, 512);
  ts.set_abs(ABS_Y, 0, 767, 300);
  evdev::Caps none;
  evdev::Caps home;
  home.set_key(BTN_Z);
  {
    evdev::Reader partial;
    const int lid = fake(partial, "lid", none, evdev::kLid);
    const int touch = fake(partial, "touch", ts, evdev::kTouch);
    check(!partial.quick_controls(), "lid and touch cannot answer Quick");
    const int back = fake(partial, "home", home, evdev::kHome);
    const int pad = fake(partial, "pad", joy, evdev::kJoypad);
    check(!partial.quick_controls(), "a joypad without BTN_MODE cannot load Quick");
    close(lid), close(touch), close(back), close(pad);
  }
  joy.set_key(BTN_MODE);
  {
    evdev::Reader loss;
    const int pad = fake(loss, "pad", joy, evdev::kJoypad);
    check(!loss.quick_controls(), "Quick needs an exit key");
    const int back = fake(loss, "back", home, evdev::kHome);
    check(loss.start() && loss.quick_controls(), "both Quick actions available");
    close(back);
    check(until([&] { return !loss.quick_controls(); }), "stop waiting when Home disappears");
    loss.stop();
    close(pad);
  }
  const int j = fake(r, "joypad", joy, evdev::kJoypad);
  const int t = fake(r, "touch", ts, evdev::kTouch);
  const int l = fake(r, "lid", none, evdev::kLid);
  const int h = fake(r, "home", home, evdev::kHome);
  check(r.lid() == 0 && r.home_since() == 0, "lid open, no home key down at the start");
  check(r.start(), "the reader starts");

  // Buttons: applied at SYN_REPORT only.
  send(j, EV_KEY, BTN_EAST, 1);
  settle();
  check(sample().pad == 0, "a key before its SYN_REPORT is not applied");
  syn(j);
  check(until([] { return sample().pad == 0x001; }), "BTN_EAST (the labelled A) is the 3DS A");
  send(j, EV_KEY, BTN_EAST, 2);  // a repeat changes nothing
  send(j, EV_KEY, BTN_NORTH, 1);
  send(j, EV_KEY, BTN_TL, 1);
  send(j, EV_KEY, BTN_DPAD_UP, 1);
  syn(j);
  check(until([] { return sample().pad == (0x001 | 0x400 | 0x200 | 0x040); }),
        "BTN_NORTH X, BTN_TL L, BTN_DPAD_UP up, A still held");
  send(j, EV_KEY, BTN_EAST, 0);
  send(j, EV_KEY, BTN_NORTH, 0);
  send(j, EV_KEY, BTN_TL, 0);
  send(j, EV_KEY, BTN_DPAD_UP, 0);
  // The Plus's four labelled buttons: A BTN_EAST, B BTN_SOUTH, X BTN_NORTH, Y BTN_WEST.
  check(evdev::pad_bit(BTN_EAST) == 0x001 && evdev::pad_bit(BTN_SOUTH) == 0x002 &&
            evdev::pad_bit(BTN_NORTH) == 0x400 && evdev::pad_bit(BTN_WEST) == 0x800,
        "the labelled A, B, X, Y are the 3DS A, B, X, Y");
  send(j, EV_KEY, BTN_TR2, 1);  // no 3DS button
  syn(j);
  check(until([] { return sample().pad == 0; }), "all released; BTN_TR2 (ZR) is no 3DS button");
  // L2 and R2 hold a finger on the button chosen for them; a real finger wins while it is down.
  send(j, EV_KEY, BTN_TR2, 0);
  syn(j);
  settle();
  check(sample().touch_down == 0, "R2 does nothing while no button is chosen for it");
  input_triggers(kTriggerSlot1, kTriggerSlot2);
  send(j, EV_KEY, BTN_TL2, 1);
  syn(j);
  check(until([] { return sample().touch_down == 1 && sample().touch_xy == (292u | 27u << 16); }),
        "BTN_TL2 touches item slot I");
  send(j, EV_KEY, BTN_TR2, 1);
  syn(j);
  check(until([] { return sample().touch_xy == (292u | 212u << 16); }), "BTN_TR2 after it, slot II");
  send(t, EV_ABS, ABS_X, 512);
  send(t, EV_ABS, ABS_Y, 384);
  send(t, EV_KEY, BTN_TOUCH, 1);
  syn(t);
  check(until([] { return sample().touch_down == 1 && sample().touch_xy == (160u | 120u << 16); }),
        "a real finger wins");
  send(t, EV_KEY, BTN_TOUCH, 0);
  send(t, EV_ABS, ABS_X, 512);
  send(t, EV_ABS, ABS_Y, 300);
  syn(t);
  check(until([] { return sample().touch_xy == (292u | 212u << 16); }), "lifted, R2 holds again");
  send(j, EV_KEY, BTN_TR2, 0);
  syn(j);
  check(until([] { return sample().touch_xy == (292u | 27u << 16); }), "R2 up, L2 still holds slot I");
  send(j, EV_KEY, BTN_TL2, 0);
  syn(j);
  check(until([] { return sample().touch_down == 0 && sample().touch_xy == 0; }), "both up, no touch");
  // The menu key (BTN_MODE, the RG DS Plus's key with Anbernic's mark): its press opens the menu,
  // and what the game held is released for it.
  send(j, EV_KEY, BTN_EAST, 1);
  syn(j);
  check(until([] { return sample().pad == 0x001; }), "A held before the menu");
  send(j, EV_KEY, BTN_MODE, 1);
  syn(j);
  check(until([] { return g_menu.load() && sample().pad == 0; }),
        "BTN_MODE opens the menu; the held A is released for the game");
  send(j, EV_KEY, BTN_MODE, 0);
  send(j, EV_KEY, BTN_EAST, 0);
  syn(j);
  // Under the menu the pad's presses are the menu's keys and the game gets none.
  send(j, EV_KEY, BTN_DPAD_DOWN, 1);
  syn(j);
  check(until([] { return input_menu_direction() == menu::kKeyDown; }),
        "the held direction reaches the menu");
  send(j, EV_KEY, BTN_DPAD_DOWN, 0);
  send(j, EV_KEY, BTN_EAST, 1);
  syn(j);
  check(until([] {
          std::lock_guard<std::mutex> lk(g_menu_mu);
          return g_menu_keys == std::vector<int>{menu::kKeyDown, menu::kKeyAccept};
        }) && sample().pad == 0 && g_menu.load() && input_menu_direction() == -1,
        "under the menu: down and A are its keys, a release is none, the game's pad stays 0");
  // The finger under the menu is the menu's, in the panel's pixels, and the game gets no touch.
  send(t, EV_ABS, ABS_X, 300);
  send(t, EV_ABS, ABS_Y, 200);
  send(t, EV_KEY, BTN_TOUCH, 1);
  syn(t);
  send(t, EV_KEY, BTN_TOUCH, 0);
  syn(t);
  check(until([] {
          std::lock_guard<std::mutex> lk(g_menu_mu);
          return g_touches.size() == 2 && g_touches[0].what == menu::kFingerDown &&
                 g_touches[0].x == 300 && g_touches[0].y == 200 && g_touches[1].what == menu::kFingerUp;
        }) && sample().touch_down == 0,
        "under the menu a touch and its lift are the menu's, none the game's");
  // One still down when the menu closes is nobody's until it is lifted.
  send(t, EV_KEY, BTN_TOUCH, 1);
  syn(t);
  check(until([] {
          std::lock_guard<std::mutex> lk(g_menu_mu);
          return g_touches.size() == 3 && g_touches[2].what == menu::kFingerDown;
        }), "a second touch under the menu");
  // The core closes the menu itself ("Resume") while A is still down: A stays up for the game
  // until it is released; another button is the game's at once.
  g_menu.store(false);
  send(j, EV_KEY, BTN_NORTH, 1);
  syn(j);
  check(until([] { return sample().pad == 0x400; }), "the menu closed: X is the game's, the held A is not");
  send(j, EV_KEY, BTN_EAST, 0);
  syn(j);
  send(j, EV_KEY, BTN_EAST, 1);
  syn(j);
  check(until([] { return sample().pad == 0x401; }), "A released and pressed again is the game's");
  send(j, EV_KEY, BTN_EAST, 0);
  send(j, EV_KEY, BTN_NORTH, 0);
  syn(j);
  check(until([] { return sample().pad == 0; }), "all released after the menu");
  send(t, EV_ABS, ABS_X, 512);  // the checks below go on from this x
  syn(t);
  settle();
  check(sample().touch_down == 0, "the finger held since the menu is not the game's");
  send(t, EV_KEY, BTN_TOUCH, 0);
  syn(t);
  settle();
  send(t, EV_KEY, BTN_TOUCH, 1);
  syn(t);
  check(until([] { return sample().touch_down == 1; }), "lifted and down again it is the game's");
  send(t, EV_KEY, BTN_TOUCH, 0);
  syn(t);
  check(until([] { return sample().touch_down == 0; }), "lifted");
  // The hat as the d-pad; a record split over two writes.
  {
    struct input_event e{};
    e.type = EV_ABS, e.code = ABS_HAT0X, e.value = -1;
    const char* b = reinterpret_cast<const char*>(&e);
    (void)!write(j, b, 5);
    settle();
    (void)!write(j, b + 5, sizeof e - 5);
    syn(j);
    check(until([] { return sample().pad == 0x020; }), "HAT0X -1 is LEFT (a split record)");
    send(j, EV_ABS, ABS_HAT0X, 0);
    send(j, EV_ABS, ABS_HAT0Y, 1);
    syn(j);
    check(until([] { return sample().pad == 0x080; }), "HAT0Y +1 is DOWN");
    send(j, EV_ABS, ABS_HAT0Y, 0);
    syn(j);
  }
  // The stick: full right is cpad (+156, 0); up is Y positive; the centre 0.
  send(j, EV_ABS, ABS_X, 4096);
  syn(j);
  check(until([] { return sample().cpad == boundary::cpad_word(boundary::kCpadMax, 0); }),
        "the stick full right is the circle pad's +X edge");
  send(j, EV_ABS, ABS_X, 2048);
  send(j, EV_ABS, ABS_Y, 0);
  syn(j);
  check(until([] { return sample().cpad == boundary::cpad_word(0, boundary::kCpadMax); }),
        "the stick full up is the circle pad's +Y");
  send(j, EV_ABS, ABS_Y, 2048);
  syn(j);
  check(until([] { return sample().cpad == 0; }), "the stick centred");
  // A mapped L3 and the optional R3 work independently.
  input_triggers(kTriggerSlot1, kTriggerSlot2, kTriggerView, kTriggerSlot1);
  send(j, EV_KEY, BTN_THUMBL, 1);
  syn(j);
  check(until([] { return sample().touch_xy == trigger_xy(kTriggerView); }), "L3 holds View");
  send(j, EV_KEY, BTN_THUMBR, 1);
  syn(j);
  check(until([] { return sample().touch_xy == trigger_xy(kTriggerSlot1); }), "R3 holds item I");
  send(j, EV_KEY, BTN_THUMBR, 0);
  syn(j);
  check(until([] { return sample().touch_xy == trigger_xy(kTriggerView); }), "R3 up restores L3");
  send(j, EV_KEY, BTN_THUMBL, 0);
  syn(j);
  check(until([] { return !sample().touch_down; }) && !g_counter, "L3 releases the touch without a counter toggle");

  // Touch: (512, 384) on the panel is the image's middle pixel (160, 120); off the image none.
  // The first touch at the x the device held already: the kernel sends no ABS_X for it.
  send(t, EV_KEY, BTN_TOUCH, 1);
  send(t, EV_ABS, ABS_Y, 384);
  syn(t);
  check(until([] {
          const boundary::Input in = sample();
          return in.touch_down == 1 && in.touch_xy == (160u | 120u << 16);
        }),
        "a touch at the panel's middle is the bottom screen's (160, 120), x the device's held value");
  send(t, EV_ABS, ABS_X, 831);  // the image's last column: 192 + 639
  syn(t);
  check(until([] { return sample().touch_xy == (319u | 120u << 16); }),
        "the image's right column is x 319");
  send(t, EV_ABS, ABS_X, 100);  // left of the image
  syn(t);
  check(until([] { return sample().touch_down == 0 && sample().touch_xy == 0; }),
        "a finger off the image is no touch");
  send(t, EV_ABS, ABS_X, 192);
  send(t, EV_ABS, ABS_Y, 144);
  syn(t);
  check(until([] { return sample().touch_down == 1 && sample().touch_xy == 0; }),
        "the image's top-left panel pixel is (0, 0)");
  send(t, EV_KEY, BTN_TOUCH, 0);
  syn(t);
  check(until([] { return sample().touch_down == 0; }), "the finger lifted");

  // SYN_DROPPED on a device without EVIOCG*: the held button released, the packet ignored.
  send(j, EV_KEY, BTN_EAST, 1);
  syn(j);
  check(until([] { return sample().pad == 0x001; }), "A held before the overrun");
  send(j, EV_SYN, SYN_DROPPED, 0);
  send(j, EV_KEY, BTN_WEST, 1);  // in the dropped packet: ignored
  syn(j);
  check(until([] { return sample().pad == 0; }) && logged("cannot be read"),
        "SYN_DROPPED: the state not readable, released; the dropped packet ignored");

  // The lid: closed is SLEEP for the game, the buttons released, the main loop's flag.
  send(j, EV_KEY, BTN_EAST, 1);
  syn(j);
  check(until([] { return sample().pad == 0x001; }), "A held before the lid closes");
  send(l, EV_SW, SW_LID, 1);
  syn(l);
  check(until([&r] { return r.lid() == 1; }), "the lid closed is seen by the main loop");
  check((boundary::load_event(*g_c) & 0xFF) == boundary::kEventSleep, "the game is told SLEEP");
  check(sample().pad == 0 && logged("input: lid closed: the buttons and the stick released"),
        "the buttons released as the lid closes");
  send(l, EV_SW, SW_LID, 0);
  syn(l);
  check(until([&r] { return r.lid() == 0; }), "the lid open again");
  send(j, EV_KEY, BTN_EAST, 0);
  syn(j);

  // The home key ends the run only when held (evdev::kHomeHoldNs): the reader dates the press, the
  // main loop asks home_held(now). The hold is checked on synthetic clocks, not by waiting.
  const int64_t hold = evdev::kHomeHoldNs;
  check(hold == 1500000000, "the hold is 1.5 s");
  // A short press and release: nothing is held, at any later time.
  send(h, EV_KEY, BTN_Z, 1);
  syn(h);
  check(until([&r] { return r.home_since() != 0; }), "the home key's press is dated");
  const int64_t p1 = r.home_since();
  check(!r.home_held(p1 + hold - 1) && r.home_held(p1 + hold), "held at 1.5 s, not before");
  send(h, EV_KEY, BTN_Z, 0);
  syn(h);
  check(until([&r] { return r.home_since() == 0; }), "the release clears the press");
  check(!r.home_held(p1 + 10 * hold), "a released key never counts as held, however late");
  // Press, release, press: the hold counts from the second press; repeats do not restart it.
  send(h, EV_KEY, BTN_Z, 1);
  syn(h);
  check(until([&r] { return r.home_since() != 0; }), "the second press is dated");
  const int64_t p2 = r.home_since();
  check(p2 > p1, "the hold is measured from the second press");
  check(!r.home_held(p2 + hold - 1) && r.home_held(p2 + hold), "held 1.5 s after the second press");
  send(h, EV_KEY, BTN_Z, 2);
  syn(h);
  settle();
  check(r.home_since() == p2, "a key repeat does not restart the hold");
  // The lid closes while it is held: no hold, even after the lid opens; a press with the lid
  // closed is not counted.
  send(l, EV_SW, SW_LID, 1);
  syn(l);
  check(until([&r] { return r.lid() == 1 && r.home_since() == 0; }),
        "the lid closed clears a held key");
  send(h, EV_KEY, BTN_Z, 1);
  syn(h);
  settle();
  check(r.home_since() == 0, "a press while the lid is closed is not counted");
  send(l, EV_SW, SW_LID, 0);
  syn(l);
  check(until([&r] { return r.lid() == 0; }) && !r.home_held(p2 + 100 * hold),
        "no hold after the lid opens");
  send(h, EV_KEY, BTN_Z, 0);
  syn(h);
  // An overrun (SYN_DROPPED) may lose the release: the key is not held on.
  send(h, EV_KEY, BTN_Z, 1);
  syn(h);
  check(until([&r] { return r.home_since() != 0; }), "pressed again");
  send(h, EV_SYN, SYN_DROPPED, 0);
  syn(h);
  check(until([&r] { return r.home_since() == 0; }), "SYN_DROPPED clears the held key");

  // A device that disappears: named, what it held released, the others go on.
  send(j, EV_KEY, BTN_SOUTH, 1);
  send(j, EV_ABS, ABS_X, 4096);
  syn(j);
  check(until([] { return sample().pad == 0x002 && sample().cpad != 0; }), "B and the stick held");
  check(r.quick_controls(), "both Quick actions still available");
  close(j);
  check(until([&] { return !r.quick_controls(); }), "stop waiting when the joypad disappears");
  check(until([] { return sample().pad == 0 && sample().cpad == 0; }) &&
            logged("evdev: joypad (joypad) gone (end of file)"),
        "the joypad gone: named, its button and stick released");
  send(t, EV_KEY, BTN_TOUCH, 1);
  send(t, EV_ABS, ABS_X, 512);
  send(t, EV_ABS, ABS_Y, 384);
  syn(t);
  check(until([] { return sample().touch_down == 1; }), "the touchscreen goes on");
  send(t, EV_KEY, BTN_TOUCH, 1);
  close(t);
  check(until([] { return sample().touch_down == 0; }), "the touchscreen gone: the touch ends");
  close(l);
  check(until([&r] { return r.lid() == -1; }), "the lid gone: no lid");
  // The home device disappears while its key is down: no hold, no end.
  send(h, EV_KEY, BTN_Z, 1);
  syn(h);
  check(until([&r] { return r.home_since() != 0; }), "the home key down again");
  close(h);
  check(until([&r] { return r.home_since() == 0; }) && !r.home_held(r.monotonic_ns() + 100 * hold),
        "the home device gone while held: no hold");

  r.stop();
  input_attach(nullptr);
  free(g_c);
  if (g_fail != 0) {
    printf("FAIL linux_evdev: %d checks\n", g_fail);
    return 1;
  }
  printf("PASS linux_evdev\n");
  return 0;
}
