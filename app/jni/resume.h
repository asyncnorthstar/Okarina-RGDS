// The launcher enumerates directory times first. Only Continue opens a
// candidate, newest first. A confirmation pins the exact pair of files.
#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include <spawn.h>
#include <sys/wait.h>

#include "guest_pick.h"
#include "state_slot.h"
#include "../../runtime/pica/replay/replay.h"

namespace resume_state {
struct Slot {
  std::string name;
  timespec saved;
};

inline std::string identity(const std::string& path, bool directory) {
  struct stat s{};
  if (lstat(path.c_str(), &s) || (directory ? !S_ISDIR(s.st_mode) : !S_ISREG(s.st_mode))) return {};
  char text[160];
  snprintf(text, sizeof text, "%llu.%llu.%lld.%lld.%ld.%lld.%ld",
           (unsigned long long)s.st_dev, (unsigned long long)s.st_ino, (long long)s.st_size,
           (long long)s.st_mtim.tv_sec, long(s.st_mtim.tv_nsec), (long long)s.st_ctim.tv_sec, long(s.st_ctim.tv_nsec));
  return text;
}

inline std::string stamp(const std::string& dir) {
  const auto folder = identity(dir, true);
  if (folder.empty()) return {};
  const auto guest = identity(dir + "/guest.bin", false);
  const auto renderer = identity(dir + "/renderer.bin", false);
  if (guest.empty() || renderer.empty()) return {};
  return folder + "-" + guest + "-" + renderer;
}

template <class Check>
std::string latest(const char* root, const std::string& pinned, Check check) {
  if (identity(root, true).empty()) return {};
  std::vector<Slot> slots;
  for (int i = 0; i <= 99; ++i) {
    char path[1300];
    StateSlot::path(path, sizeof path, root, i);
    struct stat s{};
    auto source = state_dir::find(path, &s);
    if (source == state_dir::kMissing) continue;
    std::string name = strrchr(path, '/') + 1;
    if (source == state_dir::kBackup) name += ".old";
    if (pinned.empty() || pinned.starts_with(name + "|")) slots.push_back({name, s.st_mtim});
  }
  std::sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) {
    if (a.saved.tv_sec != b.saved.tv_sec) return a.saved.tv_sec > b.saved.tv_sec;
    if (a.saved.tv_nsec != b.saved.tv_nsec) return a.saved.tv_nsec > b.saved.tv_nsec;
    return a.name < b.name;
  });
  for (const Slot& slot : slots) {
    const std::string dir = std::string(root) + "/" + slot.name;
    const auto files = stamp(dir);
    if (files.empty()) continue;
    const std::string token = slot.name + "|" + std::to_string(slot.saved.tv_sec) + "|" + files;
    if (!pinned.empty() && token != pinned) return {};
    if (check(dir) && stamp(dir) == files) return token;
  }
  return {};
}

#ifdef PLUS_VULKAN
// Use the guest selected for actual play. Its preflight validates the
// patched image, records, pages and live save files without loading them.
inline bool compatible(const char* guest, const char* image, const char* romfs,
                       const char* saves, const std::string& dir, int native,
                       const int w[2], const int h[2]) {
  uint32_t header[4];
  FILE* f = fopen((dir + "/guest.bin").c_str(), "rb");
  if (!f) return false;
  const bool read = fread(header, sizeof header, 1, f) == 1;
  fclose(f);
  if (!read) return false;
  const char* args[] = {guest, image, "--romfs", romfs, "--save-dir", saves,
                        "--state-check", dir.c_str(), nullptr};
  pid_t pid;
  if (posix_spawn(&pid, guest, nullptr, nullptr, const_cast<char**>(args), environ)) return false;
  int status;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR) return false;
  return WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
         session_check_panels((dir + "/renderer.bin").c_str(), header[3], native, w, h);
}

inline std::string select(const std::string& root, const char* libs, const std::string& image,
                          const std::string& romfs, const std::string& saves, int native,
                          const int w[2], const int h[2], const std::string& pinned,
                          const std::function<bool()>& cancelled = {}) {
  char guest[1200];
  guest_pick::pick(libs, guest, sizeof guest);
  return latest(root.c_str(), pinned, [&](const std::string& dir) {
    if (cancelled && cancelled()) return false;
    return compatible(guest, image.c_str(), romfs.c_str(), saves.c_str(), dir, native, w, h);
  });
}
#endif
}  // namespace resume_state
