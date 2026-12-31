// Host stand-ins for the native windows, Vulkan compositor and replay session.
#include "app_core.h"
#include "app_log.h"
#include "game.h"
#include "vulkan_window.h"
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <sched.h>
#include <spawn.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <android/native_window_jni.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "fake.h"
#include "profile.h"
struct ANativeWindow {
  int refs = 0;
};
struct Session {
  uint32_t frames = 0;
  uint32_t first = 0;  // item 131: the frame a session from a state started at
  // Item 158 (replay.h): session_leave_out_draws() was called; the draw stops this session has
  // left out, the first line of each kind (fake::draw_stop_at's, the test hook's); the hook's
  // frame (0: none) and whether its draw has come.
  bool leave = false;
  uint32_t left_out = 0, kinds = 0;
  char kind[8][160] = {};
  uint32_t force = 0;
  bool forced = false;
};

namespace {

std::mutex g_display_mu;
std::set<ANativeWindow*> g_live_windows;
std::set<void*> g_live_surfaces;
std::atomic<int> g_misuse{0}, g_start_ms{0}, g_lost{0};
std::atomic<bool> g_missing{false};
std::atomic<int> g_windows{0}, g_swapchains{0}, g_devices{0}, g_sessions{0}, g_frames{0};
std::atomic<bool> g_session_fails{false};
// Item 131: session_save() fails (fake::renderer_save_fails), and the files it wrote; the line
// session_line() gives after a failed save or open.
std::atomic<bool> g_save_fails{false};
std::atomic<int> g_renderer_saves{0};
std::atomic<int> g_swap_ms{0}, g_swaps{0};
// Round 111: frames replayed at the last swap, and the most replayed between two swaps that
// followed different frames (the frames one present stands for).
std::atomic<int> g_frames_at_swap{0}, g_most_between{0}, g_frame_ms{0}, g_stop_at{-1};
// Item 158 (fake::draw_stop_at): frames whose draw stops, each with its kind; frame -1: free.
struct DrawStop {
  std::atomic<int> frame{-1}, kind{0};
};
DrawStop g_draw_stops[8];
// Falsify round 149: the size android_begin gives every window surface (fake::surface_size).
std::atomic<int> g_surface_w{640}, g_surface_h{480};
// Round 115: which replayed frames a swap followed (by session_frame() calls at the swap).
constexpr int kShownFrames = 4096;
// Round 115: every how many frames the screens change (session_screen_changes), from the first.
std::atomic<int> g_change_every{1};
std::atomic<int> g_pause_from{0}, g_pause_len{0};  // round 151 (fake::screen_pause)
std::atomic<int> g_bottom_every{1};  // fake::bottom_change_every
std::atomic<bool> g_shown[kShownFrames];
// Round 130: a display for Vulkan presentation timestamps (fake::frame_timestamps): it refreshes
// every kRefresh ns of CLOCK_MONOTONIC from 0, and shows a swapped frame at the first refresh after
// its swap. Per surface (under g_display_mu): whether collection is on, and per frame id (from 1)
// the refresh it is shown at.
constexpr int64_t kRefresh = 16666667;
std::atomic<int> g_frame_timestamps{0};
// Round 148 (fake::display_hold): until this CLOCK_MONOTONIC time no swapped frame is shown.
std::atomic<int64_t> g_hold_until{0};
// Falsify round 148 (fake::display_hold_screen): the Java surface whose windows the hold is for;
// null: every surface.
std::atomic<const void*> g_hold_surface{nullptr};
// Falsify round 148: the Java surface each window was made from (under g_display_mu).
std::map<const void*, const void*> g_window_surface;
// Falsify round 148 (fake::nice_default): what getpriority reads for a thread nobody set.
std::atomic<int> g_nice_default{0};
struct FakeTimes {
  bool on = false;
  std::vector<int64_t> shown;  // [id - 1]
  std::vector<int64_t> done;   // ROADMAP item 109 (fake::render_done): completion, [id - 1]
  std::vector<int64_t> composed;  // ROADMAP item 109 (fake::compositor): latch, [id - 1]
  int64_t requested = 0;       // round 130: present_at for the next swap
  int given = 0;               // ROADMAP item 111 (a): the frames swapped with a presentation time
};
// Round 130 (fake::present_queue): presentation time and the compositor's timing. A
// composition starts kLatency before each refresh; a swapped frame is shown at the first refresh
// whose composition starts at or after the swap and that is at or after its presentation time.
// Every presentation time given, in order (g_requested, under g_display_mu).
constexpr int64_t kLatency = 8000000;
std::atomic<int> g_present_queue{0};
std::atomic<int> g_names_asked{0};  // ROADMAP item 111 (a): fake::timestamp_names_asked
std::vector<int64_t> g_requested;
std::vector<int64_t> g_leads;  // each swap's presentation time less the swap's time (under g_display_mu)
// ROADMAP item 109 (fake::render_done): each frame's rendering completes this many ms after its
// swap; -1: render completion not supported.
std::atomic<int> g_render_done{-1};
std::atomic<int> g_first_top_w{0}, g_top_textures{0};  // fake::first_top_width
// ROADMAP item 109 (fake::compositor): the compositor's times; 0: not supported.
std::atomic<int> g_compositor{0};
std::map<void*, FakeTimes> g_times;
int64_t mono_ns() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
// Round 148 (fake setpriority, getpriority): nice values per thread or process, and every call.
std::mutex g_nice_mu;
std::map<int, int> g_nice;
std::vector<std::pair<int, int>> g_nice_calls;
const char* g_session_why = "pica: fake session";
std::atomic<int> g_counter_rects{0};
std::vector<std::vector<int>> g_draws;
std::vector<uint32_t> g_top_toast;
}  // namespace

namespace fake {
void missing_panel(bool on) { g_missing = on; }
void lose_swapchains(int n) { g_lost = n; }
void startup_ms(int ms) { g_start_ms = ms; }
int counter_rects() { return g_counter_rects; }
bool top_toast_is(const uint32_t* pixels, size_t count) {
  std::lock_guard lock(g_display_mu);
  return g_top_toast.size() == count && !memcmp(g_top_toast.data(), pixels, count * sizeof(*pixels));
}
int display_misuse() { return g_misuse; }
int timestamp_names_asked() { return g_names_asked; }
int windows_live() { return g_windows.load(); }
int swapchains_live() { return g_swapchains.load(); }
int devices_live() { return g_devices.load(); }
int sessions_live() { return g_sessions.load(); }
static std::atomic<uint8_t> red_channel{40};
void screen_red(uint8_t red) { red_channel.store(red); }
int frames_replayed() { return g_frames.load(); }
void session_fails(bool fails) { g_session_fails.store(fails); }
void renderer_save_fails(bool fails) { g_save_fails.store(fails); }
int renderer_saves() { return g_renderer_saves.load(); }
void swap_ms(int ms) { g_swap_ms.store(ms); }
int swaps() { return g_swaps.load(); }
int frames_at_last_swap() { return g_frames_at_swap.load(); }
void frame_ms(int ms) { g_frame_ms.store(ms); }
void surface_size(int w, int h) { g_surface_w.store(w), g_surface_h.store(h); }
int most_frames_per_present() { return g_most_between.load(); }
bool frame_shown(int n) { return n >= 0 && n < kShownFrames && g_shown[n].load(); }
void screen_change_every(int n) { g_change_every.store(n); }
void bottom_change_every(int m) { g_bottom_every.store(m); }
void screen_pause(int from, int len) { g_pause_from.store(from), g_pause_len.store(len); }
void stop_at_frame(int n) { g_stop_at.store(n); }
void draw_stop_at(int n, int kind) {
  for (auto& d : g_draw_stops)
    if (d.frame.load() < 0) {
      d.kind.store(kind);
      d.frame.store(n);
      return;
    }
}
void draw_stops_clear() {
  for (auto& d : g_draw_stops) d.frame.store(-1);
}
void frame_timestamps(int mode) { g_frame_timestamps.store(mode); }
void display_hold(int ms) {
  g_hold_surface.store(nullptr);
  g_hold_until.store(mono_ns() + int64_t(ms) * 1000000);
}
void display_hold_screen(const void* surface, int ms) {
  g_hold_surface.store(surface);
  g_hold_until.store(mono_ns() + int64_t(ms) * 1000000);
}
void nice_default(int value) { g_nice_default.store(value); }
void present_queue(int mode) { g_present_queue.store(mode); }
void render_done(int ms) { g_render_done.store(ms); }
void first_top_width(int w) { g_first_top_w.store(w), g_top_textures.store(0); }
void compositor(int mode) { g_compositor.store(mode); }
int presentation_times(int64_t* out, int max) {
  std::lock_guard<std::mutex> l(g_display_mu);
  const int n = int(g_requested.size());
  for (int i = 0; i < n && i < max; ++i) out[i] = g_requested[i];
  return n;
}
int queue_leads_below(int64_t ns) {
  std::lock_guard<std::mutex> l(g_display_mu);
  int n = 0;
  for (const int64_t lead : g_leads) n += lead < ns;
  return n;
}
// Round 148: the nice values app.cpp set (fake setpriority below), in order.
int nice_calls(int* who, int* value, int max) {
  std::lock_guard<std::mutex> l(g_nice_mu);
  const int n = int(g_nice_calls.size());
  for (int i = 0; i < n && i < max; ++i) who[i] = g_nice_calls[i].first, value[i] = g_nice_calls[i].second;
  return n;
}
}  // namespace fake

// Round 148: the scheduling calls app.cpp makes (wake_nice), stood in for: the host user may not
// lower a nice value (RLIMIT_NICE 0), and the test must not change its own. Each thread or process
// starts at 0; a set one reads back as set.
extern "C" int setpriority(__priority_which_t which, id_t who, int prio) {
  std::lock_guard<std::mutex> l(g_nice_mu);
  if (which != PRIO_PROCESS) {
    errno = EINVAL;
    return -1;
  }
  g_nice[int(who)] = prio;
  g_nice_calls.emplace_back(int(who), prio);
  return 0;
}
// Round 155: the affinity calls app.cpp makes (run_cores), stood in for like the nice values:
// the host's cores are not the RG DS's 4. Each thread or process may run on cores 0-3 until set;
// pid 0 is the calling thread. affinity_calls() returns them as (thread or process, mask bits).
std::mutex g_aff_mu;
std::map<int, unsigned> g_aff;
std::vector<std::pair<int, unsigned>> g_aff_calls;
// Falsify round 155 (fake::affinity_default): the mask a thread or process nobody set has.
std::atomic<unsigned> g_aff_default{0xfu};
extern "C" int sched_setaffinity(pid_t pid, size_t size, const cpu_set_t* set) {
  std::lock_guard<std::mutex> l(g_aff_mu);
  unsigned bits = 0;
  for (int c = 0; c < 32; ++c)
    if (CPU_ISSET_S(c, size, set)) bits |= 1u << c;
  if (bits == 0) {
    errno = EINVAL;
    return -1;
  }
  const int who = pid == 0 ? int(gettid()) : int(pid);
  g_aff[who] = bits;
  g_aff_calls.emplace_back(who, bits);
  return 0;
}
extern "C" int sched_getaffinity(pid_t pid, size_t size, cpu_set_t* set) {
  std::lock_guard<std::mutex> l(g_aff_mu);
  const auto it = g_aff.find(pid == 0 ? int(gettid()) : int(pid));
  const unsigned bits = it != g_aff.end() ? it->second : g_aff_default.load();
  CPU_ZERO_S(size, set);
  for (int c = 0; c < 32; ++c)
    if (bits & (1u << c)) CPU_SET_S(c, size, set);
  return 0;
}
namespace fake {
int affinity_calls(int* who, unsigned* bits, int max) {
  std::lock_guard<std::mutex> l(g_aff_mu);
  const int n = int(g_aff_calls.size());
  for (int i = 0; i < n && i < max; ++i) who[i] = g_aff_calls[i].first, bits[i] = g_aff_calls[i].second;
  return n;
}
unsigned affinity_of(int who) {
  std::lock_guard<std::mutex> l(g_aff_mu);
  const auto it = g_aff.find(who);
  return it != g_aff.end() ? it->second : g_aff_default.load();
}
void affinity_default(unsigned bits) { g_aff_default.store(bits); }
}  // namespace fake
// Falsify round 155: posix_spawn passes through to the C library's, and records how many nice
// values and masks app.cpp had set when it was called (fake::at_spawn), so that a test sees
// whether the render thread's were set before the guest was spawned.
std::atomic<int> g_spawn_nice{-1}, g_spawn_aff{-1};
extern "C" int posix_spawn(pid_t* pid, const char* path, const posix_spawn_file_actions_t* actions,
                           const posix_spawnattr_t* attr, char* const argv[], char* const envp[]) {
  {
    std::lock_guard<std::mutex> l(g_nice_mu);
    g_spawn_nice.store(int(g_nice_calls.size()));
  }
  {
    std::lock_guard<std::mutex> l(g_aff_mu);
    g_spawn_aff.store(int(g_aff_calls.size()));
  }
  using Spawn = int (*)(pid_t*, const char*, const posix_spawn_file_actions_t*,
                        const posix_spawnattr_t*, char* const[], char* const[]);
  static const Spawn real = reinterpret_cast<Spawn>(dlsym(RTLD_NEXT, "posix_spawn"));
  if (real == nullptr) return ENOSYS;
  return real(pid, path, actions, attr, argv, envp);
}
namespace fake {
void at_spawn(int* nice_calls, int* affinity_calls) {
  *nice_calls = g_spawn_nice.load(), *affinity_calls = g_spawn_aff.load();
}
}  // namespace fake
extern "C" int getpriority(__priority_which_t which, id_t who) {
  std::lock_guard<std::mutex> l(g_nice_mu);
  if (which != PRIO_PROCESS) {
    errno = EINVAL;
    return -1;
  }
  const auto it = g_nice.find(int(who));
  return it != g_nice.end() ? it->second : g_nice_default.load();
}

// --- the native window ----------------------------------------------------------------------
ANativeWindow* ANativeWindow_fromSurface(JNIEnv*, jobject surface) {
  ANativeWindow* w = new ANativeWindow;
  w->refs = 1;
  ++g_windows;
  std::lock_guard<std::mutex> l(g_display_mu);
  g_live_windows.insert(w);
  g_window_surface[w] = surface;  // falsify round 148
  return w;
}
void ANativeWindow_release(ANativeWindow* w) {
  if (w == nullptr) return;
  if (--w->refs == 0) {
    --g_windows;
    std::lock_guard<std::mutex> l(g_display_mu);
    if (g_live_surfaces.count(w)) ++g_misuse;
    g_window_surface.erase(w);
    g_live_windows.erase(w);
    delete w;
  }
}


#ifdef __ANDROID__
PanelSizes panel_sizes{};
static bool stale[2];
static void* chains[2];
void* android_clock(int i) { return g_missing && i == 1 ? nullptr : android_window(i); }
bool android_stale(int i) { return stale[i]; }
int android_begin(int i, int* width, int* height, bool* changed) {
  std::lock_guard lock(g_display_mu);
  auto* w = android_window(i);
  if (!g_live_windows.count(w)) {
    ++g_misuse;
    return -1;
  }
  *changed = stale[i] || chains[i] != w;
  if (*changed) {
    g_times[w] = {};
    stale[i] = false;
    chains[i] = w;
    if (g_live_surfaces.insert(w).second) ++g_swapchains;
  }
  *width = g_surface_w;
  *height = g_surface_h;
  return 1;
}
namespace boss {
static int tex_w[2], tex_h[2];
void android_ready() {}
void android_game(const char*, const char*, const char*, const char*, bool) {}
void with_game(void (*run)(void*), void* arg) {
  ++g_devices;
  usleep(g_start_ms * 1000);
  run(arg);
  --g_devices;
}
bool live_lists() { return false; }
void reset_game() {}
void wait_game() {}
int game_frame(Session* s, const uint8_t* data, uint32_t size, uint32_t k) {
  return session_frame(s, data, size, k, nullptr);
}
uint32_t game_texture(int i, uint32_t* rows, uint32_t* w, uint32_t* h) {
  *rows = i ? 320 : 400;
  *w = tex_w[i] = !i && g_first_top_w && !g_top_textures++ ? g_first_top_w.load()
                   : PanelUnscaled ? 240 : PanelWidth(i);
  *h = tex_h[i] = PanelHeight(i);
  return 1;
}
bool compose(int i, const Composition& c) {
  std::lock_guard lock(g_display_mu);
  if (!chains[i] || !g_live_surfaces.count(chains[i])) {
    ++g_misuse;
    return false;
  }
  g_draws.push_back({tex_w[i], tex_h[i], c.w, c.h, c.filter});
  if (!i) {
    if (c.overlay && c.overlay_w == g_surface_w / 2)
      g_top_toast.assign(c.overlay, c.overlay + c.overlay_w * c.overlay_h);
    else
      g_top_toast.clear();
  }
  g_counter_rects += c.rect_count;
  if (c.grab) {
    const auto red = fake::red_channel.load();
    for (int j = 0; j < g_surface_w * g_surface_h; ++j) {
      auto* p = c.grab + j * 4;
      p[0] = red, p[1] = 80, p[2] = 120, p[3] = 255;
    }
  }
  return true;
}
void release_display() {
  std::lock_guard lock(g_display_mu);
  for (auto& s : chains) {
    if (!s) continue;
    if (!g_live_surfaces.erase(s)) ++g_misuse;
    --g_swapchains;
    g_times.erase(s);
    s = nullptr;
  }
}
bool flip(int i) {
  auto* s = chains[i];
  if (!i && g_lost > 0) {
    --g_lost;
    stale[i] = true;
    return true;
  }
  ++g_swaps;
  if (const int f = g_frames.load(); f >= 0 && f < kShownFrames) g_shown[f].store(true);
  if (const int f = g_frames.load(), last = g_frames_at_swap.exchange(f); f != last &&
                                                                         f - last > g_most_between)
    g_most_between.store(f - last);
  if (const int ms = g_swap_ms.load(); ms > 0) {  // round 111: a swap that waits (a refresh)
    struct timespec t = {ms / 1000, long(ms % 1000) * 1000000L};
    nanosleep(&t, nullptr);
  }
  std::lock_guard<std::mutex> l(g_display_mu);
  if (g_live_surfaces.count(s) == 0) {
    ++g_misuse;
    return false;
  }
  // Round 130: shown at the first refresh after the swap; with fake::frame_timestamps(2) frames 3
  // and 4, 7 and 8, ... (by id) 16 refreshes later.
  const int64_t now = mono_ns();
  FakeTimes& times = g_times[s];
  std::vector<int64_t>& shown = times.shown;
  // ROADMAP item 109: with fake::render_done, a frame is shown no earlier than its rendering
  // completes: the refreshes below count from its completion instead of its swap.
  const int64_t ready = now + std::max(0, g_render_done.load()) * int64_t(1000000);
  times.done.push_back(ready);
  // Falsify round 148: with mode 3 every frame of even id is shown 16 refreshes later.
  const bool late = (g_frame_timestamps.load() == 2 && shown.size() / 2 % 2 == 1) ||
                    (g_frame_timestamps.load() == 3 && shown.size() % 2 == 1);  // id - 1
  if (g_present_queue.load() != 0) {
    int64_t v = ((ready + kLatency) / kRefresh + 1) * kRefresh;
    const int mode = g_present_queue.load();  // falsify round 130: 2 ignores, 3 one refresh late
    if (mode != 2 && times.requested > v)
      v = ((times.requested + kRefresh - 1) / kRefresh) * kRefresh;
    times.composed.push_back(v - kLatency);  // ROADMAP item 109: latched and composed then
    if (mode == 3) v += kRefresh;
    if (mode == 5 && (shown.size() + 1) % 20 == 0) v += 2 * kRefresh;  // round 151
    if (times.requested != 0 && mode == 6) {  // ROADMAP item 111 (a): early, late, early
      const int k = ++times.given % 10;
      if (k == 9 || k == 1) v -= kRefresh;
      else if (k == 0) v += kRefresh;
    }
    if (g_compositor.load() == 3) v += kRefresh;  // its GPU composition misses the refresh
    if (times.requested != 0) g_leads.push_back(times.requested - now);
    times.requested = 0;
    shown.push_back(v);
  } else {
    shown.push_back((ready / kRefresh + 1 + (late ? 16 : 0)) * kRefresh);
    times.composed.push_back(shown.back() - kLatency);
  }
  // Round 148: a display that holds its pictures shows the last one swapped in the hold at the
  // first refresh after it; a frame held and then replaced by a newer one is never shown, and
  // its present time stays pending (as the RG DS reports such a frame).
  const void* only = g_hold_surface.load();  // falsify round 148: one screen's surface only
  if (const int64_t hold = g_hold_until.load();
      hold > now && (only == nullptr || g_window_surface[s] == only)) {
    const int64_t at = (hold / kRefresh + 1) * kRefresh;
    if (shown.size() >= 2 && shown[shown.size() - 2] == at) shown[shown.size() - 2] = INT64_MAX;
    shown.back() = std::max(shown.back(), at);
  }
  return true;
}

}  // namespace boss

namespace platform {
DisplayTimes display_times() {
  bool enabled = g_frame_timestamps != 0;
  bool queue = g_present_queue != 0;
  LOG("display clock: VK_GOOGLE_display_timing %s", enabled ? "yes" : "no");
  return {enabled, queue, queue};
}
bool frame_times_on(ClockDisplay, ClockSurface s) {
  std::lock_guard lock(g_display_mu);
  g_times[s].on = true;
  return true;
}
bool next_frame(ClockDisplay, ClockSurface s, uint64_t* id) {
  std::lock_guard<std::mutex> l(g_display_mu);
  if (g_live_surfaces.count(s) == 0) {
    ++g_misuse;
    return false;
  }
  *id = g_times[s].shown.size() + 1;
  return true;
}
bool frame_times(ClockDisplay, ClockSurface s, uint64_t id, int n,
                                 const Stamp* names, int64_t* values) {
  std::lock_guard<std::mutex> l(g_display_mu);
  if (g_live_surfaces.count(s) == 0) {
    ++g_misuse;
    return false;
  }
  const FakeTimes& t = g_times[s];
  if (!t.on || id == 0 || id > t.shown.size()) return false;
  for (int i = 0; i < n; ++i) {
    if (names[i] != kDisplayPresentTime) ++g_names_asked;  // ROADMAP item 111 (a)
    if (names[i] == kRenderingComplete && g_render_done.load() >= 0) {  // ROADMAP item 109
      values[i] = t.done[id - 1] <= mono_ns() ? t.done[id - 1] : -2;
      continue;
    }
    if (names[i] != kDisplayPresentTime && names[i] != kRenderingComplete && g_compositor.load() != 0) {  // item 109
      const int mode = g_compositor.load();
      int64_t v = t.composed[id - 1];
      if (names[i] == kCompositionGpuFinished)
        v = mode == 1 ? 0 : v + (mode == 2 ? 2000000 : kLatency + 5000000);
      values[i] = v <= mono_ns() ? v : -2;
      continue;
    }
    if (names[i] != kDisplayPresentTime) return false;
    values[i] = t.shown[id - 1] <= mono_ns() ? t.shown[id - 1] : -2;  // PENDING until shown
  }
  return true;
}

bool frame_time_supported(ClockDisplay, ClockSurface, Stamp name) {
  if (name != kDisplayPresentTime) ++g_names_asked;
  return name == kDisplayPresentTime || (name == kRenderingComplete ? g_render_done >= 0 : g_compositor != 0);
}
bool compositor_timing(ClockDisplay, ClockSurface s, int64_t* values) {
  std::lock_guard lock(g_display_mu);
  if (!g_live_surfaces.count(s) || g_present_queue == 4) return false;
  values[0] = ((mono_ns() + kLatency) / kRefresh + 1) * kRefresh - kLatency;
  values[1] = kRefresh;
  values[2] = kLatency;
  return true;
}
bool present_at(ClockDisplay, ClockSurface s, int64_t t) {
  std::lock_guard<std::mutex> l(g_display_mu);
  if (g_live_surfaces.count(s) == 0) {
    ++g_misuse;
    return false;
  }
  g_times[s].requested = t;
  g_requested.push_back(t);
  return true;
}

}  // namespace platform
#endif
namespace fake {
int blit_draws(int sx, int sy, int pw, int ph, int reduce) {
  std::lock_guard<std::mutex> lock(g_display_mu);
  const int want[5] = {sx, sy, pw, ph, reduce};
  int n = 0;
  for (const std::vector<int>& d : g_draws) {
    bool match = true;
    for (int i = 0; i < 5; ++i) match = match && (want[i] == -1 || want[i] == d[size_t(i)]);
    n += match;
  }
  return n;
}
}  // namespace fake
Session* session_open() {
  if (g_session_fails.load()) return nullptr;
  ++g_sessions;
  return new Session;
}
int session_frame(Session* s, const uint8_t*, uint32_t, uint32_t, const Shot*, bool live_lists) {
  if (live_lists) return 2;
  if (const int ms = g_frame_ms.load(); ms > 0) {
    struct timespec t = {ms / 1000, long(ms % 1000) * 1000000L};
    nanosleep(&t, nullptr);
  }
  if (int(s->frames) == g_stop_at.load()) return 3;  // round 118: a STOP, the frame not replayed
  // Item 158: the draws of frame k that stop (fake::draw_stop_at, then the test hook's): left
  // out under session_leave_out_draws(), each kind's first line kept; else a STOP with its line.
  const uint32_t k = s->first + s->frames;
  static char stop_line[160];
  auto draw_stops = [s](const char* line) {
    if (!s->leave) {
      snprintf(stop_line, sizeof stop_line, "%s", line);
      g_session_why = stop_line;
      return true;
    }
    ++s->left_out;
    const size_t len = size_t(strstr(line, " frame ") - line);
    for (uint32_t i = 0; i < s->kinds; ++i)
      if (strncmp(s->kind[i], line, len) == 0 && s->kind[i][len] == ' ') return false;
    if (s->kinds < 8) snprintf(s->kind[s->kinds++], sizeof s->kind[0], "%s", line);
    return false;
  };
  char line[160];
  for (auto& d : g_draw_stops) {
    if (d.frame.load() != int(k)) continue;
    snprintf(line, sizeof line, "pica: STOP fake draw kind %d frame %u", d.kind.load(), k);
    if (draw_stops(line)) return 3;
  }
  if (s->force != 0 && !s->forced && k >= s->force) {
    s->forced = true;
    snprintf(line, sizeof line,
             "pica: STOP DRAWELEMENTS (0x22F) forced by the test hook pica_stop_frame frame %u", k);
    if (draw_stops(line)) return 3;
  }
  ++s->frames;
  ++g_frames;
  return 0;
}
const char* session_line(const Session*) { return g_session_why; }
void session_leave_out_draws(Session* s) { s->leave = true; }
uint32_t session_left_out_kinds(const Session* s) { return s->kinds; }
const char* session_left_out_line(const Session* s, uint32_t i) {
  return i < s->kinds ? s->kind[i] : nullptr;
}
uint64_t session_left_out_draws(const Session* s) { return s->left_out; }
void session_idle(Session*, uint64_t) {}
void session_force_draw_stop(Session* s, uint32_t frame) { s->force = frame, s->forced = false; }
// Item 131: the renderer's part as one line "fake renderer <frame>", the frame the session takes
// next (as session_save writes it: through <path>.tmp and a rename).
bool session_save(Session* s, FILE* f) {
  if (g_save_fails.load()) {
    g_session_why = "renderer state: a buffer was drawn into since the last FLUSH (fake)";
    return false;
  }
  ++g_renderer_saves;
  return fprintf(f, "fake renderer %u\n", s->first + s->frames) > 0;
}
bool session_save(Session* s, const char* path) {
  if (g_save_fails.load()) {
    g_session_why = "renderer state: a buffer was drawn into since the last FLUSH (fake)";
    return false;
  }
  char tmp[4200];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE* f = fopen(tmp, "w");
  if (f == nullptr) {
    g_session_why = "renderer state: cannot create the file (fake)";
    return false;
  }
  fprintf(f, "fake renderer %u\n", s->first + s->frames);
  if (fclose(f) != 0 || rename(tmp, path) != 0) {
    g_session_why = "renderer state: cannot write the file (fake)";
    return false;
  }
  ++g_renderer_saves;
  return true;
}
static bool read_state(const char* path, uint32_t* frame) {
  FILE* f = fopen(path, "r");
  unsigned n = 0;
  const bool ok = f != nullptr && fscanf(f, "fake renderer %u", &n) == 1;
  if (f != nullptr) fclose(f);
  if (!ok) {
    g_session_why = "renderer state: not a renderer state of this version (fake)";
    return false;
  }
  *frame = n;
  return true;
}
bool session_check_state(const char* path, uint32_t expected) {
  uint32_t frame;
  if (!read_state(path, &frame)) return false;
  if (frame == expected) return true;
  g_session_why = "renderer state: frame differs from guest frame (fake)";
  return false;
}
Session* session_open_state(const char* path, uint32_t* frame) {
  if (!read_state(path, frame)) return nullptr;
  ++g_sessions;
  Session* s = new Session;
  s->first = *frame;
  return s;
}
bool session_screen_loaded(const Session*, int) { return true; }
// Round 115: frames 1, 1 + n, 1 + 2n, ... (session_frame() calls) change the screens.
uint32_t session_screen_changes(const Session* s) {
  const int n = g_change_every.load();
  int f = s->frames;
  if (const int from = g_pause_from.load(), len = g_pause_len.load(); len > 0 && f >= from)
    f = f < from + len ? from - 1 : f - len;  // round 151: nothing changes in the pause
  return uint32_t((f + n - 1) / n);
}
// Per screen: the top's are all of them; the bottom's the 1st, (1 + m)th, ... (fake::bottom_change_every).
uint32_t session_screen_changes_of(const Session* s, int screen) {
  const uint32_t all = session_screen_changes(s);
  if (screen != 1) return all;
  const uint32_t m = uint32_t(g_bottom_every.load());
  return (all + m - 1) / m;
}
void session_close(Session* s) {
  if (s == nullptr) return;
  --g_sessions;
  delete s;
}


namespace pipeline {
uint32_t levers = 0;  // the renderer's lever (pipeline.h); no pipeline here
}  // namespace pipeline

namespace pica {
bool word_by_word = false;  // pica.h's switch; the app sets it
}  // namespace pica


namespace profile {
bool on = false;
uint64_t ns[kStages];
uint64_t count[kStages];
void reset() {
  for (uint64_t& v : ns) v = 0;
  for (uint64_t& v : count) v = 0;
}
}  // namespace profile
