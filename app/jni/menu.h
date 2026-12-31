// The in-game menu (docs/architecture/08-boundary-and-app.md, "The menu"): what the player sees
// when the menu key - on the RG DS Plus the joypad's BTN_MODE, the key with Anbernic's mark - is
// pressed in play. The game stands still behind it (app.cpp menu_hold: no frame is read, the
// guest waits on the full frame queue as in a pause); the top screen keeps its last picture,
// dimmed, under a status line, and the bottom screen shows the list.
//
// This file is the menu without the run: its state, what a key or a finger does to it, its settings and
// their file, and its picture as pixels. Pure and single-threaded (the render thread's), so the
// host test goes through it key by key (tests/app/t_menu.cpp). What an entry does to the run -
// a savestate, a screenshot, the end - is app.cpp's, told by the Action a key returns.
#ifndef APP_JNI_MENU_H
#define APP_JNI_MENU_H

#include <algorithm>
#include <cmath>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../linux/launcher.h"
#include "input.h"
#include "panel_status.h"
#include "state_picture.h"

namespace menu {

enum Key : int {
  kKeyUp, kKeyDown, kKeyLeft, kKeyRight, kKeyAccept, kKeyBack, kKeyToggle,
  kKeyPrevTen, kKeyNextTen, kKeySlots, kKeyQuickSave, kKeyQuickLoad, kKeys
};
// What the finger on the bottom screen did (touch()), numbered after the keys: one queue has both.
enum Finger : int { kFingerDown = kKeys, kFingerMove, kFingerUp, kFingerCancel };
// What the run does after a key: nothing, draw the menu again, close it, save or load the
// state of State::slot (the menu closes: the guest must run to answer), write a screenshot,
// end the run, or take State::set as it now is.
enum Action : int { kNone, kRedraw, kClose, kCheckSlot, kSave, kLoad, kShot, kQuit, kReturn, kSetting };
enum Item : int {
  kResume, kSaveState, kLoadState,
  kSettings,
  kSaveQuit, kLauncher, kQuitGame, kItems
};

enum Page : int { kList, kInfoPage, kControlsPage, kSettingsPage, kSlotGrid, kConfirmState, kConfirmLauncher, kConfirmQuit };
enum Setting : int { kFps60, kCounter, kLanguage, kScreenshot, kControls, kInfo, kSettingsBack, kSettingItems };
enum Control : int {
  kL2, kR2, kL3, kR3, kPadUp, kPadDown, kPadLeft, kPadRight, kDeadZone, kControlsBack, kControlItems
};
constexpr int kBindingCount = kDeadZone;

// Launcher order on both platforms. This is independent of the game's cfg language.
struct Words {
  int language = 0;

  constexpr const char* operator()(const char* en, const char* de, const char* fr,
                                   const char* es, const char* it) const {
    const char* choices[] = {en, de, fr, es, it};
    return language >= 0 && language < 5 ? choices[language] : en;
  }

  const char* back() const { return (*this)("Back", "Zurück", "Retour", "Volver", "Indietro"); }
  const char* cancel() const { return (*this)("Cancel", "Abbrechen", "Annuler", "Cancelar", "Annulla"); }
  const char* counter() const {
    return (*this)("Frame counter", "FPS-Anzeige", "Compteur FPS", "Contador de FPS", "Contatore FPS");
  }
  const char* off() const { return (*this)("Off", "Aus", "Non", "No", "No"); }
  const char* quick() const { return (*this)("Quick", "Schnell", "Rapide", "Rápido", "Rapido"); }
  const char* quick_name() const {
    return (*this)("Quick", "Schnellspeicher", "Sauvegarde rapide", "Guardado rápido", "Salvataggio rapido");
  }
  const char* empty() const { return (*this)("Empty", "Leer", "Vide", "Vacío", "Vuoto"); }
  const char* load() const { return (*this)("Load", "Laden", "Charger", "Cargar", "Carica"); }
  const char* quit() const { return (*this)("Quit", "Beenden", "Quitter", "Salir", "Esci"); }
  const char* slots() const {
    return (*this)("All slots", "Alle Plätze", "Emplacements", "Ranuras", "Tutti gli slot");
  }
  const char* go_back() const { return (*this)("Return", "Zurück", "Retour", "Volver", "Torna"); }
};

constexpr int kSlots = 99;  // slot1..slot99. Zero is the separate quick state.
constexpr int kGridSide = 10;
static_assert(kGridSide * kGridSide == kSlots + 1);

// Keep the preset indices from older settings.txt files. Savestates depend on the
// render sizes that Linux and standalone Android select at startup.
struct Render {
  const char* name;
  int native;     // cli::Options::native
  int render[4];  // cli::Options::render
};
constexpr int kRenders = 3;
constexpr Render kRenderList[kRenders] = {
    {"800x480", -1, {0, 0, 0, 0}},
    {"1024x576", 1, {1024, 576, 640, 480}},
    {"1024x768", 1, {0, 0, 0, 0}},
};

// Android stored 2x, panel size and 1x for each aspect ratio (4:3, then 5:3).
struct AndroidView {
  int resolution;
  bool full;
};
constexpr AndroidView kAndroidViews[] = {
    {2, true}, {1, true}, {0, true}, {2, false}, {1, false}, {0, false}};
constexpr int kAndroidViewsCount = sizeof kAndroidViews / sizeof *kAndroidViews;
inline int android_view(int index, bool dds) {
  // The RG DDS panel is exactly 3x. Keep saved 2x views distinct.
  if (index < 0 || index >= kAndroidViewsCount) return dds ? 4 : 0;
  return dds ? 3 + index % 3 : index;
}

// The game's language: cfg:u's language byte (runtime/guest/title.cpp: 1 EN, 2 FR, 3 DE, 4 IT,
// 5 ES), 0 Auto - what the platform passes (Android: the builder's choice, else the device's
// language; okarina-linux: none, the game's default, English). The game asks once, at its start,
// so a choice applies at the next start. Which languages each region's game offers is
// title.cpp's table again (tests/app/t_menu.cpp compares the two): USA EN FR ES, EUR EN FR DE
// IT ES, JPN only Japanese.
constexpr int kLanguageMax = 5;
inline const char* language_name(int v, Words ui = {}) {
  const char* const names[kLanguageMax + 1] = {
      "Auto",
      ui("English", "Englisch", "Anglais", "Inglés", "Inglese"),
      ui("French", "Französisch", "Français", "Francés", "Francese"),
      ui("German", "Deutsch", "Allemand", "Alemán", "Tedesco"),
      ui("Italian", "Italienisch", "Italien", "Italiano", "Italiano"),
      ui("Spanish", "Spanisch", "Espagnol", "Español", "Spagnolo")};
  return v >= 0 && v <= kLanguageMax ? names[v] : "";
}
// The code the guest's --language takes for byte v (1..5); "" for Auto or anything else.
inline const char* language_code(int v) {
  static const char* const codes[kLanguageMax + 1] = {"", "en", "fr", "de", "it", "es"};
  return v >= 0 && v <= kLanguageMax ? codes[v] : "";
}
// The languages the game of cfg region `region` (0 JPN, 1 USA, 2 EUR) offers, in the order the
// menu steps through them; 0 for JPN or a region not known.
inline int languages(int region, const int** list) {
  static const int kUsa[] = {1, 2, 5}, kEur[] = {1, 2, 3, 4, 5};
  *list = region == 1 ? kUsa : region == 2 ? kEur : nullptr;
  return region == 1 ? 3 : region == 2 ? 5 : 0;
}
// The byte the game of `region` answers for the code `code` (the guest's --language): the
// region's own for a language it offers, else 1 English (title.cpp's language_default).
inline int language_of(int region, const char* code) {
  const int* list;
  const int n = languages(region, &list);
  for (int i = 0; i < n && code != nullptr; ++i)
    if (strcmp(language_code(list[i]), code) == 0) return list[i];
  return 1;
}
// The cfg region of the guest's title line ("guest: title <US|EUR|JPN> language <n>", the text
// after "guest: title "); -1 for anything else.
inline int region_of_title(const char* line) {
  return strncmp(line, "US ", 3) == 0 ? 1 : strncmp(line, "EUR ", 4) == 0 ? 2
         : strncmp(line, "JPN ", 4) == 0 ? 0 : -1;
}

// The settings the menu keeps from one start to the next, in <files>/settings.txt.
struct Settings {
  int view = -1;       // standalone Android only, index into kAndroidViews
  int render = 0;      // index into kRenderList
  int counter = 0;     // the counter of new pictures a second shown
  int dead_zone = 10;  // the stick's dead zone in percent of its range (input.h): 0..30 by 5
  int language = 0;    // the game's language at the next start (language_name): 0 Auto, 1..5
  int fps60 = -1;      // -1 uses the 60 FPS default, 0 selects 30, 1 selects 60
  // Indexed by Control, from kL2 through kPadRight.
  int trigger[kBindingCount] = {kTriggerSlot1, kTriggerSlot2, kTriggerCounter, kTriggerCounter,
                                kTriggerView, kTriggerOcarina, kTriggerIron, kTriggerHover};
};
constexpr int kDeadZoneMax = 30, kDeadZoneStep = 5;

// Only pad_left and pad_right used a different order in settings.txt.
// Keep their original Off, Iron and Hover values, then append the other actions.
constexpr int horizontal_action(int value) {
  return value == 0 ? kTriggerOff : value == 1 ? kTriggerIron : value == 2 ? kTriggerHover : value - 2;
}
constexpr int horizontal_value(int action) {
  return action == kTriggerOff ? 0 : action == kTriggerIron ? 1 : action == kTriggerHover ? 2 : action + 2;
}

// "name=value" lines; an unknown name or a value out of range leaves the default. A file of
// before 2026-12-14 may hold "smooth=": the menu's smoothing, taken out that day (the smoothed
// upscale cost the GPU time the fight against Ganondorf did not have, docs/architecture/
// 07-audio.md); the name is unknown now. okarina-linux --smooth 1 still draws it.
inline void parse(const char* text, Settings* s) {
  *s = Settings();
  for (const char* p = text; p != nullptr && *p != '\0';) {
    char name[16];
    int v = 0;
    if (sscanf(p, "%15[a-z_]=%d", name, &v) == 2) {
      if (strcmp(name, "render") == 0 && v >= 0 && v < kRenders) s->render = v;
      else if (strcmp(name, "view") == 0 && v >= 0 && v < kAndroidViewsCount) s->view = v;
      else if (strcmp(name, "counter") == 0 && (v == 0 || v == 1)) s->counter = v;
      else if (strcmp(name, "dead_zone") == 0 && v >= 0 && v <= kDeadZoneMax && v % kDeadZoneStep == 0)
        s->dead_zone = v;
      else if (strcmp(name, "language") == 0 && v >= 0 && v <= kLanguageMax) s->language = v;
      else if (strcmp(name, "fps") == 0 && (v == 30 || v == 60)) s->fps60 = v == 60 ? 1 : 0;
      else if (v >= 0 && v < kTriggers) {
        static constexpr const char* keys[kBindingCount] = {
            "l_two", "r_two", "l_three", "r_three", "pad_up", "pad_down", "pad_left", "pad_right"};
        for (int i = 0; i < kBindingCount; ++i) {
          if (strcmp(name, keys[i]) != 0) continue;
          s->trigger[i] = i == kPadLeft || i == kPadRight ? horizontal_action(v) : v;
          break;
        }
      }
    }
    p = strchr(p, '\n');
    if (p != nullptr) ++p;
  }
}
inline void format(const Settings& s, char* out, size_t size) {
  const int n = snprintf(out, size, "render=%d\ncounter=%d\ndead_zone=%d\nlanguage=%d\n"
                         "l_two=%d\nr_two=%d\nl_three=%d\nr_three=%d\n"
                         "pad_left=%d\npad_right=%d\npad_up=%d\npad_down=%d\n",
                         s.render, s.counter, s.dead_zone, s.language,
                         s.trigger[kL2], s.trigger[kR2], s.trigger[kL3], s.trigger[kR3],
                         horizontal_value(s.trigger[kPadLeft]), horizontal_value(s.trigger[kPadRight]),
                         s.trigger[kPadUp], s.trigger[kPadDown]);
  if (n <= 0 || size_t(n) >= size) return;
  if (s.view >= 0) snprintf(out + n, size - size_t(n), "view=%d\n", s.view);
  if (s.fps60 >= 0) {
    const size_t used = strlen(out);
    snprintf(out + used, size - used, "fps=%d\n", s.fps60 == 1 ? 60 : 30);
  }
}
// False when the file is not there or cannot be read; *s is then the defaults.
inline bool load(const char* path, Settings* s) {
  *s = Settings();
  FILE* f = fopen(path, "r");
  if (f == nullptr) return false;
  char text[512];
  const size_t n = fread(text, 1, sizeof text - 1, f);
  fclose(f);
  text[n] = '\0';
  parse(text, s);
  return true;
}
// Written beside and renamed into place, so a cut write leaves the old file.
inline bool save(const char* path, const Settings& s) {
  char tmp[1300], text[160];
  if (size_t(snprintf(tmp, sizeof tmp, "%s.tmp", path)) >= sizeof tmp) return false;
  format(s, text, sizeof text);
  FILE* f = fopen(tmp, "w");
  if (f == nullptr) return false;
  const bool ok = fputs(text, f) >= 0;
  return (fclose(f) == 0) && ok && rename(tmp, path) == 0;
}

struct State {
  bool open = false;
  bool has_launcher = true;
  Words ui;
  Page page = kList;
  int sel = kResume;
  int setting = kFps60;
  int control = kL2;  // the controls' page's choice
  bool boots_available = true;  // the guest installed the boots hook for this title
  int slot = 1;
  int previous_slot = 1;  // B in the grid, or returning to play after a trigger shortcut
  bool shortcut = false;
  bool proceed = false;  // confirmation starts on Cancel
  Settings set;
  int last_used = -1;    // last successful save or load
  int region = -1;       // the game's cfg region (languages()); -1 until the guest's title line
  char message[128] = ""; // one line for the player on the top screen ("" none)
  // The finger (touch()): whether one that went down in the menu is still there, where it was last,
  // and the row that was the chosen one before it came and has been since (-1: none).
  bool finger = false;
  int finger_x = 0, finger_y = 0, finger_row = -1;
};

inline void say(State& s, const char* text) { snprintf(s.message, sizeof s.message, "%s", text); }

inline bool state_row(const State& s) { return s.sel == kSaveState || s.sel == kLoadState; }
inline bool confirmation(const State& s) {
  return s.page == kConfirmState || s.page == kConfirmLauncher || s.page == kConfirmQuit;
}
inline int target_slot(const State& s) { return s.sel == kSaveQuit ? 0 : s.slot; }

inline int rows(const State& s) {
  switch (s.page) {
    case kList: return kItems;
    case kSettingsPage: return kSettingItems;
    case kControlsPage: return kControlItems;
    default: return 0;
  }
}

// Only lists and slot navigation repeat. A setting, confirmation or
// action always requires a fresh press.
inline bool repeatable(const State& s, int key) {
  if (key == kKeyUp || key == kKeyDown) return rows(s) > 0 || s.page == kSlotGrid;
  if (key == kKeyLeft || key == kKeyRight)
    return s.page == kSlotGrid || (s.page == kList && state_row(s));
  return false;
}

// Each list keeps its own cursor. Leaving a submenu restores the parent row.
template <class S>
inline auto& selected_row(S& s) {
  if (s.page == kSettingsPage) return s.setting;
  if (s.page == kControlsPage) return s.control;
  return s.sel;
}

inline void slot_name(int slot, char* out, size_t size, Words ui = {}) {
  if (slot == 0) snprintf(out, size, "%s", ui.quick());
  else snprintf(out, size, "%s %d", ui("Slot", "Platz", "Emplacement", "Ranura", "Slot"), slot);
}

// kCheckSlot asks the run to check the actual directory, including a recoverable backup.
inline Action check_slot(State& s, bool occupied) {
  if (!occupied) {
    if (s.sel == kSaveState || s.sel == kSaveQuit) return kSave;
    char name[24];
    slot_name(s.slot, name, sizeof name, s.ui);
    if (s.slot)
      snprintf(s.message, sizeof s.message, s.ui("%s is empty.", "%s ist leer.", "%s est vide.",
                                                 "%s está vacía.", "%s vuoto."), name);
    else
      snprintf(s.message, sizeof s.message, "%s", s.ui("Quick is empty.", "Schnellspeicher ist leer.",
          "Aucune sauvegarde rapide.", "No hay guardado rápido.", "Nessun salvataggio rapido."));
    return s.shortcut ? kClose : kRedraw;
  }
  s.page = kConfirmState;
  s.proceed = false;
  return kRedraw;
}

// Whether the pictures in between are on as the menu now has them.
inline bool fps60_on(const State& s) { return s.set.fps60 != 0; }

inline int step(int v, int by, int lo, int hi) {
  v += by;
  return v < lo ? lo : v > hi ? hi : v;
}

// The next language of the game's region after s.set.language, by d (+1 or -1): Auto, then the
// region's in languages() order, round. False when the region offers no choice.
inline bool step_language(State& s, int d) {
  const int* list;
  const int n = languages(s.region, &list);
  if (n == 0) return false;
  int at = 0;  // 0 Auto, i + 1 list[i]; a value the region does not offer counts as Auto
  for (int i = 0; i < n; ++i)
    if (list[i] == s.set.language) at = i + 1;
  at = (at + n + 1 + d) % (n + 1);
  s.set.language = at == 0 ? 0 : list[at - 1];
  return true;
}

inline bool action_available(const State& s, int action) {
  return s.boots_available || (action != kTriggerIron && action != kTriggerHover);
}

inline bool opens_page(Page page, int item) {
  return (page == kList && item == kSettings) ||
         (page == kSettingsPage && (item == kControls || item == kInfo));
}

// Settings and Controls both end with a Back row.
inline Action key_submenu(State& s, Key k) {
  int& item = selected_row(s);
  const int count = rows(s);
  if (k == kKeyBack || (k == kKeyAccept && item == count - 1)) {
    s.page = s.page == kControlsPage ? kSettingsPage : kList;
    return kRedraw;
  }
  const int d = k == kKeyLeft ? -1 : 1;
  switch (k) {
    case kKeyUp:
      item = (item + count - 1) % count;
      return kRedraw;
    case kKeyDown:
      item = (item + 1) % count;
      return kRedraw;
    case kKeyAccept:
      if (s.page == kSettingsPage && item == kScreenshot) return kShot;
      if (opens_page(s.page, item)) {
        s.page = item == kControls ? kControlsPage : kInfoPage;
        return kRedraw;
      }
      if (s.page == kControlsPage && item == kDeadZone) return kNone;
      break;
    case kKeyLeft:
    case kKeyRight: break;
    default: return kNone;
  }
  if (s.page == kSettingsPage) {
    switch (item) {
      case kFps60:
        s.set.fps60 = fps60_on(s) ? 0 : 1;
        return kSetting;
      case kCounter:
        s.set.counter ^= 1;
        return kSetting;
      case kLanguage: return step_language(s, d) ? kSetting : kNone;
      default: return kNone;
    }
  }
  if (s.control >= kL2 && s.control < kBindingCount) {
    int& action = s.set.trigger[s.control];
    do {
      action = (action + kTriggers + d) % kTriggers;
    } while (!action_available(s, action));
    return kSetting;
  }
  if (s.control != kDeadZone) return kNone;
  s.set.dead_zone = step(s.set.dead_zone, d * kDeadZoneStep, 0, kDeadZoneMax);
  return kSetting;
}

inline void cancel_touch(State& s) {
  s.finger = false;
  s.finger_x = s.finger_y = 0;
  s.finger_row = -1;
}

inline Action move_slot(State& s, int by) {
  s.slot = (s.slot + by + kSlots + 1) % (kSlots + 1);
  return kRedraw;
}

inline Action key_grid(State& s, Key k) {
  switch (k) {
    case kKeyUp: case kKeyPrevTen: return move_slot(s, -kGridSide);
    case kKeyDown: case kKeyNextTen: return move_slot(s, kGridSide);
    case kKeyLeft: return move_slot(s, -1);
    case kKeyRight: return move_slot(s, 1);
    case kKeyBack: s.slot = s.previous_slot; break;
    case kKeyAccept: case kKeySlots: break;
    default: return kNone;
  }
  s.page = kList;  // Choosing a cell never starts a save or load.
  return kRedraw;
}

inline Action key_confirm(State& s, Key k) {
  if (k == kKeyLeft || k == kKeyRight) {
    s.proceed = k == kKeyRight;
    return kRedraw;
  }
  if (k != kKeyBack && k != kKeyAccept) return kNone;
  s.page = kList;
  if (k == kKeyAccept && s.proceed) {
    if (s.sel == kLauncher) return kReturn;
    if (s.sel == kQuitGame) return kQuit;
    return s.sel == kLoadState ? kLoad : kSave;
  }
  return s.shortcut ? kClose : kRedraw;
}

// One key. The menu is open; kKeyToggle and B close it.
inline Action key(State& s, Key k) {
  // A button takes over even if later keys return to the same row, page or slot.
  // A tap dispatches its own key only after the finger is up.
  cancel_touch(s);
  if (k == kKeyToggle) return kClose;
  if (confirmation(s)) return key_confirm(s, k);
  if (s.page == kSlotGrid) return key_grid(s, k);
  if (s.page == kInfoPage) {
    if (k == kKeyAccept || k == kKeyBack) {
      s.page = kSettingsPage;
      return kRedraw;
    }
    return kNone;
  }
  s.message[0] = '\0';
  if (s.page == kControlsPage || s.page == kSettingsPage) return key_submenu(s, k);
  switch (k) {
    case kKeyQuickSave:
    case kKeyQuickLoad:
      s.shortcut = true;
      s.previous_slot = s.slot;
      s.slot = 0;
      s.sel = k == kKeyQuickSave ? kSaveState : kLoadState;
      return kCheckSlot;
    case kKeySlots:
      if (!state_row(s)) return kNone;
      s.previous_slot = s.slot;
      s.page = kSlotGrid;
      return kRedraw;
    case kKeyPrevTen:
    case kKeyNextTen:
      if (!state_row(s)) return kNone;
      return move_slot(s, k == kKeyNextTen ? kGridSide : -kGridSide);
    case kKeyUp:
    case kKeyDown:
      do {
        s.sel = (s.sel + (k == kKeyUp ? kItems - 1 : 1)) % kItems;
      } while (!s.has_launcher && s.sel == kLauncher);
      return kRedraw;
    case kKeyBack:
      return kClose;
    case kKeyLeft:
    case kKeyRight:
      if (state_row(s)) return move_slot(s, k == kKeyRight ? 1 : -1);
      return kNone;
    case kKeyAccept:
      switch (s.sel) {
        case kResume: return kClose;
        case kSaveState:
        case kSaveQuit:
        case kLoadState: return kCheckSlot;
        case kLauncher:
          if (!s.has_launcher) return kNone;
          s.page = kConfirmLauncher;
          s.proceed = false;
          return kRedraw;
        case kSettings:
          s.page = kSettingsPage;
          s.setting = kFps60;
          return kRedraw;
        case kQuitGame:
          s.page = kConfirmQuit;
          s.proceed = false;
          return kRedraw;
        default: return kNone;
      }
    default:
      return kNone;
  }
}

// What the run tells the menu's picture.
constexpr int kInfoLines = 10, kInfoCols = 96;
struct View : panel_status::Status {
  char quick_date[24] = "";     // independent of the selected slot
  char date[48] = "";            // selected slot's local time or saving status
  int recent_slot = -1;         // last used, otherwise the newest saved slot
  int64_t free_mib = -1;          // available on the states volume when the grid opened
  bool occupied[kSlots + 1] = {};  // all slots on the grid, Quick and selected elsewhere
  int language_auto = 1;         // the language Auto gives this run (language_of the platform's)
  int fps60 = 0;                 // the guest's word on the pictures in between (boundary.h
                                 // guest_interp): 0 not told yet, 1 available, 2 not available
  char info[kInfoLines][kInfoCols] = {};
  const state_picture::Picture* picture = nullptr;  // the chosen slot's; nullptr: it has none
};

// --- The picture: RGBA8 pixels, row 0 the top, each pixel R, G, B, A in memory order. --------
constexpr uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a = 255) {
  return r | g << 8 | b << 16 | a << 24;
}
constexpr uint32_t kText = rgba(245, 249, 251), kBody = rgba(192, 207, 218),
                   kValue = rgba(155, 179, 200), kHint = rgba(177, 194, 210),
                   kPanel = rgba(11, 17, 24), kBar = rgba(17, 27, 38),
                   kChosen = rgba(31, 44, 53), kLine = rgba(41, 53, 65),
                   kMuted = rgba(124, 146, 164), kAccent = rgba(220, 255, 148), kDanger = rgba(255, 152, 144),
                   kDim = rgba(0, 0, 0, 96);

struct Canvas {
  uint32_t* px;
  int w, h;
};

struct Rect {
  int x, y, w, h;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Layout units refer to the RG DS Plus panel. The upper RG DDS panel is wider.
inline float scale(const Canvas& c) { return std::min(c.w / 1024.f, c.h / 768.f); }
inline int units(const Canvas& c, int n) { return int(n * scale(c) + .5f); }
inline int row_of(const Canvas& c) { return units(c, 72); }
inline void fill(const Canvas& c, int x, int y, int w, int h, uint32_t colour) {
  const int left = std::max(0, x), right = std::min(c.w, x + w);
  if (left >= right) return;
  for (int j = std::max(0, y); j < y + h && j < c.h; ++j)
    std::fill(c.px + j * c.w + left, c.px + j * c.w + right, colour);
}

inline void put(const Canvas& c, Rect r, const char* line, float size, uint32_t colour,
                bool bold = false, float align = 0) {
  if (!*line || r.w <= 0 || r.h <= 0) return;
  size *= scale(c);
  const float width = launcher::geist_width(line, size, bold);
  if (width > r.w) size *= r.w / width;
  launcher::geist_put({c.px, c.w, c.h, c.w}, line, size, bold, r.x + r.w * align,
                      r.y + r.h * .5f, colour, align);
}

inline int group(const State& s, int item) {
  if (s.page == kControlsPage) return (item >= kPadUp) + (item >= kDeadZone) + (item >= kControlsBack);
  if (s.page == kSettingsPage) return item == kSettingsBack;
  return (item >= kSettings) + (item >= kSaveQuit);
}

inline int group_gap(const State& s, const Canvas& c) {
  return units(c, s.page == kControlsPage ? 24 : 34);
}

// Drawing and touch share the same rows. The dividers belong to neither group.
inline Rect list_rect(const State& s, const Canvas& c, int item) {
  if (item < 0 || item >= rows(s)) return {};
  const int gap = group_gap(s, c);
  if (s.page == kSettingsPage) {
    const int height = units(c, 88);
    const int top = (c.h - row_of(c) - kSettingItems * height - gap) / 2;
    return {0, top + item * height + group(s, item) * gap, c.w, height};
  }
  const int top = units(c, 16);
  const bool hide = s.page == kList && !s.has_launcher;
  if (hide && item == kLauncher) return {};
  const int n = rows(s) - int(hide);
  const int space = c.h - row_of(c) - top - units(c, 12) - gap * group(s, rows(s) - 1);
  if (hide && item > kLauncher) --item;
  return {0, top + gap * group(s, item) + space * item / n, c.w,
          space * (item + 1) / n - space * item / n};
}

inline const char* label(int item, Words ui = {}) {
  const char* const names[kItems] = {
      ui("Resume", "Fortsetzen", "Reprendre", "Continuar", "Riprendi"),
      ui("Save state", "Speicherpunkt erstellen", "Créer un état", "Guardar estado", "Salva stato"),
      ui("Load state", "Speicherpunkt laden", "Charger un état", "Cargar estado", "Carica stato"),
      ui("Settings", "Einstellungen", "Paramètres", "Ajustes", "Impostazioni"),
      ui("Save and quit", "Speichern und Beenden", "Sauvegarder et quitter", "Guardar y salir", "Salva ed esci"),
      ui("Back to launcher", "Zurück zum Launcher", "Retour au lanceur", "Volver al lanzador", "Torna al launcher"),
      ui("Quit game", "Spiel beenden", "Quitter le jeu", "Salir del juego", "Esci dal gioco")};
  return item >= 0 && item < kItems ? names[item] : "";
}

inline const char* setting_label(int item, Words ui = {}) {
  const char* const names[kSettingItems] = {
      ui("Frames per Second", "Bilder pro Sekunde", "Images par seconde", "Fotogramas por segundo", "Fotogrammi al secondo"),
      ui.counter(),
      ui("Game Language", "Spielsprache", "Langue du jeu", "Idioma del juego", "Lingua del gioco"),
      ui("Screenshot", "Bildschirmfoto", "Capture d'écran", "Captura de pantalla", "Cattura schermo"),
      ui("Controls", "Steuerung", "Commandes", "Controles", "Comandi"),
      ui("Info", "Info", "Infos", "Información", "Informazioni"), ui.back()};
  return item >= 0 && item < kSettingItems ? names[item] : "";
}

inline bool setting_value(const State& s, const View& v, int item, char* out, size_t size) {
  const Words ui = s.ui;
  switch (item) {
    case kCounter:
      snprintf(out, size, "%s", s.set.counter ? ui("On", "Ein", "Oui", "Sí", "Sì") : ui.off());
      return true;
    case kFps60:
      snprintf(out, size, "%s", v.fps60 != 2 && fps60_on(s) ? "60" : "30");
      return v.fps60 != 2;
    case kLanguage: {
      const int* list;
      if (s.region < 0)
        snprintf(out, size, "%s", ui("not known yet", "Noch unbekannt", "Inconnue", "Sin determinar", "Non disponibile"));
      else if (languages(s.region, &list) == 0)
        snprintf(out, size, "%s", ui("Japanese", "Japanisch", "Japonais", "Japonés", "Giapponese"));
      else if (s.set.language == 0) snprintf(out, size, "Auto: %s", language_name(v.language_auto, ui));
      else snprintf(out, size, "%s", language_name(s.set.language, ui));
      return s.region == 1 || s.region == 2;
    }
    default: out[0] = '\0'; return false;
  }
}

inline const char* control_label(int item, Words ui = {}) {
  const char* const names[kControlItems] = {
      "L2", "R2", "L3", "R3",
      ui("D-pad up", "Steuerkreuz oben", "Croix haut", "Cruceta arriba", "Croce su"),
      ui("D-pad down", "Steuerkreuz unten", "Croix bas", "Cruceta abajo", "Croce giù"),
      ui("D-pad left", "Steuerkreuz links", "Croix gauche", "Cruceta izquierda", "Croce sinistra"),
      ui("D-pad right", "Steuerkreuz rechts", "Croix droite", "Cruceta derecha", "Croce destra"),
      ui("Stick dead zone", "Stick-Totzone", "Zone morte du stick", "Zona muerta del stick", "Zona morta dello stick"),
      ui.back()};
  return item >= 0 && item < kControlItems ? names[item] : "";
}

inline const char* row_label(const State& s, int item) {
  if (s.page == kControlsPage) return control_label(item, s.ui);
  if (s.page == kSettingsPage) return setting_label(item, s.ui);
  return label(item, s.ui);
}

inline bool control_value(const State& s, int item, char* out, size_t size) {
  const Words ui = s.ui;
  const char* const triggers[kTriggers] = {
      ui("Off", "Aus", "Aucune", "Ninguno", "Nessuno"),
      ui("Item slot I", "Gegenstand I", "Objet I", "Objeto I", "Oggetto I"),
      ui("Item slot II", "Gegenstand II", "Objet II", "Objeto II", "Oggetto II"),
      ui("Ocarina", "Okarina", "Ocarina", "Ocarina", "Ocarina"),
      ui("View / Navi", "Sicht / Navi", "Vue / Navi", "Vista / Navi", "Visuale / Navi"),
      ui("Quick save", "Schnellspeichern", "Sauvegarde rapide", "Guardado rápido", "Salvataggio rapido"),
      ui("Quick load", "Schnellladen", "Chargement rapide", "Carga rápida", "Caricamento rapido"),
      ui.counter(),
      ui("Iron Boots", "Eisenstiefel", "Bottes de plomb", "Botas de hierro", "Calzari di ferro"),
      ui("Hover Boots", "Gleitstiefel", "Bottes des airs", "Botas voladoras", "Calzari alati")};
  if (item >= kL2 && item < kBindingCount) {
    const int action = s.set.trigger[item];
    const char* unavailable = ui(" (N/A)", " (n. v.)", " (indisp.)", " (n/d)", " (n/d)");
    snprintf(out, size, "%s%s", triggers[action], action_available(s, action) ? "" : unavailable);
  } else if (item == kDeadZone) {
    snprintf(out, size, "%d %%", s.set.dead_zone);
  } else {
    out[0] = '\0';
    return false;
  }
  return true;
}

// True if the value has left and right targets.
inline bool value(const State& s, const View& v, int item, char* out, size_t size) {
  if (s.page == kControlsPage) return control_value(s, item, out, size);
  if (s.page == kSettingsPage) return setting_value(s, v, item, out, size);
  out[0] = '\0';
  switch (item) {
    case kSaveQuit:
      snprintf(out, size, "%s · %s", s.ui.quick(), v.occupied[0] ? v.quick_date : s.ui.empty());
      return false;
    case kSaveState:
    case kLoadState: {
      char name[24];
      slot_name(s.slot, name, sizeof name, s.ui);
      snprintf(out, size, "%s · %s", name, v.occupied[s.slot] ? v.date : s.ui.empty());
      return true;
    }
    default: return false;
  }
}

struct Choice {
  char line[80];
  Rect bounds;  // Empty for a label or a read-only value.
};

inline int choice_size(const State& s, int item) {
  return s.page == kList && (item == kSaveState || item == kLoadState) ? 27 : 33;
}

// Measure the heavier weight for both states. Selecting a row must not move
// the two halves of its value under a held finger.
inline Choice choice_for(const State& s, const View& v, const Canvas& c, int item) {
  Choice out{};
  if (!value(s, v, item, out.line, sizeof out.line)) return out;
  const Rect row = list_rect(s, c, item);
  const int text = int(launcher::geist_width(out.line, choice_size(s, item) * scale(c), true) + 1);
  const int width = std::max(units(c, 60), text) + units(c, 108);
  out.bounds = {c.w - units(c, 32) - width, row.y, width, row.h};
  return out;
}

// Flat, antialiased marks use the same opaque background as the letters.
inline void ink(const Canvas& c, int x, int y, uint32_t colour, float coverage) {
  if (coverage <= 0 || x < 0 || x >= c.w || y < 0 || y >= c.h) return;
  auto& pixel = c.px[y * c.w + x];
  const unsigned a = unsigned(std::min(1.f, coverage) * 256);
  const auto channel = [&](unsigned shift) {
    return (((pixel >> shift & 255) * (256 - a) + (colour >> shift & 255) * a) >> 8);
  };
  pixel = rgba(channel(0), channel(8), channel(16));
}

inline void pointer(const Canvas& c, int x, int y) {
  const int r = units(c, 11);
  for (int j = -r; j < r; ++j)
    for (int i = 0; i < r * 2; ++i)
      ink(c, x + i, y + j, kAccent, .75f * (r - std::abs(j + .5f)) - i);
}

inline void chevron(const Canvas& c, int x, int y, int direction, uint32_t colour) {
  const int r = units(c, 10);
  for (int j = -r; j <= r; ++j)
    for (int i = -r; i <= r; ++i) {
      const float distance = std::abs(i * direction + .8f * (std::abs(j) - r * .5f));
      ink(c, x + i, y + j, colour, 2 * scale(c) + .5f - distance);
    }
}

// Only the visual state is interpolated. The new row and its touch targets
// take effect on the input event, even when a transition is interrupted.
struct Highlight {
  int previous = -1;
  float progress = 1;
  float slide = 0;
  float change = 0;
  bool moving() const { return previous >= 0 || slide != 0 || change != 0; }
};

inline float ease_remaining(uint64_t elapsed, uint64_t duration) {
  if (elapsed >= duration) return 0;
  const float left = 1 - float(elapsed) / duration;
  return left * left;
}

// The compositor keeps its texture after the CPU canvases are released.
// Fade on normal game frames, including one last frame with no overlay.
struct MenuFade {
  static constexpr uint64_t kDuration = 100'000'000;
  uint64_t start = 0;
  uint8_t from = 0;

  // Fade is the amount of transparency added to the existing texture.
  static uint8_t opening(uint64_t elapsed) {
    return uint8_t(176 * ease_remaining(elapsed, kDuration));
  }
  uint8_t closing(uint64_t now) {
    const int opacity = int((255 - from) * .75f * ease_remaining(now - start, kDuration));
    if (opacity) return uint8_t(255 - opacity);
    start = 0;
    return 0;
  }
};

struct RowTransition {
  static constexpr uint64_t kDuration = 100'000'000;  // 100 ms
  Page page = kList;
  int row = -1;
  uint64_t start = 0;
  Highlight initial;

  static int depth(Page p) {
    if (p == kList) return 0;
    if (p == kSettingsPage) return 1;
    if (p == kControlsPage || p == kInfoPage) return 2;
    return -1;  // confirmations and the slot grid open immediately
  }

  void changed(const State& s, uint64_t now) {
    page = s.page;
    row = selected_row(s);
    start = now;
    initial = {};
    initial.change = 1;
  }

  Highlight frame(const State& s, uint64_t now) {
    const int next = rows(s) ? selected_row(s) : -1;
    if (page != s.page || row != next) {
      initial = {};
      if (page == s.page && row >= 0) initial.previous = row;
      if (depth(page) >= 0 && depth(s.page) >= 0 && depth(page) != depth(s.page))
        initial.slide = depth(page) < depth(s.page) ? 1 : -1;
      page = s.page;
      row = next;
      start = now;
    }
    const float left = ease_remaining(now - start, kDuration);
    if (!left) return {};
    return {initial.previous, initial.previous >= 0 ? 1 - left : 1,
            initial.slide * left, initial.change * left};
  }
};

inline uint32_t blend_colour(uint32_t from, uint32_t to, float amount) {
  const auto channel = [=](unsigned shift) {
    const int base = (from >> shift) & 255, selected = (to >> shift) & 255;
    return int(base + (selected - base) * amount + .5f);
  };
  return rgba(channel(0), channel(8), channel(16));
}

inline void paint_list(const State& s, const View& v, const Canvas& c, Highlight focus, int dx) {
  const int left = units(c, 98) + dx, right = c.w - units(c, 58) + dx;
  for (int i = 0; i < rows(s); ++i) {
    const bool active = i == selected_row(s);
    const Rect row = list_rect(s, c, i);
    if (!row.h) continue;
    const int mid = row.y + row.h / 2;
    if (i && group(s, i) != group(s, i - 1))
      fill(c, left, row.y - group_gap(s, c) / 2, right - left, 1, kLine);
    if (active) {
      fill(c, 0, row.y, c.w, row.h, blend_colour(kPanel, kChosen, .5f + .5f * focus.progress));
      pointer(c, dx + units(c, 50) - int(units(c, 8) * (1 - focus.progress)), mid);
    } else if (i == focus.previous) {
      fill(c, 0, row.y, c.w, row.h, blend_colour(kPanel, kChosen, .5f * (1 - focus.progress)));
    }
    auto [line, choice] = choice_for(s, v, c, i);
    choice.x += dx;
    const bool slot = s.page == kList && (i == kSaveState || i == kLoadState || i == kSaveQuit);
    const bool empty = slot && !v.occupied[i == kSaveQuit ? 0 : s.slot];
    const auto arrows = active ? kAccent : kValue;
    const auto value_colour = empty ? (active ? kBody : kMuted) : arrows;
    const auto colour = active ? kText : kBody;
    put(c, {left, row.y, (choice.w ? choice.x : right) - left, row.h},
        row_label(s, i), 36, colour, active);
    if (choice.w) {
      const int edge = units(c, 26), gutter = units(c, 54);
      chevron(c, choice.x + edge, mid, -1, arrows);
      chevron(c, choice.x + choice.w - edge, mid, 1, arrows);
      const float change = active ? focus.change : 0;
      const int y = row.y + int(units(c, 6) * change + .5f);
      put(c, {choice.x + gutter, y, choice.w - 2 * gutter, row.h},
          line, choice_size(s, i), blend_colour(value_colour, kValue, change), active && !empty, 1);
    } else if (opens_page(s.page, i)) {
      chevron(c, right, mid, 1, arrows);
    } else {
      const int start = slot ? left + int(launcher::geist_width(row_label(s, i), 36 * scale(c), true)) +
                               units(c, 28) : c.w / 2 + dx;
      put(c, {start, row.y, right - start - units(c, 28), row.h},
          line, slot ? 27 : 33, empty ? kMuted : kValue, false, 1);
    }
  }
}

// Slot previews are the player's existing captures. The frame and caption
// also cover empty slots and states saved without a preview.
inline void paint_slot(const State& s, const View& v, const Canvas& c) {
  const state_picture::Picture* p = v.picture;
  const bool has = p != nullptr && !p->empty();
  int w = c.w * 2 / 5, h = has ? int(long(w) * p->h / p->w) : w * 3 / 5;
  if (h > c.h / 2) w = int(long(w) * (c.h / 2) / h), h = c.h / 2;
  const int x = (c.w - w) / 2, y = (c.h - h) / 2;
  const int rim = std::max(1, units(c, 2));
  fill(c, x - rim, y - rim, w + 2 * rim, h + 2 * rim, kValue);
  if (has) {
    state_picture::scale(
        p->w, p->h, w, h,
        [p](int i, int j) { return &p->rgb[(size_t(j) * size_t(p->w) + size_t(i)) * 3]; },
        [&](int i, int j, uint8_t r, uint8_t g, uint8_t b) { c.px[(y + j) * c.w + x + i] = rgba(r, g, b); });
  } else {
    fill(c, x, y, w, h, kPanel);
    const char* missing = s.ui("No picture", "Keine Vorschau", "Sans aperçu", "Sin vista previa", "Nessuna anteprima");
    put(c, {x, y, w, h}, v.occupied[s.slot] ? missing : s.ui.empty(), 34, kHint, false, .5f);
  }
  char line[80], name[24];
  slot_name(s.slot, name, sizeof name, s.ui);
  snprintf(line, sizeof line, "%s%s%s", name, v.occupied[s.slot] ? " · " : "", v.occupied[s.slot] ? v.date : "");
  const int text = int(launcher::geist_width(line, 30 * scale(c), true)) + units(c, 36);
  const int bar = std::min(c.w, std::max(w + rim * 2, text));
  const Rect caption{(c.w - bar) / 2, y + h + rim, bar, row_of(c)};
  fill(c, caption.x, caption.y, bar, caption.h, kBar);
  put(c, caption, line, 30, kText, true, .5f);
}

inline void message(const Canvas& c, const char* line) {
  const int y = c.h - row_of(c), pad = units(c, 48);
  fill(c, 0, y, c.w, row_of(c), kBar);
  put(c, {pad, y, c.w - 2 * pad, row_of(c)}, line, 32, kText);
}

inline void paint_top(const State& s, const View& v, const Canvas& c) {
  const int row = units(c, 56), pad = units(c, 54), mark = units(c, 6);
  fill(c, 0, 0, c.w, c.h, kDim);
  fill(c, 0, 0, c.w, row, kBar);
  for (int i = 0; i < 2; ++i)
    fill(c, pad + i * mark * 2, (row - mark * 4) / 2, mark, mark * 4, kAccent);
  const char* parent = s.ui("Paused", "Pausiert", "En pause", "En pausa", "In pausa");
  const char* child = nullptr;
  if (s.page == kSettingsPage || s.page == kControlsPage || s.page == kInfoPage) {
    parent = label(kSettings, s.ui);
    if (s.page != kSettingsPage) child = setting_label(s.page == kControlsPage ? kControls : kInfo, s.ui);
  } else if (s.page == kSlotGrid || confirmation(s)) {
    parent = label(s.sel, s.ui);
    if (s.page == kSlotGrid) child = s.ui.slots();
  }
  const int left = pad + units(c, 34);
  const int width = int(launcher::geist_width(parent, 29 * scale(c), false)) + 1;
  put(c, {left, 0, width, row}, parent, 29, child ? kValue : kBody);
  if (child) {
    const int next = left + width + units(c, 54);
    chevron(c, left + width + units(c, 27), row / 2, 1, kHint);
    put(c, {next, 0, c.w - units(c, 320) - next, row}, child, 29, kBody);
  }
  int end = c.w - pad;
  if (v.battery >= 0) {
    char percent[12];
    snprintf(percent, sizeof percent, "%u%%", unsigned(v.battery));
    const int size = int(launcher::geist_width(percent, 29 * scale(c), false)) + 1;
    const uint32_t rgb = panel_status::colour(v, 0xc0cfda);
    put(c, {end - size, 0, size, row}, percent, 29, rgba(rgb >> 16, (rgb >> 8) & 255, rgb & 255), false, 1);
    end -= size;
  }
  if (*v.clock) {
    char line[24];
    snprintf(line, sizeof line, "%s%s", v.clock, v.battery >= 0 ? "  ·  " : "");
    put(c, {c.w / 2, 0, end - c.w / 2, row}, line, 29, kBody, false, 1);
  }
  if (state_row(s)) paint_slot(s, v, c);
  if (*s.message) message(c, s.message);
}

inline Rect grid_cell(const Canvas& c, int slot) {
  const int col = slot % kGridSide, line = slot / kGridSide;
  const int w = (c.w - units(c, 80)) / kGridSide, h = (c.h - 2 * row_of(c)) / kGridSide;
  const int gap = std::max(1, units(c, 3));
  return {(c.w - kGridSide * w) / 2 + col * w + gap, (c.h - kGridSide * h) / 2 + line * h + gap,
          w - 2 * gap, h - 2 * gap};
}

inline void saved_dot(const Canvas& c, int x, int y, bool selected = false) {
  const int r = std::max(1, units(c, 5));
  const auto colour = selected ? rgba(33, 75, 47) : kAccent;
  for (int j = -r; j < r; ++j)
    for (int i = -r; i < r; ++i)
      ink(c, x + i, y + j, colour, r + .5f - std::hypot(i + .5f, j + .5f));
}

constexpr auto kEmptySlot = rgba(15, 23, 32);

// Match both launchers. Never round the available capacity up.
inline void free_space(int64_t mib, Words ui, char* out, size_t size) {
  const char* free = ui("free", "frei", "libres", "libres", "liberi");
  if (mib >= 1024) {
    const char decimal = ui.language >= 1 && ui.language <= 4 ? ',' : '.';
    snprintf(out, size, "%lld%c%d GiB %s", static_cast<long long>(mib / 1024), decimal,
             int(mib % 1024 * 10 / 1024), free);
  } else if (mib >= 0) snprintf(out, size, "%d MiB %s", int(mib), free);
  else if (size) out[0] = '\0';
}

inline void paint_grid(const State& s, const View& v, const Canvas& c) {
  const Words ui = s.ui;
  int used = 0;
  for (int i = 1; i <= kSlots; ++i) used += v.occupied[i];
  char title[32], space[32];
  free_space(v.free_mib, ui, space, sizeof space);
  snprintf(title, sizeof title, ui("Saved %d/%d", "Belegt %d/%d", "Occupés %d/%d", "Usados %d/%d", "Occupati %d/%d"),
           used, kSlots);
  const int pad = grid_cell(c, 0).x, dot = grid_cell(c, 2).x, row = row_of(c);
  put(c, {pad, 0, units(c, 32), row}, "Q", 30, kAccent, true);
  put(c, {pad + units(c, 36), 0, units(c, 130), row}, ui.quick(), 30, kBody);
  saved_dot(c, dot, row / 2);
  put(c, {dot + units(c, 18), 0, units(c, 222), row}, title, 30, kBody);
  const int stroke = std::max(1, units(c, 3));
  if (v.recent_slot >= 0) {
    const int start = c.w / 2;
    fill(c, start, row / 2, units(c, 26), stroke, kAccent);
    put(c, {start + units(c, 40), 0, units(c, 150), row},
        ui("Latest", "Zuletzt", "Récent", "Reciente", "Recente"), 27, kBody);
  }
  const int edge = c.w / 2 + units(c, 206);
  put(c, {edge, 0, c.w - edge - pad, row}, space, 30, kValue, false, 1);
  const int inset = units(c, 12);
  constexpr auto empty = rgba(106, 128, 149);
  for (int i = 0; i <= kSlots; ++i) {
    const Rect r = grid_cell(c, i);
    const bool saved = v.occupied[i], selected = i == s.slot, quick = i == 0;
    fill(c, r.x, r.y, r.w, r.h, selected ? kAccent : quick ? rgba(37, 54, 46) : saved ? kLine : kEmptySlot);
    if (quick && !selected) fill(c, r.x, r.y, units(c, 4), r.h, kAccent);
    char name[16] = "Q";
    if (!quick) snprintf(name, sizeof name, "%d", i);
    const auto colour = selected ? kPanel : quick ? kAccent : saved ? kText : empty;
    put(c, r, name, selected || saved || quick ? 32 : 28, colour, selected || saved || quick, .5f);
    if (saved) saved_dot(c, r.x + r.w - inset, r.y + inset, selected);
    if (saved && i == v.recent_slot)
      fill(c, r.x + r.w / 3, r.y + r.h - 2 * stroke, r.w / 3, stroke, selected ? kPanel : kAccent);
  }
}

inline Rect confirm_button(const Canvas& c, int yes) {
  const int gap = units(c, 12), w = units(c, 320);
  return {c.w / 2 + (yes ? gap : -w - gap), c.h * 3 / 5, w, units(c, 96)};
}

inline void confirmation_title(const State& s, char* out, size_t size) {
  const Words ui = s.ui;
  if (s.page == kConfirmQuit) {
    snprintf(out, size, "%s", ui("Quit game?", "Spiel beenden?", "Quitter le jeu ?", "¿Salir del juego?", "Uscire dal gioco?"));
  } else if (s.page == kConfirmLauncher) {
    snprintf(out, size, "%s", ui("Back to launcher?", "Zurück zum Launcher?", "Retour au lanceur ?",
                                  "¿Volver al lanzador?", "Tornare al launcher?"));
  } else if (s.sel == kSaveQuit) {
    snprintf(out, size, "%s", ui("Overwrite Quick and quit?", "Schnellspeicher überschreiben und beenden?",
                                  "Remplacer la sauvegarde rapide et quitter ?",
                                  "¿Sobrescribir el guardado rápido y salir?",
                                  "Sovrascrivere il salvataggio rapido e uscire?"));
  } else if (!s.slot) {
    const char* prompt = s.sel == kSaveState ?
        ui("Overwrite Quick?", "Schnellspeicher überschreiben?", "Remplacer la sauvegarde rapide ?",
           "¿Sobrescribir el guardado rápido?", "Sovrascrivere il salvataggio rapido?") :
        ui("Load Quick?", "Schnellspeicher laden?", "Charger la sauvegarde rapide ?",
           "¿Cargar el guardado rápido?", "Caricare il salvataggio rapido?");
    snprintf(out, size, "%s", prompt);
  } else {
    const char* prompt = s.sel == kSaveState ?
        ui("Overwrite Slot %d?", "Platz %d überschreiben?", "Remplacer l'état de l'emplacement %d ?",
           "¿Sobrescribir la ranura %d?", "Sovrascrivere lo slot %d?") :
        ui("Load Slot %d?", "Platz %d laden?", "Charger l'état de l'emplacement %d ?",
           "¿Cargar la ranura %d?", "Caricare lo slot %d?");
    snprintf(out, size, prompt, s.slot);
  }
}

inline void paint_confirmation(const State& s, const View& v, const Canvas& c) {
  const Words ui = s.ui;
  const int row = row_of(c);
  const bool launcher = s.page == kConfirmLauncher;
  const bool save = s.sel == kSaveState || s.sel == kSaveQuit;
  const char* verb = s.page == kConfirmQuit ? ui.quit() : launcher ? ui.go_back() : save ?
      ui("Overwrite", "Überschreiben", "Remplacer", "Sobrescribir", "Sovrascrivi") : ui.load();
  char title[96];
  confirmation_title(s, title, sizeof title);
  const int y = c.h / 3 - row / 2;
  if (s.page == kConfirmState) put(c, {0, y - row, c.w, row}, v.date, 28, kValue, false, .5f);
  const int pad = units(c, 40);
  put(c, {pad, y, c.w - 2 * pad, row}, title, 56, kText, true, .5f);
  const char* warning = save ?
      ui("The previous state will be lost.", "Der bisherige Speicherpunkt geht verloren.",
         "L'état précédent sera perdu.", "Se perderá el estado anterior.", "Lo stato precedente andrà perso.") :
      ui("Unsaved progress will be lost.", "Ungespeicherter Fortschritt geht verloren.",
         "La progression non sauvegardée sera perdue.", "Se perderá el progreso sin guardar.",
         "I progressi non salvati andranno persi.");
  put(c, {pad, y + row, c.w - 2 * pad, row}, warning, 29, kBody, false, .5f);
  for (int yes = 0; yes <= 1; ++yes) {
    const Rect r = confirm_button(c, yes);
    const bool selected = yes == int(s.proceed);
    fill(c, r.x, r.y, r.w, r.h, selected ? (yes ? kDanger : kAccent) : kLine);
    put(c, r, yes ? verb : ui.cancel(), 34, selected ? kPanel : kBody, selected, .5f);
  }
}

inline void paint_info(const View& v, const Canvas& c, int dx) {
  const int pad = units(c, 58), height = (c.h - row_of(c) - pad) / kInfoLines;
  for (int i = 0; i < kInfoLines; ++i) {
    const Rect row{pad + dx, pad / 2 + height * i, c.w - pad * 2, height};
    if (i == 3 && !*v.info[i]) fill(c, row.x, row.y + row.h / 2, row.w, 1, kLine);
    else put(c, row, v.info[i], i == 0 ? 39 : 32, i == 0 ? kText : i < 5 ? kBody : kValue, i == 0);
  }
}

// Only controller shortcuts go in the footer. The left third remains the
// touch target for the slot grid while a save or load row is selected.
inline void key_cap(const Canvas& c, int x, const char* key, const char* action, int width) {
  const int r = units(c, 20), mid = c.h - row_of(c) / 2;
  for (int j = -r; j < r; ++j)
    for (int i = -r; i < r; ++i)
      ink(c, x + r + i, mid + j, kHint, r + .5f - std::hypot(i + .5f, j + .5f));
  put(c, {x, mid - r, 2 * r, 2 * r}, key, 27, kPanel, true, .5f);
  put(c, {x + units(c, 54), mid - r, width, 2 * r}, action, 30, kHint);
}

inline const char* accept_label(const State& s) {
  const Words ui = s.ui;
  if (s.page == kSlotGrid) return ui("Select", "Wählen", "Choisir", "Elegir", "Scegli");
  if (confirmation(s)) return "OK";
  if (opens_page(s.page, selected_row(s))) return ui("Open", "Öffnen", "Ouvrir", "Abrir", "Apri");
  if (s.page == kSettingsPage && s.setting == kScreenshot)
    return ui("Capture", "Aufnehmen", "Capturer", "Capturar", "Cattura");
  if (s.page != kList) return nullptr;
  switch (s.sel) {
    case kResume: return label(kResume, ui);
    case kSaveState:
    case kSaveQuit: return ui("Save", "Speichern", "Sauvegarder", "Guardar", "Salva");
    case kLauncher: return ui.go_back();
    case kLoadState: return ui.load();
    case kQuitGame: return ui.quit();
    default: return nullptr;
  }
}

inline void paint_keys(const State& s, const View& v, const Canvas& c) {
  const Words ui = s.ui;
  const int y = c.h - row_of(c), left = units(c, 54);
  fill(c, 0, y, c.w, 1, kLine);
  const bool confirm = confirmation(s);
  const bool resume = s.page == kList && s.sel == kResume;
  if (s.page == kList && state_row(s)) {
    key_cap(c, left, "X", ui.slots(), c.w / 3);
  } else if (confirm || (rows(s) && choice_for(s, v, c, selected_row(s)).bounds.w)) {
    chevron(c, left + units(c, 6), y + row_of(c) / 2, -1, kHint);
    chevron(c, left + units(c, 37), y + row_of(c) / 2, 1, kHint);
    const char* hint = confirm ? ui("Choose", "Wählen", "Choisir", "Elegir", "Scegli")
                               : ui("Change", "Ändern", "Modifier", "Cambiar", "Modifica");
    put(c, {left + units(c, 64), y, c.w / 3, row_of(c)}, hint, 30, kHint);
  }
  int end = c.w - left;
  const auto right_key = [&](const char* key, const char* action) {
    const int width = int(launcher::geist_width(action, 30 * scale(c), false)) + 1;
    end -= left + width;
    key_cap(c, end, key, action, width);
    end -= units(c, 48);
  };
  if (!resume) right_key("B", confirm ? ui.cancel() : ui.back());
  if (const char* action = accept_label(s)) right_key("A", action);
}

inline void paint_bottom(const State& s, const View& v, const Canvas& c, Highlight focus = {}) {
  fill(c, 0, 0, c.w, c.h, kPanel);
  const int dx = int(std::round(units(c, 18) * focus.slide));
  switch (s.page) {
    case kConfirmQuit:
    case kConfirmLauncher:
    case kConfirmState: paint_confirmation(s, v, c); break;
    case kSlotGrid: paint_grid(s, v, c); break;
    case kInfoPage: paint_info(v, c, dx); break;
    case kList:
    case kSettingsPage:
    case kControlsPage: paint_list(s, v, c, focus, dx); break;
  }
  paint_keys(s, v, c);
}

// The finger on the bottom screen, in the pixels of its canvas `c` (only the size is read). The row
// under it becomes the chosen one while it is down, so a finger that landed beside its row can slide
// onto it; lifting it does what the row does: on an adjustable value its left half is the left key and
// its right half the right one, anywhere else on the row A. Saving and loading cannot be taken
// back, so there the first tap only chooses the row and shows the slot's picture; a tap on the row
// that is the chosen one already is A. A confirmation needs a new gesture on its own button.
inline Action touch(State& s, const View& v, Finger what, int x, int y, const Canvas& c) {
  if (what == kFingerCancel) {
    cancel_touch(s);
    return kNone;
  }
  if (what == kFingerDown) s.finger = true;
  if (!s.finger) return kNone;
  if (what == kFingerUp) s.finger = false;  // it was lifted where it was last
  else s.finger_x = x, s.finger_y = y;
  if (s.page == kInfoPage) return what == kFingerUp ? key(s, kKeyAccept) : kNone;
  if (confirmation(s) || s.page == kSlotGrid) {
    const bool grid = s.page == kSlotGrid;
    int hit = -1;
    for (int i = 0; i <= (grid ? kSlots : 1); ++i)
      if ((grid ? grid_cell(c, i) : confirm_button(c, i)).contains(s.finger_x, s.finger_y)) hit = i;
    if (what == kFingerDown) s.finger_row = hit;
    if (s.finger_row != hit) s.finger_row = -1;
    if (what != kFingerUp || s.finger_row < 0) return kNone;
    if (grid) s.slot = hit;
    else s.proceed = hit == 1;
    return key(s, kKeyAccept);
  }
  if (s.page == kList && state_row(s) && s.finger_x >= 0 && s.finger_x < c.w / 3 &&
      s.finger_y >= c.h - row_of(c) && s.finger_y < c.h) {
    if (what == kFingerDown) s.finger_row = kItems;
    return what == kFingerUp && s.finger_row == kItems ? key(s, kKeySlots) : kNone;
  }
  int item = -1;
  for (int i = 0; i < rows(s); ++i)
    if (list_rect(s, c, i).contains(s.finger_x, s.finger_y)) item = i;
  int& chosen = selected_row(s);
  if (what != kFingerUp) {
    if (what == kFingerDown) s.finger_row = chosen;
    if (item < 0 || item == chosen) return kNone;
    chosen = item, s.finger_row = -1;
    s.message[0] = '\0';
    return kRedraw;
  }
  if (item < 0 || item != chosen) return kNone;
  const Rect choice = choice_for(s, v, c, item).bounds;
  if (choice.w && s.finger_x >= choice.x)
    return key(s, s.finger_x < choice.x + choice.w / 2 ? kKeyLeft : kKeyRight);
  if (s.page == kList && state_row(s) && s.finger_row != item) return kNone;
  return key(s, kKeyAccept);
}

// A line for the player over the running game (a savestate's answer): a bar at the top screen's
// lower edge, the rest of the canvas clear.
inline void paint_toast(const char* line, const Canvas& c) {
  fill(c, 0, 0, c.w, c.h, rgba(0, 0, 0, 0));
  message(c, line);
}

}  // namespace menu

#endif  // APP_JNI_MENU_H
