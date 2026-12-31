// Shared by the standalone launcher, the Android activity and the game menu.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef __ANDROID__
#include <atomic>
#else
#include <dirent.h>
#endif

namespace panel_status {
struct Status {
  char clock[8]{};
  int battery = -1;
  bool charging = false;
};

// XRGB. A low battery warning takes precedence while charging.
constexpr uint32_t colour(const Status& s, uint32_t normal) {
  if (s.battery < 0) return normal;
  if (s.battery < 10) return 0xff9890;
  if (s.battery < 20) return 0xffb469;
  return s.charging ? 0xdcff94 : normal;
}

#ifdef __ANDROID__
// Publish both properties together to the render thread.
inline std::atomic<int> charge{-1};
inline void update(int percent, bool charging) {
  charge.store(percent < 0 || percent > 100 ? -1 : percent * 2 + int(charging));
}
#else
inline bool property(const char* root, const char* name, const char* key, char* out, size_t size) {
  char file[512];
  if (size_t(snprintf(file, sizeof file, "%s/%s/%s", root, name, key)) >= sizeof file) return false;
  FILE* f = fopen(file, "r");
  if (!f) return false;
  bool ok = fgets(out, int(size), f) != nullptr;
  fclose(f);
  if (ok) out[strcspn(out, "\r\n")] = '\0';
  return ok;
}

inline Status power(const char* root) {
  Status result;
  DIR* dir = opendir(root);
  if (!dir) return result;
  while (const auto* entry = readdir(dir)) {
    const char* name = entry->d_name;
    char text[32], extra;
    int capacity;
    if (*name == '.' || !property(root, name, "type", text, sizeof text) || strcmp(text, "Battery") ||
        !property(root, name, "capacity", text, sizeof text) ||
        sscanf(text, "%d%c", &capacity, &extra) != 1 || capacity < 0 || capacity > 100) continue;
    result.battery = capacity;
    result.charging = property(root, name, "status", text, sizeof text) && !strcmp(text, "Charging");
    break;
  }
  closedir(dir);
  return result;
}
#endif

inline Status read() {
  const time_t now = time(nullptr);
  // The launcher can redraw at display frequency. Read sysfs only occasionally.
  static thread_local Status cached;
  static thread_local time_t previous = -1;
  if (now != previous) {
#ifndef __ANDROID__
    static thread_local time_t sampled = -1;
    if (sampled < 0 || now < sampled || now - sampled >= 5) {
      cached = power("/sys/class/power_supply");
      sampled = now;
    }
#endif
    struct tm tm;
    cached.clock[0] = '\0';
    if (now > 0 && localtime_r(&now, &tm)) strftime(cached.clock, sizeof cached.clock, "%H:%M", &tm);
    previous = now;
  }
#ifdef __ANDROID__
  const int value = charge.load();
  cached.battery = value < 0 ? -1 : value / 2;
  cached.charging = value >= 0 && (value & 1);
#endif
  return cached;
}
}  // namespace panel_status
