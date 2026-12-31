// The in-game menu without the run (app/jni/menu.h), key by key, its settings file, its picture,
// and the screenshot's PNG (app/jni/png_store.h) read back. Prints "PASS menu" or each failure.
// Usage: t_menu <scratch dir>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "menu.h"
#include "resume.h"
#include "png_store.h"
#include "title.h"

// Count direct requests from the encoder, excluding stdio's internal allocations.
static size_t allocated;
extern "C" void* __real_malloc(size_t);
extern "C" void* __real_calloc(size_t, size_t);
extern "C" void* __wrap_malloc(size_t n) {
  allocated += n;
  return __real_malloc(n);
}
extern "C" void* __wrap_calloc(size_t n, size_t size) {
  allocated += n * size;
  return __real_calloc(n, size);
}

namespace {
int failures = 0;
void expect(bool ok, int line, const char* what) {
  if (ok) return;
  printf("FAIL line %d: %s\n", line, what);
  ++failures;
}
#define EXPECT(c) expect((c), __LINE__, #c)

menu::State opened() {
  menu::State s;
  s.open = true;
  return s;
}
// `n` presses of `k`; the last one's action.
menu::Action press(menu::State& s, menu::Key k, int n = 1) {
  menu::Action a = menu::kNone;
  for (int i = 0; i < n; ++i) a = menu::key(s, k);
  return a;
}
uint32_t be32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

std::vector<uint8_t> read_file(const char* path) {
  std::vector<uint8_t> bytes;
  if (FILE* f = fopen(path, "rb")) {
    uint8_t buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
    fclose(f);
  }
  return bytes;
}

void check_png(const char* path, int tw, int th, int bw, int bh) {
  const uint32_t w = tw > bw ? tw : bw, h = th + bh;
  std::vector<uint8_t> expected(size_t(h) * (1 + w * 3), 0);
  // Paint in display coordinates. The two readbacks start at the bottom of each panel.
  auto panel = [&](int width, int height, int first) {
    std::vector<uint8_t> rgba(size_t(width) * height * 4);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const size_t at = (size_t(height - y - 1) * width + x) * 4;
        rgba[at] = uint8_t(1 + x * 7);
        rgba[at + 1] = uint8_t(2 + y * 11);
        rgba[at + 2] = uint8_t((first ? 173 : 3) + x / 7 + y / 11);
        rgba[at + 3] = uint8_t(x - y);
        const size_t to = size_t(first + y) * (1 + w * 3) + 1 + ((w - width) / 2 + x) * 3;
        memcpy(expected.data() + to, rgba.data() + at, 3);
      }
    }
    return rgba;
  };
  auto top = panel(tw, th, 0), bottom = panel(bw, bh, th);
  allocated = 0;
  EXPECT(png_store::write(path, {top.data(), tw, th}, {bottom.data(), bw, bh}));
  EXPECT(allocated == 1 + w * 3);
  const auto f = read_file(path);
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  EXPECT(f.size() > 8 + 25 + 12 + 12 && memcmp(f.data(), sig, 8) == 0);
  std::vector<uint8_t> idat;
  int chunks = 0;
  bool crc_ok = true, end = false;
  const char* const types[] = {"IHDR", "IDAT", "IEND"};
  for (size_t at = 8; at + 12 <= f.size() && !end;) {
    const uint32_t n = be32(&f[at]);
    if (at + 12 + n > f.size()) break;
    crc_ok = crc_ok && png_store::crc32(0, &f[at + 4], 4 + n) == be32(&f[at + 8 + n]);
    if (chunks >= 3 || memcmp(&f[at + 4], types[chunks], 4) != 0) break;
    if (chunks == 0) {
      EXPECT(n == 13 && be32(&f[at + 8]) == w && be32(&f[at + 12]) == h &&
             f[at + 16] == 8 && f[at + 17] == 2 && !f[at + 18] && !f[at + 19] && !f[at + 20]);
    } else if (chunks == 1) {
      idat.assign(&f[at + 8], &f[at + 8] + n);
    } else {
      end = n == 0 && at + 12 == f.size();
    }
    ++chunks, at += 12 + n;
  }
  EXPECT(chunks == 3 && crc_ok && end);
  EXPECT(idat.size() > 6 && idat[0] == 0x78 && idat[1] == 0x01);
  std::vector<uint8_t> raw;
  size_t at = 2;
  bool last = false;
  while (!last && at + 5 <= idat.size()) {
    last = (idat[at] & 1) != 0;
    EXPECT((idat[at] >> 1) == 0);  // stored
    const uint32_t n = idat[at + 1] | uint32_t(idat[at + 2]) << 8;
    EXPECT((n ^ (idat[at + 3] | uint32_t(idat[at + 4]) << 8)) == 0xFFFF);
    EXPECT(n > 0 && (last || n == 65535));
    if (at + 5 + n > idat.size()) break;
    raw.insert(raw.end(), &idat[at + 5], &idat[at + 5] + n);
    at += 5 + n;
  }
  EXPECT(last && at + 4 == idat.size());
  if (last && at + 4 == idat.size())
    EXPECT(be32(&idat[at]) == png_store::adler32(1, raw.data(), raw.size()));
  EXPECT(raw == expected);
}

int count(const menu::Canvas& c, uint32_t colour) {
  int n = 0;
  for (int i = 0; i < c.w * c.h; ++i) n += c.px[i] == colour ? 1 : 0;
  return n;
}

// The three lower panels and the smaller canvases that previous builds used.
constexpr std::pair<int, int> bottom_sizes[] = {
    {640, 480}, {1024, 768}, {960, 720}, {320, 240}, {512, 384}, {480, 360}};

void check_choice(const menu::State& s, const menu::View& v, const menu::Canvas& c,
                  int item, bool adjustable) {
  const auto row = menu::list_rect(s, c, item);
  const auto choice = menu::choice_for(s, v, c, item).bounds;
  if (!adjustable) {
    EXPECT(choice.w == 0);
    return;
  }
  EXPECT(choice.w > 1 && choice.h > 0);
  EXPECT(row.contains(choice.x, choice.y));
  EXPECT(row.contains(choice.x + choice.w - 1, choice.y + choice.h - 1));
  // The full label must fit beside the touch target, even in the selected weight.
  const char* name = menu::row_label(s, item);
  const float right = menu::units(c, 98) + launcher::geist_width(name, 36 * menu::scale(c), true);
  if (right >= choice.x)
    printf("Label %s overlaps %s at %dx%d (%.1f >= %d)\n", name, menu::choice_for(s, v, c, item).line,
           c.w, c.h, right, choice.x);
  EXPECT(right < choice.x);
  EXPECT(choice.x + choice.w == c.w - menu::units(c, 32));
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  using namespace menu;
  {
    std::string root = std::string(argv[1]) + "/resume-XXXXXX";
    EXPECT(mkdtemp(root.data()) != nullptr);
    int reads = 0;
    auto valid = [&](const std::string& path) {
      ++reads;
      return !path.ends_with("/slot99");
    };
    auto find = [&](std::string pin = "") { return resume_state::latest(root.c_str(), pin, valid); };
    auto save = [&](std::string name, time_t time, bool complete = true) {
      const auto dir = root + "/" + name;
      EXPECT(mkdir(dir.c_str(), 0700) == 0);
      auto file = [&](const char* leaf) {
        FILE* f = fopen((dir + leaf).c_str(), "wb");
        EXPECT(f && fclose(f) == 0);
      };
      file("/guest.bin");
      if (complete) file("/renderer.bin");
      if (name.ends_with(".old")) file("/OOT3DSST");
      timespec times[] = {{time, 0}, {time, 0}};
      EXPECT(utimensat(AT_FDCWD, dir.c_str(), times, 0) == 0);
    };
    bool occupied[kSlots + 1]{};
    auto marker = [&](int used = -1) { return StateSlot::grid(root.c_str(), used, occupied); };
    EXPECT(marker() == -1 && marker(0) == -1);
    auto recall = [&] { return StateSlot::recall(argv[1], root.c_str()); };
    EXPECT(recall() == -1 && !StateSlot::remember(argv[1], 100) && !StateSlot::remember(argv[1], -1));
    EXPECT(find().empty() && reads == 0);
    save("quick", 100);
    save("slot7", 110);
    EXPECT(marker() == 7 && marker(0) == 0 && marker(42) == 7);
    EXPECT(StateSlot::remember(argv[1], 7) && recall() == 7);
    EXPECT(StateSlot::remember(argv[1], 0) && recall() == 0);
    EXPECT(occupied[0] && occupied[7] && !occupied[42]);
    save("slot8", 120, false);
    save("slot99", 130);
    save("slot100", 140);
    save("slot7.tmp", 150);
    const auto pin = find();
    EXPECT(pin.starts_with("slot7|110|") && reads == 2);
    EXPECT(rename((root + "/quick").c_str(), (root + "/previous").c_str()) == 0);
    EXPECT(marker(0) == 99 && !occupied[0] && recall() == -1);
    EXPECT(StateSlot::remember(argv[1], 99) && recall() == 99);
    save("quick", 160);
    EXPECT(marker() == 0 && marker(7) == 7);
    EXPECT(find().starts_with("quick|160|") && find(pin) == pin);
    EXPECT(truncate((root + "/slot7/guest.bin").c_str(), 1) == 0 && find(pin).empty());
    save("slot1.old", 170);
    EXPECT(marker() == 1 && occupied[1]);
    EXPECT(find().starts_with("slot1.old|170|"));
    for (int i = 2; i < 99; ++i)
      if (i != 7 && i != 8) save("slot" + std::to_string(i), 200 + i);
    reads = 0;
    EXPECT(find().starts_with("slot98|298|") && reads == 1);
    EXPECT(resume_state::latest(root.c_str(), "", [](const auto&) { return false; }).empty());
  }
  {  // the list: starts at Resume, wraps both ways
    State s = opened();
    EXPECT(s.sel == kResume);
    EXPECT(press(s, kKeyUp) == kRedraw && s.sel == kQuitGame);
    EXPECT(press(s, kKeyDown) == kRedraw && s.sel == kResume);
    EXPECT(press(s, kKeyDown, kItems) == kRedraw && s.sel == kResume);
    EXPECT(press(s, kKeyDown, 3) == kRedraw && s.sel == kSettings);
    EXPECT(strcmp(label(s.sel), "Settings") == 0 && !strcmp(accept_label(s), "Open"));
    EXPECT(press(s, kKeyRight) == kNone && press(s, kKeyLeft) == kNone);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage);
    EXPECT(s.setting == kFps60 && !strcmp(setting_label(s.setting), "Frames per Second"));
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kCounter);
    EXPECT(!strcmp(setting_label(s.setting), "Frame counter"));
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kLanguage);
    EXPECT(!strcmp(setting_label(s.setting), "Game Language"));
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kScreenshot);
    EXPECT(!strcmp(setting_label(s.setting), "Screenshot") && !strcmp(accept_label(s), "Capture"));
    EXPECT(press(s, kKeyLeft) == kNone && press(s, kKeyRight) == kNone);
    EXPECT(press(s, kKeyAccept) == kShot && s.page == kSettingsPage);
    say(s, "Saved");
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kControls && !s.message[0]);
    EXPECT(!strcmp(setting_label(s.setting), "Controls") && !strcmp(accept_label(s), "Open"));
    EXPECT(press(s, kKeyLeft) == kNone && press(s, kKeyRight) == kNone);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kControlsPage && s.control == kL2);
    EXPECT(press(s, kKeyBack) == kRedraw && s.page == kSettingsPage && s.setting == kControls);
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kInfo);
    EXPECT(!strcmp(setting_label(s.setting), "Info") && !strcmp(accept_label(s), "Open"));
    EXPECT(press(s, kKeyLeft) == kNone && press(s, kKeyRight) == kNone);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kInfoPage);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage && s.setting == kInfo);
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kSettingsBack);
    EXPECT(!strcmp(setting_label(s.setting), "Back") && press(s, kKeyLeft) == kNone);
    EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kFps60);
    EXPECT(press(s, kKeyUp) == kRedraw && s.setting == kSettingsBack);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kList && s.sel == kSettings);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage && s.setting == kFps60);
    EXPECT(press(s, kKeyToggle) == kClose);
    EXPECT(press(s, kKeyBack) == kRedraw && s.page == kList && s.sel == kSettings);
    EXPECT(press(s, kKeyDown) == kRedraw && s.sel == kSaveQuit);
    EXPECT(s.set.fps60 == -1 && s.set.counter == 0 && s.set.language == 0);
  }
  {  // A row switch is visual only. Actions and hints follow the new row immediately.
    State s = opened();
    RowTransition motion;
    EXPECT(motion.frame(s, 0).progress == 1 && strcmp(accept_label(s), "Resume") == 0);
    press(s, kKeyDown);
    auto focus = motion.frame(s, 1);
    EXPECT(focus.previous == kResume && focus.progress == 0);
    EXPECT(strcmp(accept_label(s), "Save") == 0);
    focus = motion.frame(s, 1 + RowTransition::kDuration / 2);
    EXPECT(focus.progress > 0 && focus.progress < 1);
    press(s, kKeyDown);
    const uint64_t now = RowTransition::kDuration;
    EXPECT(motion.frame(s, now).previous == kSaveState && strcmp(accept_label(s), "Load") == 0);
    EXPECT(motion.frame(s, now + RowTransition::kDuration).progress == 1);
    press(s, kKeyDown, kSettings - kLoadState);
    EXPECT(s.sel == kSettings && strcmp(accept_label(s), "Open") == 0);
    EXPECT(press(s, kKeyAccept) == kRedraw && motion.frame(s, 2 * now).previous == -1);
    press(s, kKeyDown);
    EXPECT(motion.frame(s, 2 * now).previous == kFps60 && !accept_label(s));
    press(s, kKeyDown, kControls - kCounter);
    EXPECT(s.setting == kControls && strcmp(accept_label(s), "Open") == 0);
    motion.frame(s, 2 * now);
    EXPECT(press(s, kKeyAccept) == kRedraw && motion.frame(s, 2 * now).previous == -1);
    press(s, kKeyDown);
    EXPECT(motion.frame(s, 3 * now).previous == kL2 && !accept_label(s));
    press(s, kKeyBack);
    EXPECT(motion.frame(s, 3 * now).previous == -1 && s.page == kSettingsPage && s.setting == kControls);
    press(s, kKeyBack);
    EXPECT(motion.frame(s, 3 * now).previous == -1 && s.page == kList && s.sel == kSettings);
  }
  {  // A new input immediately supersedes the animation of the old page or value.
    State s = opened();
    RowTransition motion;
    constexpr uint64_t step = RowTransition::kDuration;
    s.sel = kSettings;
    EXPECT(!motion.frame(s, 0).moving());
    press(s, kKeyAccept);
    EXPECT(motion.frame(s, 1).slide == 1);
    const float slide = motion.frame(s, 1 + step / 2).slide;
    EXPECT(slide > 0 && slide < 1);
    EXPECT(press(s, kKeyRight) == kSetting);
    motion.changed(s, step);
    const auto value = motion.frame(s, step);
    EXPECT(value.slide == 0 && value.change == 1 && value.previous < 0);
    EXPECT(motion.frame(s, step + step / 2).change < 1);
    EXPECT(!motion.frame(s, step * 2).moving());
    s.setting = kInfo;
    press(s, kKeyAccept);
    EXPECT(motion.frame(s, step * 2).slide == 1);
    press(s, kKeyBack);
    EXPECT(motion.frame(s, step * 2).slide == -1);
    press(s, kKeyBack);
    EXPECT(motion.frame(s, step * 2).slide == -1);
    s.sel = kSaveState;
    press(s, kKeySlots);
    EXPECT(!motion.frame(s, step * 2).moving());
  }
  {  // A quick resume fades from the opacity already on screen.
    const auto half = MenuFade::kDuration / 2;
    const auto fading = MenuFade::opening(half);
    EXPECT(fading > 0 && fading < MenuFade::opening(0));
    EXPECT(MenuFade::opening(2 * half) == 0);
    MenuFade exit{1, fading};
    const auto first = exit.closing(1);
    EXPECT(first > fading && exit.closing(1 + half) > first);
    EXPECT(exit.closing(1 + 2 * half) == 0 && !exit.start);
  }
  {  // Only list navigation and slot selection repeat.
    State s = opened();
    for (auto page : {kList, kSettingsPage, kControlsPage, kSlotGrid,
                      kConfirmState, kConfirmLauncher, kConfirmQuit, kInfoPage}) {
      s.page = page;
      s.sel = kSaveState;
      const bool list = page == kList || page == kSettingsPage || page == kControlsPage;
      const bool slots = page == kSlotGrid || page == kList;
      for (int k = 0; k < kKeys; ++k) {
        const bool vertical = k == kKeyUp || k == kKeyDown;
        const bool horizontal = k == kKeyLeft || k == kKeyRight;
        EXPECT(repeatable(s, k) == ((vertical && (list || page == kSlotGrid)) ||
                                    (horizontal && slots)));
      }
    }
    s.page = kList;
    s.sel = kLoadState;
    EXPECT(repeatable(s, kKeyRight));
    s.sel = kSettings;
    EXPECT(!repeatable(s, kKeyRight));
  }
  {  // The menu key closes all pages. B goes up one level from Info.
    State s = opened();
    EXPECT(press(s, kKeyAccept) == kClose);
    press(s, kKeyDown, 3);
    EXPECT(press(s, kKeyBack) == kClose);
    EXPECT(press(s, kKeyToggle) == kClose);
    s.sel = kSettings;
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage);
    EXPECT(press(s, kKeyUp, 2) == kRedraw && s.setting == kInfo);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kInfoPage);
    EXPECT(press(s, kKeyDown) == kNone && s.page == kInfoPage && s.setting == kInfo);
    EXPECT(press(s, kKeyToggle) == kClose);
    EXPECT(press(s, kKeyBack) == kRedraw && s.page == kSettingsPage && s.setting == kInfo);
    EXPECT(press(s, kKeyBack) == kRedraw && s.page == kList && s.sel == kSettings);
  }
  {  // Quick and 99 numbered slots. The grid only selects, even on a saved slot.
    State s = opened();
    s.sel = kSaveState;
    EXPECT(s.slot == 1);
    EXPECT(press(s, kKeyLeft) == kRedraw && s.slot == 0);
    EXPECT(press(s, kKeyLeft) == kRedraw && s.slot == 99);
    EXPECT(press(s, kKeyNextTen) == kRedraw && s.slot == 9);
    EXPECT(press(s, kKeyPrevTen) == kRedraw && s.slot == 99);
    EXPECT(press(s, kKeySlots) == kRedraw && s.page == kSlotGrid);
    EXPECT(press(s, kKeyDown) == kRedraw && s.slot == 9);
    EXPECT(press(s, kKeyBack) == kRedraw && s.slot == 99 && s.page == kList);
    press(s, kKeySlots);
    press(s, kKeyUp, 3);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.slot == 69 && s.page == kList);
    EXPECT(press(s, kKeyAccept) == kCheckSlot && check_slot(s, false) == kSave);
    s.sel = kLoadState;
    EXPECT(press(s, kKeyAccept) == kCheckSlot && check_slot(s, false) == kRedraw);
    EXPECT(s.page == kList && strstr(s.message, "69 is empty") != nullptr);
    for (int item : {kSaveState, kLoadState}) {
      s.sel = item;
      for (Key cancel : {kKeyAccept, kKeyBack}) {
        EXPECT(press(s, kKeyAccept) == kCheckSlot && check_slot(s, true) == kRedraw);
        EXPECT(s.page == kConfirmState && !s.proceed);
        EXPECT(press(s, kKeyDown) == kNone && press(s, kKeyPrevTen) == kNone && s.slot == 69);
        EXPECT(press(s, cancel) == kRedraw && s.page == kList && s.sel == item);
      }
      EXPECT(press(s, kKeyAccept) == kCheckSlot && check_slot(s, true) == kRedraw);
      EXPECT(press(s, kKeyRight) == kRedraw && s.proceed);
      EXPECT(press(s, kKeyAccept) == (item == kSaveState ? kSave : kLoad));
    }
    for (Key shortcut : {kKeyQuickLoad, kKeyQuickSave}) {
      s = opened();
      s.slot = 85;
      EXPECT(press(s, shortcut) == kCheckSlot && s.slot == 0 && s.previous_slot == 85);
      EXPECT(check_slot(s, true) == kRedraw && !s.proceed);
      EXPECT(press(s, kKeyAccept) == kClose);
    }
  }
  {  // Changing the frame rate or counter preserves the display settings from older versions.
    EXPECT(android_view(-1, false) == 0 && android_view(-1, true) == 4);
    EXPECT(android_view(99, false) == 0);
    for (int i = 0; i < kAndroidViewsCount; ++i) {
      EXPECT(android_view(i, false) == i && android_view(i, true) == 3 + i % 3);
      EXPECT(kAndroidViews[i].resolution == 2 - i % 3 && kAndroidViews[i].full == (i < 3));
      State s = opened();
      char text[160];
      snprintf(text, sizeof text, "render=2\nview=%d\n", i);
      parse(text, &s.set);
      s.sel = kSettings;
      EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage);
      EXPECT(press(s, kKeyRight) == kSetting);
      EXPECT(press(s, kKeyDown) == kRedraw && s.setting == kCounter);
      EXPECT(press(s, kKeyAccept) == kSetting);
      format(s.set, text, sizeof text);
      Settings saved;
      parse(text, &saved);
      EXPECT(saved.render == 2 && saved.view == i && saved.fps60 == 0 && saved.counter == 1);
    }
  }
  {  // the settings: each change is told as kSetting; the ranges hold
    State s = opened();
    s.sel = kSettings;
    press(s, kKeyAccept);
    press(s, kKeyDown);
    EXPECT(s.setting == kCounter);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.counter == 1);
    EXPECT(press(s, kKeyAccept) == kSetting && s.set.counter == 0);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.counter == 1);
    EXPECT(press(s, kKeyDown, kControls - kCounter) == kRedraw && s.setting == kControls);
    EXPECT(press(s, kKeyRight) == kNone && press(s, kKeyAccept) == kRedraw && s.page == kControlsPage);
    s.control = kDeadZone;
    EXPECT(s.set.dead_zone == 10);
    EXPECT(press(s, kKeyLeft, 5) == kSetting && s.set.dead_zone == 0);
    EXPECT(press(s, kKeyRight, 9) == kSetting && s.set.dead_zone == kDeadZoneMax);
  }
  {  // The eight controls share one action list, with independent choices.
    State s = opened();
    s.sel = kSettings;
    press(s, kKeyAccept);
    press(s, kKeyDown, kControls);
    press(s, kKeyAccept);
    const Settings defaults;
    const char* labels[] = {"L2", "R2", "L3", "R3", "D-pad up", "D-pad down", "D-pad left", "D-pad right"};
    const char* actions[] = {"Off", "Item slot I", "Item slot II", "Ocarina", "View / Navi",
                             "Quick save", "Quick load", "Frame counter", "Iron Boots", "Hover Boots"};
    for (int i = kL2; i < kBindingCount; ++i) {
      EXPECT(s.control == i && strcmp(control_label(i), labels[i]) == 0);
      for (int n = 1; n <= kTriggers; ++n) {
        EXPECT(press(s, kKeyRight) == kSetting);
        Settings saved;
        char text[160], val[48];
        format(s.set, text, sizeof text);
        parse(text, &saved);
        for (int j = kL2; j < kBindingCount; ++j) {
          const int expected = (defaults.trigger[j] + (i == j ? n : 0)) % kTriggers;
          EXPECT(s.set.trigger[j] == expected && saved.trigger[j] == expected);
        }
        EXPECT(control_value(s, i, val, sizeof val) && strcmp(val, actions[s.set.trigger[i]]) == 0);
      }
      press(s, kKeyDown);
    }
    EXPECT(s.control == kDeadZone);
  }
  {  // A title without the boots hook still offers the other actions on every button.
    State s = opened();
    s.page = kControlsPage;
    s.boots_available = false;
    for (int i = kL2; i < kBindingCount; ++i) {
      s.control = i;
      for (int unavailable : {kTriggerIron, kTriggerHover}) {
        char val[48];
        s.set.trigger[i] = unavailable;
        EXPECT(control_value(s, i, val, sizeof val) && strstr(val, "(N/A)") != nullptr);
        EXPECT(s.set.trigger[i] == unavailable);
        EXPECT(press(s, kKeyAccept) == kSetting && s.set.trigger[i] == kTriggerOff);
        EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[i] == kTriggerCounter);
        EXPECT(press(s, kKeyRight) == kSetting && s.set.trigger[i] == kTriggerOff);
      }
      for (int action = kTriggerSlot1; action <= kTriggerCounter; ++action)
        EXPECT(press(s, kKeyRight) == kSetting && s.set.trigger[i] == action);
    }
  }
  {  // Default shortcuts, changes and settings from earlier versions.
    State s = opened();
    s.sel = kSettings;
    press(s, kKeyAccept);
    press(s, kKeyDown, kControls);
    press(s, kKeyAccept);
    EXPECT(s.set.trigger[kL2] == kTriggerSlot1 && s.set.trigger[kR2] == kTriggerSlot2);
    EXPECT(s.set.trigger[kL3] == kTriggerCounter && s.set.trigger[kR3] == kTriggerCounter);
    EXPECT(s.set.trigger[kPadLeft] == kTriggerIron && s.set.trigger[kPadRight] == kTriggerHover);
    EXPECT(s.set.trigger[kPadUp] == kTriggerView && s.set.trigger[kPadDown] == kTriggerOcarina);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerOff);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerHover);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerIron);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerCounter);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerQuickLoad);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerQuickSave);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kL2] == kTriggerView);
    press(s, kKeyDown);
    EXPECT(s.control == kR2 && press(s, kKeyAccept) == kSetting && s.set.trigger[kR2] == kTriggerOcarina);
    press(s, kKeyDown);
    EXPECT(s.control == kL3 && press(s, kKeyLeft) == kSetting && s.set.trigger[kL3] == kTriggerQuickLoad);
    press(s, kKeyDown);
    EXPECT(s.control == kR3 && press(s, kKeyLeft, 2) == kSetting && s.set.trigger[kR3] == kTriggerQuickSave);
    EXPECT(press(s, kKeyDown) == kRedraw && s.control == kPadUp);
    EXPECT(press(s, kKeyDown) == kRedraw && s.control == kPadDown);
    EXPECT(press(s, kKeyDown) == kRedraw && s.control == kPadLeft);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.trigger[kPadLeft] == kTriggerHover);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.trigger[kPadLeft] == kTriggerOff);
    s.control = kPadUp;
    EXPECT(press(s, kKeyRight) == kSetting && s.set.trigger[kPadUp] == kTriggerQuickSave);
    s.control = kPadDown;
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.trigger[kPadDown] == kTriggerSlot2);
    s.control = kL2;
    EXPECT(press(s, kKeyUp) == kRedraw && s.control == kControlsBack);
    EXPECT(press(s, kKeyRight) == kNone && press(s, kKeyAccept) == kRedraw);
    EXPECT(s.page == kSettingsPage && s.setting == kControls && s.sel == kSettings);
    press(s, kKeyAccept);
    EXPECT(s.page == kControlsPage && press(s, kKeyBack) == kRedraw && s.page == kSettingsPage);
    press(s, kKeyAccept);
    EXPECT(press(s, kKeyToggle) == kClose);
    Settings b;
    char text[160];
    format(s.set, text, sizeof text);
    parse(text, &b);
    EXPECT(b.trigger[kL2] == kTriggerView && b.trigger[kR2] == kTriggerOcarina);
    EXPECT(b.trigger[kL3] == kTriggerQuickLoad && b.trigger[kR3] == kTriggerQuickSave);
    EXPECT(b.trigger[kPadLeft] == kTriggerOff && b.trigger[kPadRight] == kTriggerHover);
    EXPECT(b.trigger[kPadUp] == kTriggerQuickSave && b.trigger[kPadDown] == kTriggerSlot2);
    parse("l_three=5\npad_left=2\npad_right=1\npad_up=0\npad_down=4\n", &b);
    EXPECT(b.trigger[kL3] == kTriggerQuickSave && b.trigger[kR3] == kTriggerCounter);
    EXPECT(b.trigger[kPadLeft] == kTriggerHover && b.trigger[kPadRight] == kTriggerIron);
    EXPECT(b.trigger[kPadUp] == kTriggerOff && b.trigger[kPadDown] == kTriggerView);
    format(b, text, sizeof text);
    EXPECT(strstr(text, "pad_left=2\npad_right=1\npad_up=0\npad_down=4\n") != nullptr);
    parse("pad_up=10\npad_down=-1\nl_three=10\nr_three=-1\npad_left=10\npad_right=-1\n", &b);
    EXPECT(b.trigger[kL3] == kTriggerCounter && b.trigger[kR3] == kTriggerCounter);
    EXPECT(b.trigger[kPadLeft] == kTriggerIron && b.trigger[kPadRight] == kTriggerHover);
    EXPECT(b.trigger[kPadUp] == kTriggerView && b.trigger[kPadDown] == kTriggerOcarina);
    parse("l_two=9\nr_two=0\npad_left=3\npad_right=9\n", &b);
    EXPECT(b.trigger[kL2] == kTriggerHover && b.trigger[kR2] == kTriggerOff);
    EXPECT(b.trigger[kPadLeft] == kTriggerSlot1 && b.trigger[kPadRight] == kTriggerCounter);
  }
  {  // Save and quit must not change the manually selected slot.
    State s = opened();
    s.slot = 85;
    s.sel = kSaveQuit;
    View v;
    char line[80];
    snprintf(v.date, sizeof v.date, "2024-12-24 13:15");
    EXPECT(!value(s, v, kSaveQuit, line, sizeof line) && !strcmp(line, "Quick · Empty"));
    v.occupied[0] = true;
    snprintf(v.quick_date, sizeof v.quick_date, "2026-01-21 17:00");
    EXPECT(!value(s, v, kSaveQuit, line, sizeof line) && !strcmp(line, "Quick · 2026-01-21 17:00"));
    EXPECT(press(s, kKeyAccept) == kCheckSlot && target_slot(s) == 0);
    EXPECT(check_slot(s, false) == kSave && s.slot == 85);
    EXPECT(check_slot(s, true) == kRedraw && s.page == kConfirmState && !s.proceed);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kList && s.slot == 85);
    EXPECT(press(s, kKeyAccept) == kCheckSlot && check_slot(s, true) == kRedraw);
    press(s, kKeyRight);
    EXPECT(press(s, kKeyAccept) == kSave && target_slot(s) == 0 && s.slot == 85);
    EXPECT(press(s, kKeyDown) == kRedraw && s.sel == kLauncher);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kConfirmLauncher && !s.proceed);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kList);
    press(s, kKeyAccept);
    press(s, kKeyRight);
    EXPECT(press(s, kKeyAccept) == kReturn && s.page == kList);
    s.has_launcher = false;
    s.sel = kSaveQuit;
    EXPECT(press(s, kKeyDown) == kRedraw && s.sel == kQuitGame);
    EXPECT(press(s, kKeyUp) == kRedraw && s.sel == kSaveQuit);
  }
  {  // Quit defaults to Cancel on every visit, even after moving right and backing out.
    State s = opened();
    s.sel = kQuitGame;
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kConfirmQuit && !s.proceed);
    EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kList && s.sel == kQuitGame);
    EXPECT(press(s, kKeyAccept) == kRedraw && press(s, kKeyRight) == kRedraw && s.proceed);
    EXPECT(press(s, kKeyBack) == kRedraw && s.page == kList);
    EXPECT(press(s, kKeyAccept) == kRedraw && !s.proceed);
    EXPECT(press(s, kKeyRight) == kRedraw && press(s, kKeyLeft) == kRedraw && !s.proceed);
    EXPECT(press(s, kKeyRight) == kRedraw && press(s, kKeyAccept) == kQuit);
    EXPECT(StateSlot::number("states", "states/quick") == 0);
    EXPECT(StateSlot::number("states", "states/quick.old") == 0);
    EXPECT(StateSlot::number("states", "states/slot1") == 1);
    EXPECT(StateSlot::number("states", "states/slot99.old") == 99);
    for (auto path : {"x/slot1", "states/slot0", "states/slot01", "states/slot100", "states/quick.new"})
      EXPECT(StateSlot::number("states", path) == -1);
  }
  {  // the settings file: written, read back, an unknown name and a value out of range left out
    Settings a;
    a.render = 2, a.counter = 1, a.dead_zone = 25;
    char path[600];
    snprintf(path, sizeof path, "%s/settings.txt", argv[1]);
    EXPECT(save(path, a));
    Settings b;
    EXPECT(load(path, &b));
    EXPECT(b.render == 2 && b.view == -1 && b.counter == 1 && b.dead_zone == 25);
    EXPECT(b.language == 0);
    a.language = 3;
    EXPECT(save(path, a) && load(path, &b) && b.language == 3);
    // "smooth" was the menu's smoothing until 2026-12-14: an unknown name now, as "foo".
    parse("render=7\nsmooth=1\nfoo=1\ndead_zone=12\ncounter=1\nlanguage=6\n", &b);
    EXPECT(b.render == 0 && b.counter == 1 && b.dead_zone == 10 && b.language == 0);
    char text[200];
    format(b, text, sizeof text);
    EXPECT(strstr(text, "smooth") == nullptr);
    parse("language=5\n", &b);
    EXPECT(b.language == 5);
    snprintf(path, sizeof path, "%s/none.txt", argv[1]);
    EXPECT(!load(path, &b) && b.render == 0 && b.dead_zone == 10);
  }
  {  // Frames per Second: 60 by default, switched at once, kept as fps=30/60
    State s = opened();
    s.sel = kSettings;
    press(s, kKeyAccept);
    EXPECT(fps60_on(s) && s.set.fps60 == -1);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.fps60 == 0 && !fps60_on(s));
    EXPECT(press(s, kKeyAccept) == kSetting && s.set.fps60 == 1 && fps60_on(s));
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.fps60 == 0);
    Settings b;
    char text[200];
    format(b, text, sizeof text);
    EXPECT(strstr(text, "fps=") == nullptr);    // not chosen: not written
    b.fps60 = 1;
    format(b, text, sizeof text);
    EXPECT(strstr(text, "fps=60\n") != nullptr);
    parse("fps=30\n", &b);
    EXPECT(b.fps60 == 0);
    parse("fps=45\n", &b);
    EXPECT(b.fps60 == -1);
    View v;
    const Canvas c{nullptr, 640, 480};
    v.fps60 = 2;                                // the guest has no hooks for this title
    char val[48];
    value(s, v, kFps60, val, sizeof val);
    EXPECT(strcmp(val, "30") == 0);
    check_choice(s, v, c, kFps60, false);
    v.fps60 = 1;
    value(s, v, kFps60, val, sizeof val);
    EXPECT(strcmp(val, "30") == 0);
    check_choice(s, v, c, kFps60, true);
  }
  {  // the game's language: offered only once the region is known, Auto then the region's own
    State s = opened();
    s.sel = kSettings;
    press(s, kKeyAccept);
    s.setting = kLanguage;
    EXPECT(press(s, kKeyRight) == kNone && s.set.language == 0);  // no title line yet
    s.region = 0;                                                  // JPN: always Japanese
    EXPECT(press(s, kKeyRight) == kNone && press(s, kKeyAccept) == kNone && s.set.language == 0);
    s.region = 1;  // USA: Auto, English, French, Spanish, round
    EXPECT(press(s, kKeyRight) == kSetting && s.set.language == 1);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.language == 2);
    EXPECT(press(s, kKeyAccept) == kSetting && s.set.language == 5);
    EXPECT(press(s, kKeyRight) == kSetting && s.set.language == 0);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.language == 5);
    s.set.language = 3;  // German from another dump counts as Auto on a USA game
    EXPECT(press(s, kKeyRight) == kSetting && s.set.language == 1);
    s.region = 2;  // EUR: all five
    s.set.language = 0;
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.language == 5);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.language == 4);
    EXPECT(press(s, kKeyLeft) == kSetting && s.set.language == 3);
    // The guest's title line names the region; Auto shows what the platform's code gives.
    EXPECT(region_of_title("US language 1") == 1 && region_of_title("EUR language 3") == 2 &&
           region_of_title("JPN language 0") == 0 && region_of_title("USA") == -1);
    EXPECT(language_of(2, "de") == 3 && language_of(1, "de") == 1 && language_of(2, "") == 1 &&
           language_of(2, nullptr) == 1 && language_of(0, "ja") == 1);
    EXPECT(strcmp(language_code(3), "de") == 0 && language_code(0)[0] == '\0');
    // Each region's list is title.cpp's (runtime/guest/title.cpp), value and code alike.
    for (const char* opt : {"usa", "eur", "jpn"}) {
      const Title* t = title_by_option(opt);
      EXPECT(t != nullptr);
      if (t == nullptr) continue;
      const int* list;
      const int n = languages(t->cfg_region, &list);
      EXPECT(n == int(t->language_count));
      for (int i = 0; i < n && i < int(t->language_count); ++i)
        EXPECT(list[i] == int(t->languages[i].value) &&
               strcmp(language_code(list[i]), t->languages[i].code) == 0);
      EXPECT(t->language_count == 0 || t->language_default == 1);
    }
    // What the entry says.
    View v;
    char val[48];
    s.region = -1;
    value(s, v, kLanguage, val, sizeof val);
    EXPECT(strcmp(val, "not known yet") == 0);
    s.region = 0;
    value(s, v, kLanguage, val, sizeof val);
    EXPECT(strcmp(val, "Japanese") == 0);
    s.region = 2, s.set.language = 0, v.language_auto = 4;
    value(s, v, kLanguage, val, sizeof val);
    EXPECT(strcmp(val, "Auto: Italian") == 0);
    s.set.language = 3;
    value(s, v, kLanguage, val, sizeof val);
    EXPECT(strcmp(val, "German") == 0);
  }
  {  // The same instant uses the menu's language, regardless of the host locale.
    struct tm tm{};
    tm.tm_year = 126, tm.tm_mon = 11, tm.tm_mday = 24, tm.tm_hour = 17, tm.tm_min = 49;
    tm.tm_isdst = -1;
    const time_t stamp = mktime(&tm);
    for (int language = 0; language < 5; ++language) {
      char line[24];
      StateSlot::date_text(stamp, line, sizeof line, language);
      EXPECT(!strcmp(line, language == 0 ? "2026-12-24 17:49" :
                          language == 1 ? "24.12.2026 17:49" : "24/12/2026 17:49"));
    }
  }
  {
    char space[32];
    free_space(1535, {0}, space, sizeof space);
    EXPECT(!strcmp(space, "1.4 GiB free"));
    free_space(1536, {1}, space, sizeof space);
    EXPECT(!strcmp(space, "1,5 GiB frei"));
    free_space(1009, {2}, space, sizeof space);
    EXPECT(!strcmp(space, "1009 MiB libres"));
    free_space(-1, {0}, space, sizeof space);
    EXPECT(!*space);
  }
  {
    panel_status::Status status;
    EXPECT(panel_status::colour(status, 1) == 1);
    for (bool charging : {false, true}) {
      status.charging = charging;
      for (int power : {0, 9, 10, 19, 20, 100}) {
        status.battery = power;
        EXPECT(panel_status::colour(status, 1) == (power < 10 ? 0xff9890u : power < 20 ? 0xffb469u :
                                                  charging ? 0xdcff94u : 1u));
      }
    }
#ifndef __ANDROID__
    const std::string battery = std::string(argv[1]) + "/power";
    EXPECT(mkdir(battery.c_str(), 0700) == 0);
    auto put = [&](const char* path, const char* text) {
      FILE* f = fopen((battery + path).c_str(), "w");
      EXPECT(f && fputs(text, f) >= 0 && fclose(f) == 0);
    };
    put("/type", "Battery\n");
    put("/capacity", "17\n");
    put("/status", "Charging\n");
    const auto reading = panel_status::power(argv[1]);
    EXPECT(reading.battery == 17 && reading.charging);
    put("/status", "Not charging\n");
    EXPECT(!panel_status::power(argv[1]).charging);
    put("/capacity", "102\n");
    EXPECT(panel_status::power(argv[1]).battery < 0);
#endif
  }
  {  // UI language follows the launcher. Settings and game language remain independent.
    const char* settings[] = {"Settings", "Einstellungen", "Paramètres", "Ajustes", "Impostazioni"};
    const char* screenshot[] = {"Screenshot", "Bildschirmfoto", "Capture d'écran", "Captura de pantalla", "Cattura schermo"};
    const char* quit[] = {"Quit game?", "Spiel beenden?", "Quitter le jeu ?", "¿Salir del juego?", "Uscire dal gioco?"};
    const char* controls[] = {"Controls", "Steuerung", "Commandes", "Controles", "Comandi"};
    const char* french[] = {"French", "Französisch", "Français", "Francés", "Francese"};
    const char* back[] = {"Back", "Zurück", "Retour", "Volver", "Indietro"};
    const char* slot[] = {"Slot 99", "Platz 99", "Emplacement 99", "Ranura 99", "Slot 99"};
    State s = opened();
    s.region = 2;
    s.set.language = 2;
    char before[512], after[512];
    format(s.set, before, sizeof before);
    for (int language : {-1, 0, 1, 2, 3, 4, 5}) {
      s.ui.language = language;
      const int i = language < 0 || language > 4 ? 0 : language;
      s.sel = kSettings;
      EXPECT(!strcmp(row_label(s, kSettings), settings[i]));
      EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kSettingsPage);
      EXPECT(!strcmp(row_label(s, kScreenshot), screenshot[i]));
      EXPECT(!strcmp(row_label(s, kControls), controls[i]));
      EXPECT(!strcmp(row_label(s, kSettingsBack), back[i]));
      View v;
      char line[96];
      EXPECT(value(s, v, kLanguage, line, sizeof line) && !strcmp(line, french[i]));
      press(s, kKeyDown, kControls);
      EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kControlsPage);
      EXPECT(!strcmp(row_label(s, kControlsBack), back[i]));
      press(s, kKeyBack, 2);
      EXPECT(s.page == kList && s.sel == kSettings);
      s.sel = kQuitGame;
      EXPECT(press(s, kKeyAccept) == kRedraw && s.page == kConfirmQuit && !s.proceed);
      confirmation_title(s, line, sizeof line);
      EXPECT(!strcmp(line, quit[i]));
      EXPECT(press(s, kKeyBack) == kRedraw && s.page == kList);
      s.sel = kSaveQuit;
      s.slot = 99;
      EXPECT(check_slot(s, true) == kRedraw && !s.proceed);
      confirmation_title(s, line, sizeof line);
      EXPECT(strstr(line, "99") == nullptr && (i == 0) == bool(strstr(line, "Overwrite")));
      if (i == 1) EXPECT(!strcmp(line, "Schnellspeicher überschreiben und beenden?"));
      EXPECT(press(s, kKeyBack) == kRedraw && s.slot == 99);
      s.sel = kLoadState;
      EXPECT(check_slot(s, false) == kRedraw && strstr(s.message, slot[i]));
      EXPECT(check_slot(s, true) == kRedraw);
      confirmation_title(s, line, sizeof line);
      EXPECT(strstr(line, "99") != nullptr);
      press(s, kKeyBack);
      format(s.set, after, sizeof after);
      EXPECT(!strcmp(before, after));
    }
    // Measure one UTF-8 letter with the corresponding Latin-1 glyph, not two bytes.
    for (bool bold : {false, true}) {
      EXPECT(launcher::geist_width("ü", 56, bold) == launcher::geist_width("u", 56, bold));
      EXPECT(launcher::geist_width("é", 56, bold) == launcher::geist_width("e", 56, bold));
    }
  }
  for (const auto& [w, h] : bottom_sizes) {
    // Guard both ends of the pixel buffer, including the first and last text rows.
    constexpr uint32_t guard = 0x13572468;
    std::vector<uint32_t> px(size_t(w) * (h + 2), guard);
    const Canvas c{px.data() + w, w, h};
    State s = opened();
    View v;
    snprintf(v.clock, sizeof v.clock, "12:41");
    v.battery = 100;
    for (bool& occupied : v.occupied) occupied = true;
    s.slot = 99;
    for (int ui = 0; ui < 5; ++ui) {
      s.ui.language = ui;
      const char* date = ui == 0 ? "2026-12-24 23:58" : ui == 1 ? "24.12.2026 23:58" : "24/12/2026 23:58";
      snprintf(v.date, sizeof v.date, "%s", date);
      snprintf(v.quick_date, sizeof v.quick_date, "%s", date);
      s.page = kList;
      for (int i = 0; i < kItems; ++i)
        check_choice(s, v, c, i, i == kSaveState || i == kLoadState);
      s.page = kSettingsPage;
      for (int region = -1; region <= 2; ++region)
        for (int lang = 0; lang <= kLanguageMax; ++lang) {
          s.region = region, s.set.language = lang;
          check_choice(s, v, c, kLanguage, region > 0);
          s.set.language = 0, v.language_auto = lang;
          check_choice(s, v, c, kLanguage, region > 0);
        }
      for (int i = 0; i < kSettingItems; ++i)
        check_choice(s, v, c, i, i == kFps60 || i == kCounter || i == kLanguage);
      s.page = kControlsPage;
      for (bool boots : {false, true})
        for (int t = 0; t < kTriggers; ++t) {
          s.boots_available = boots;
          for (auto& trigger : s.set.trigger) trigger = t;
          for (int i = 0; i < kControlItems; ++i)
            check_choice(s, v, c, i, i != kControlsBack);
        }
    }
    s.ui.language = 0;

    const int footer = h - row_of(c);
    s.page = kList;
    for (int i = 0; i < kItems; ++i)
      EXPECT(group(s, i) == (i < 3 ? 0 : i < 4 ? 1 : 2));
    s.sel = kSettings, s.control = kR2;
    for (Page page : {kControlsPage, kList, kSettingsPage}) {
      s.page = page;
      paint_bottom(s, v, c);
      // Geist also paints XRGB launcher panels. Its coverage must preserve
      // the alpha of the menu or the game will show through the letters.
      EXPECT(std::all_of(c.px, c.px + w * h, [](uint32_t p) { return (p >> 24) == 255; }));
      int bottom = 0;
      for (int i = 0; i < rows(s); ++i) {
        const auto row = list_rect(s, c, i);
        EXPECT(row.h > 0 && row.y >= bottom && row.y + row.h <= footer);
        EXPECT(row.w > 0 && row.x >= 0 && row.x + row.w <= w);
        bottom = row.y + row.h;
        const bool selected = i == (page == kList ? s.sel : page == kSettingsPage ? s.setting : s.control);
        EXPECT((c.px[(row.y + row.h / 2) * w] == kChosen) == selected);
        if (selected) {
          const Canvas band{c.px + row.y * w, w, row.h};
          EXPECT(count(band, kChosen) > w * row.h / 2 && count(band, kAccent) > 0);
        }
      }
      EXPECT(count(c, kDanger) == 0);
    }
    // Changing the frame rate updates only the value. The key guide stays the same.
    const std::vector<uint32_t> keys(c.px + footer * w, c.px + h * w);
    EXPECT(press(s, kKeyLeft) == kSetting);
    paint_bottom(s, v, c);
    EXPECT(std::equal(keys.begin(), keys.end(), c.px + footer * w));

    // The top has status and messages, with no explanation for the selected item.
    paint_top(s, v, c);
    EXPECT(c.px[0] == kBar && c.px[(h - 1) * w] == kDim && (kDim >> 24) < 130);
    EXPECT(c.px[units(c, 56) * w] == kDim);
    std::vector<uint32_t> previous(c.px, c.px + w * h);
    s.setting = kLanguage;
    paint_top(s, v, c);
    EXPECT(std::equal(previous.begin(), previous.end(), c.px));
    // A subpage changes the path only. The clock and battery remain in place.
    for (const auto page : {kControlsPage, kInfoPage}) {
      s.page = page;
      paint_top(s, v, c);
      EXPECT(!std::equal(previous.begin(), previous.end(), c.px));
      for (int y = 0; y < units(c, 56); ++y)
        EXPECT(std::equal(previous.begin() + y * w + w * 2 / 3, previous.begin() + (y + 1) * w,
                          c.px + y * w + w * 2 / 3));
      EXPECT(std::equal(previous.begin() + units(c, 56) * w, previous.end(), c.px + units(c, 56) * w));
    }
    s.page = kSettingsPage;
    say(s, "Slot 2 is empty.");
    paint_top(s, v, c);
    EXPECT(c.px[(h / 2) * w + w / 2] == kDim && c.px[(h - 1) * w] == kBar);
    paint_toast("Saved: slot2", c);
    EXPECT(c.px[0] == 0 && c.px[(h / 2) * w + w / 2] == 0 && c.px[(h - 1) * w] == kBar);

    // The last part of a long path must still appear above the button guide.
    s.message[0] = '\0';
    s.page = kInfoPage;
    for (auto& line : v.info) snprintf(line, sizeof line, "%040d", 1);
    paint_bottom(s, v, c);
    std::copy_n(c.px, w * h, previous.begin());
    v.info[kInfoLines - 1][0] = '\0';
    paint_bottom(s, v, c);
    EXPECT(!std::equal(previous.begin(), previous.begin() + footer * w, c.px));
    EXPECT(std::equal(previous.begin() + footer * w, previous.end(), c.px + footer * w));
    s.sel = kSaveState;
    s.page = kSlotGrid;
    for (int i = 0; i <= kSlots; ++i) {
      const auto cell = grid_cell(c, i);
      EXPECT(cell.w > 0 && cell.h > 0 && cell.x >= 0 && cell.y >= 0);
      EXPECT(cell.x + cell.w <= w && cell.y + cell.h <= footer);
    }
    const auto cell = grid_cell(c, s.slot);
    v.occupied[1] = false;
    for (int mib : {-1, 0, 1023, 3481, 1024 * 1024}) {
      v.free_mib = mib;
      paint_bottom(s, v, c);
      EXPECT(c.px[cell.y * w + cell.x] == kAccent);
      for (int y = 0; y < row_of(c); ++y)
        EXPECT(c.px[y * w] == kPanel && c.px[y * w + w - 1] == kPanel);
    }
    v.recent_slot = 2;
    paint_bottom(s, v, c);
    const auto last = grid_cell(c, 2);
    EXPECT(c.px[(last.y + last.h - 2 * std::max(1, units(c, 3))) * w + last.x + last.w / 2] == kAccent);
    const auto quick = grid_cell(c, 0);
    EXPECT(c.px[quick.y * w + quick.x] == kAccent);
    for (int i : {1, 2, 99}) {
      const auto r = grid_cell(c, i);
      const int inset = units(c, 12);
      const auto dot = c.px[(r.y + inset) * w + r.x + r.w - inset];
      if (i == 1) EXPECT(dot == kEmptySlot);
      if (i == 2) EXPECT(dot == kAccent);
      if (i == 99) EXPECT(dot != kAccent && dot != kBar);
    }
    s.page = kConfirmState;
    const auto cancel = confirm_button(c, 0), ok = confirm_button(c, 1);
    EXPECT(cancel.x >= 0 && cancel.x + cancel.w < ok.x && ok.x + ok.w <= w);
    for (int item : {kSaveState, kLoadState, kSaveQuit, kLauncher, kQuitGame}) {
      s.sel = item;
      s.page = item == kQuitGame ? kConfirmQuit : item == kLauncher ? kConfirmLauncher : kConfirmState;
      s.proceed = false;
      paint_bottom(s, v, c);
      EXPECT(c.px[cancel.y * w + cancel.x] == kAccent && c.px[ok.y * w + ok.x] == kLine);
      EXPECT(count(c, kDanger) == 0);
      s.proceed = true;
      paint_bottom(s, v, c);
      EXPECT(c.px[cancel.y * w + cancel.x] == kLine && c.px[ok.y * w + ok.x] == kDanger);
    }
    EXPECT(std::count(px.begin(), px.end(), guard) == 2 * w);
  }
  {  // the finger: the row under it is chosen while it is down, lifting it does what the row does
    State s = opened();
    View v;
    for (bool& occupied : v.occupied) occupied = true;
    snprintf(v.date, sizeof v.date, "2026-12-14 12:31");
    for (const auto& [w, h] : bottom_sizes) {
      const Canvas c{nullptr, w, h};
      s = opened();
      s.region = 1;
      auto row_y = [&](int item) {
        const Rect row = list_rect(s, c, item);
        return row.y + row.h / 2;
      };
      auto tap = [&](int x, int y) {
        touch(s, v, kFingerDown, x, y, c);
        return touch(s, v, kFingerUp, 0, 0, c);  // Android gives no point with the lift
      };
      const int label_x = w / 6;
      auto right = [&](int item) {
        const Rect value = choice_for(s, v, c, item).bounds;
        return value.x + value.w * 3 / 4;
      };
      auto lift = [&] { return touch(s, v, kFingerUp, 0, 0, c); };
      // Android can interrupt a confirmation. Neither a stale move nor a lift may revive it.
      for (int parent : {kSaveState, kLoadState, kQuitGame, kSettings}) {
        s = opened();
        s.sel = parent;
        if (parent == kSettings) press(s, kKeyAccept);
        const int item = selected_row(s);
        const int x = parent == kSettings ? right(item) : label_x;
        EXPECT(touch(s, v, kFingerDown, x, row_y(item), c) == kNone);
        EXPECT(touch(s, v, kFingerCancel, 0, 0, c) == kNone);
        EXPECT(!s.finger && s.finger_row == -1);
        EXPECT(touch(s, v, kFingerMove, x, row_y(kResume), c) == kNone);
        EXPECT(lift() == kNone && s.sel == parent && selected_row(s) == item && s.set.fps60 == -1 && s.slot == 1);
        const Action expected = state_row(s) ? kCheckSlot :
                                parent == kQuitGame ? kRedraw : kSetting;
        EXPECT(tap(x, row_y(item)) == expected);
      }
      // A button takes over until the next finger down, even if it returns to the same target.
      s = opened();
      s.region = 1;
      EXPECT(touch(s, v, kFingerDown, label_x, row_y(kResume), c) == kNone);
      EXPECT(key(s, kKeyDown) == kRedraw && s.sel == kSaveState);
      EXPECT(lift() == kNone);
      for (int item : {kSaveState, kLoadState}) {
        s.sel = item;
        EXPECT(touch(s, v, kFingerDown, label_x, row_y(item), c) == kNone);
        EXPECT(key(s, kKeyRight) == kRedraw && s.slot == 2);
        EXPECT(lift() == kNone);
        EXPECT(touch(s, v, kFingerDown, right(item), row_y(item), c) == kNone);
        EXPECT(key(s, kKeyLeft) == kRedraw && s.slot == 1);
        EXPECT(lift() == kNone && s.slot == 1);
        EXPECT(touch(s, v, kFingerDown, label_x, row_y(item), c) == kNone);
        EXPECT(key(s, kKeyDown) == kRedraw);
        EXPECT(touch(s, v, kFingerMove, label_x, row_y(item), c) == kNone);
        EXPECT(key(s, kKeyUp) == kRedraw && s.sel == item);
        EXPECT(lift() == kNone);
      }
      EXPECT(tap(label_x, row_y(kSettings)) == kRedraw && s.page == kSettingsPage);
      EXPECT(touch(s, v, kFingerDown, label_x, row_y(kInfo), c) == kRedraw);
      EXPECT(key(s, kKeyAccept) == kRedraw && s.page == kInfoPage);
      EXPECT(lift() == kNone && s.page == kInfoPage);
      EXPECT(key(s, kKeyBack) == kRedraw && s.page == kSettingsPage && s.setting == kInfo);
      EXPECT(tap(label_x, row_y(kControls)) == kRedraw && s.page == kControlsPage);
      EXPECT(touch(s, v, kFingerDown, label_x, row_y(kL2), c) == kNone);
      EXPECT(key(s, kKeyDown) == kRedraw && s.control == kR2);
      EXPECT(lift() == kNone);
      EXPECT(touch(s, v, kFingerDown, label_x, row_y(kR2), c) == kNone);
      EXPECT(key(s, kKeyBack) == kRedraw && s.page == kSettingsPage);
      EXPECT(lift() == kNone && s.page == kSettingsPage && s.setting == kControls);
      EXPECT(key(s, kKeyBack) == kRedraw && s.page == kList && s.sel == kSettings);
      EXPECT(tap(label_x, row_y(kResume)) == kClose);
      EXPECT(tap(label_x, row_y(kSettings)) == kRedraw && s.page == kSettingsPage);
      EXPECT(s.setting == kFps60 && s.set.fps60 == -1);
      EXPECT(tap(label_x, row_y(kScreenshot)) == kShot && s.setting == kScreenshot);
      EXPECT(tap(label_x, list_rect(s, c, kSettingsBack).y - 1) == kNone);
      // A value: its right half one on, its left half one back, its label what A does.
      EXPECT(tap(right(kLanguage), row_y(kLanguage)) == kSetting && s.set.language == 1);
      const Rect language = choice_for(s, v, c, kLanguage).bounds;
      EXPECT(tap(language.x + language.w / 4, row_y(kLanguage)) == kSetting && s.set.language == 0);
      EXPECT(tap(label_x, row_y(kLanguage)) == kSetting && s.set.language == 1);
      EXPECT(tap(label_x, row_y(kFps60)) == kSetting && s.set.fps60 == 0);
      EXPECT(tap(label_x, row_y(kCounter)) == kSetting && s.set.counter == 1);
      EXPECT(s.sel == kSettings && s.setting == kCounter && s.slot == 1 && s.set.language == 1);
      EXPECT(tap(label_x, row_y(kSettingsBack)) == kRedraw && s.page == kList && s.sel == kSettings);
      // Load: the first tap only chooses it, its value turns the slot, the second tap checks the slot.
      EXPECT(tap(label_x, row_y(kLoadState)) == kNone && s.sel == kLoadState);
      EXPECT(tap(right(kLoadState), row_y(kLoadState)) == kRedraw && s.slot == 2);
      EXPECT(tap(label_x, row_y(kLoadState)) == kCheckSlot);
      EXPECT(tap(label_x, row_y(kSaveState)) == kNone && tap(label_x, row_y(kSaveState)) == kCheckSlot);
      EXPECT(tap(label_x, c.h - 2) == kRedraw && s.page == kSlotGrid);
      const Rect cell = grid_cell(c, 99);
      EXPECT(tap(cell.x + 2, cell.y + 2) == kRedraw && s.slot == 99 && s.page == kList);
      const int save_y = row_y(kSaveState);
      EXPECT(tap(label_x, save_y) == kCheckSlot && check_slot(s, true) == kRedraw);
      EXPECT(!list_rect(s, c, kSaveState).h);
      EXPECT(tap(label_x, save_y) == kNone && s.page == kConfirmState);
      const Rect yes = confirm_button(c, 1), no = confirm_button(c, 0);
      touch(s, v, kFingerDown, no.x + 1, no.y + 1, c);
      touch(s, v, kFingerMove, yes.x + 1, yes.y + 1, c);
      EXPECT(lift() == kNone && s.page == kConfirmState);
      touch(s, v, kFingerDown, yes.x + 1, yes.y + 1, c);
      touch(s, v, kFingerCancel, 0, 0, c);
      EXPECT(lift() == kNone && s.page == kConfirmState);
      EXPECT(tap(no.x + 2, no.y + 2) == kRedraw && s.page == kList);
      EXPECT(check_slot(s, true) == kRedraw && tap(yes.x + 1, yes.y + 1) == kSave);
      EXPECT(tap(label_x, row_y(kLauncher)) == kRedraw && s.page == kConfirmLauncher);
      EXPECT(tap(no.x + 2, no.y + 2) == kRedraw && s.page == kList);
      EXPECT(tap(label_x, row_y(kLauncher)) == kRedraw && tap(yes.x + 1, yes.y + 1) == kReturn);
      EXPECT(tap(label_x, row_y(kSaveQuit)) == kCheckSlot && check_slot(s, true) == kRedraw);
      EXPECT(tap(no.x + 2, no.y + 2) == kRedraw && s.slot == 99);
      s.sel = kSaveState;
      // A slide: the row under the finger is the chosen one, and coming back is no second tap.
      EXPECT(touch(s, v, kFingerDown, label_x, row_y(kSaveState), c) == kNone);
      EXPECT(touch(s, v, kFingerMove, label_x, row_y(kLoadState), c) == kRedraw && s.sel == kLoadState);
      EXPECT(touch(s, v, kFingerMove, label_x, row_y(kSaveState), c) == kRedraw && s.sel == kSaveState);
      EXPECT(touch(s, v, kFingerUp, 0, 0, c) == kNone);
      EXPECT(tap(label_x, row_y(kQuitGame)) == kRedraw && s.page == kConfirmQuit && !s.proceed);
      EXPECT(tap(label_x, row_y(kSaveState)) == kNone && s.page == kConfirmQuit);
      EXPECT(tap(no.x + 2, no.y + 2) == kRedraw && s.page == kList);
      EXPECT(tap(label_x, row_y(kQuitGame)) == kRedraw && tap(yes.x + 1, yes.y + 1) == kQuit);
      // The key guide and a point off the screen are outside the list.
      const int sel = s.sel;
      EXPECT(tap(label_x, c.h - 2) == kNone && tap(-1000, -1000) == kNone && s.sel == sel);
      for (int item : {kSettings, kSaveQuit}) {
        const auto row = list_rect(s, c, item);
        EXPECT(tap(label_x, row.y - 1) == kNone && s.sel == sel);
      }
      EXPECT(touch(s, v, kFingerMove, label_x, row_y(kResume), c) == kNone && s.sel == sel);
      EXPECT(touch(s, v, kFingerUp, label_x, row_y(kResume), c) == kNone);
      // The other pages.
      EXPECT(tap(label_x, row_y(kSettings)) == kRedraw && s.page == kSettingsPage);
      EXPECT(tap(label_x, row_y(kInfo)) == kRedraw && s.page == kInfoPage);
      EXPECT(tap(label_x, 10) == kRedraw && s.page == kSettingsPage && s.setting == kInfo);
      EXPECT(tap(w - units(c, 58), row_y(kControls)) == kRedraw && s.page == kControlsPage);
      EXPECT(tap(right(kR3), row_y(kR3)) == kSetting && s.control == kR3 && s.set.trigger[kR3] == kTriggerIron);
      EXPECT(tap(right(kPadUp), row_y(kPadUp)) == kSetting && s.set.trigger[kPadUp] == kTriggerQuickSave);
      s.boots_available = false;
      EXPECT(tap(right(kPadLeft), row_y(kPadLeft)) == kSetting && s.set.trigger[kPadLeft] == kTriggerOff);
      EXPECT(tap(right(kPadLeft), row_y(kPadLeft)) == kSetting && s.set.trigger[kPadLeft] == kTriggerSlot1);
      EXPECT(tap(right(kDeadZone), row_y(kDeadZone)) == kSetting && s.control == kDeadZone && s.set.dead_zone == 15);
      EXPECT(tap(label_x, row_y(kControlsBack)) == kRedraw && s.page == kSettingsPage && s.setting == kControls);
      EXPECT(tap(label_x, row_y(kSettingsBack)) == kRedraw && s.page == kList && s.sel == kSettings);
    }
  }
  {  // a slot's picture: made of a surface's part, kept, read back, shown in the middle of the top
    const int sw = 1024, sh = 768;  // the RG DS Plus's top, its picture 1024x614 with bars
    std::vector<uint8_t> surface(size_t(sw) * sh * 4, 0);
    for (int y = 77; y < 77 + 614; ++y)  // bottom-up readback: the upper half red, the lower one blue
      for (int x = 0; x < sw; ++x) {
        uint8_t* p = &surface[(size_t(y) * sw + x) * 4];
        p[0] = y >= 77 + 307 ? 200 : 0, p[2] = y >= 77 + 307 ? 0 : 200, p[3] = 255;
      }
    state_picture::Picture a, b;
    state_picture::make(surface.data(), sw, 0, 77, sw, 614, &a);
    EXPECT(a.w == 480 && a.h == 287 && a.rgb.size() == 480u * 287 * 3);
    EXPECT(a.rgb[0] == 200 && a.rgb[2] == 0 && a.rgb[a.rgb.size() - 3] == 0 && a.rgb.back() == 200);
    char path[600];
    snprintf(path, sizeof path, "%s/%s", argv[1], state_picture::kFile);
    EXPECT(state_picture::write(path, a) && state_picture::read(path, &b));
    EXPECT(b.w == a.w && b.h == a.h && b.rgb == a.rgb);
    EXPECT(truncate(path, 5000) == 0 && !state_picture::read(path, &b) && b.empty());
    snprintf(path, sizeof path, "%s/none.ppm", argv[1]);
    EXPECT(!state_picture::read(path, &b) && b.empty() && !state_picture::write(path, b));
    state_picture::make(nullptr, 0, 0, 0, 0, 0, &b);
    EXPECT(b.empty());
    for (const auto& size : {std::pair<int, int>{1024, 768}, {640, 480}, {1200, 720}}) {
      const int w = size.first, h = size.second;
      std::vector<uint32_t> px(size_t(w) * h);
      const Canvas c{px.data(), w, h};
      State s = opened();
      View v;
      v.occupied[1] = true;
      snprintf(v.date, sizeof v.date, "2026-12-19 12:31");
      v.picture = &a;
      s.sel = kLoadState;
      paint_top(s, v, c);
      const uint32_t red = rgba(200, 0, 0), blue = rgba(0, 0, 200);
      EXPECT(px[size_t(h / 2 - 20) * w + w / 2] == red && px[size_t(h / 2 + 20) * w + w / 2] == blue);
      EXPECT(px[size_t(h / 2 - 20) * w + w * 3 / 10 + 2] == red && px[size_t(h / 2 - 20) * w + w * 7 / 10 - 3] == red);
      EXPECT(px[size_t(h / 2) * w + w / 4] == kDim && px[size_t(h / 2) * w + w * 3 / 4] == kDim);
      EXPECT(count(c, kText) > 0);
      v.picture = nullptr;  // a slot of before, then an empty one
      paint_top(s, v, c);
      EXPECT(count(c, red) == 0 && count(c, kPanel) > 0 && count(c, kHint) > 0);
      v.occupied[1] = false;
      paint_top(s, v, c);
      EXPECT(count(c, kPanel) > 0);
      s.sel = kResume;  // any other entry: the game's picture alone
      paint_top(s, v, c);
      EXPECT(count(c, kPanel) == 0 && px[size_t(h / 2) * w + w / 2] == kDim);
    }
  }
  {  // the PNG: the checksums' published values, then a file read back block by block
    const auto* digits = reinterpret_cast<const uint8_t*>("123456789");
    EXPECT(png_store::crc32(0, nullptr, 0) == 0);
    for (size_t split = 0; split <= 9; ++split) {
      uint32_t first = png_store::crc32(0, digits, split);
      EXPECT(png_store::crc32(first, nullptr, 0) == first);
      EXPECT(png_store::crc32(first, digits + split, 9 - split) == 0xCBF43926u);
    }
    EXPECT(png_store::adler32(1, reinterpret_cast<const uint8_t*>("Wikipedia"), 9) == 0x11E60398u);
    char dir[600], path[620];
    snprintf(dir, sizeof dir, "%s/png-XXXXXX", argv[1]);
    if (!mkdtemp(dir)) return 1;
    snprintf(path, sizeof path, "%s/shot.png", dir);
    const auto mask = umask(0027);
    check_png(path, 300, 41, 300, 59);
    struct stat st;
    EXPECT(stat(path, &st) == 0 && (st.st_mode & 0777) == 0640);
    EXPECT(chmod(path, 0600) == 0);
    check_png(path, 9, 3, 6, 5);        // odd gap, extra black column on the right
    EXPECT(stat(path, &st) == 0 && (st.st_mode & 0777) == 0600);
    umask(mask);
    check_png(path, 3, 7, 11, 2);       // narrower top
    check_png(path, 10922, 1, 1, 1);    // 65534 filtered bytes
    check_png(path, 28, 380, 17, 391);  // 85 * 771 = 65535 filtered bytes
    check_png(path, 28, 771, 28, 771);  // exactly two blocks, split between panels
    check_png(path, 21, 512, 21, 512);  // 65536 bytes, final block of one byte
    check_png(path, 21847, 1, 1, 1);    // a scanline longer than a block
    check_png(path, 1024, 1, 1024, 1);
    check_png(path, 1024, 768, 1024, 768);

    const uint8_t px[4] = {};
    const png_store::Panel one{px, 1, 1};
    EXPECT(!png_store::write(path, {nullptr, 1, 1}, one));
    EXPECT(!png_store::write(path, one, {px, 0, 1}));
    EXPECT(!png_store::write(path, {px, 1, -1}, one));
    EXPECT(!png_store::write(path, {px, INT_MAX, INT_MAX}, {px, 1, INT_MAX}));
    EXPECT(!png_store::write(path, {px, 1, 536870909}, one));  // fits without the block headers
    EXPECT(unlink(path) == 0 && mkdir(path, 0700) == 0);
    EXPECT(!png_store::write(path, one, one) && rmdir(path) == 0);  // directory instead of file

    // A buffered error at close keeps the old file. A short write leaves no new file.
    check_png(path, 1, 1, 1, 1);
    const auto saved = read_file(path);
    std::vector<uint8_t> pixels(256 * 128 * 4);
    const png_store::Panel large{pixels.data(), 256, 128};
    struct rlimit before = {};
    EXPECT(getrlimit(RLIMIT_FSIZE, &before) == 0);
    auto small = before;
    small.rlim_cur = 32;
    const auto handler = signal(SIGXFSZ, SIG_IGN);
    EXPECT(setrlimit(RLIMIT_FSIZE, &small) == 0);
    const bool closed = png_store::write(path, one, one);
    const bool intact = read_file(path) == saved;
    const bool removed = unlink(path) == 0;
    const bool written = png_store::write(path, large, large);
    EXPECT(setrlimit(RLIMIT_FSIZE, &before) == 0);
    signal(SIGXFSZ, handler);
    EXPECT(!closed && intact && removed && !written);
    EXPECT(rmdir(dir) == 0);  // no partial screenshot or leftover temporary files
  }
  if (failures != 0) return 1;
  printf("PASS menu\n");
  return 0;
}
