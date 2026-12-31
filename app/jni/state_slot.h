// Menu slot discovery and selection. A guest save may still be between its two renames.
#ifndef APP_JNI_STATE_SLOT_H
#define APP_JNI_STATE_SLOT_H

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <time.h>

#include "../../runtime/shared/state_dir.h"
#include "state_picture.h"

struct StateSlot {
  state_dir::Source source = state_dir::kMissing;
  ino_t inode = 0;
  time_t saved = 0;
  long saved_ns = 0;

  bool occupied() const { return source != state_dir::kMissing; }
  bool same(const StateSlot& other) const {
    return source == other.source && inode == other.inode && saved == other.saved;
  }

  static void path(char* out, size_t size, const char* states, int slot) {
    if (slot == 0) snprintf(out, size, "%s/quick", states);
    else snprintf(out, size, "%s/slot%d", states, slot);
  }

  // Accept only menu slots, including recovery from a backup after an interrupted save.
  static int number(const char* states, const char* dir) {
    const size_t root = strlen(states);
    if (!root || strncmp(states, dir, root) || dir[root] != '/') return -1;
    const char* p = dir + root + 1;
    int slot = 0;
    if (strncmp(p, "quick", 5) == 0) p += 5;
    else if (strncmp(p, "slot", 4) == 0 && p[4] >= '1' && p[4] <= '9') {
      slot = p[4] - '0';
      p += 5;
      if (*p >= '0' && *p <= '9') slot = 10 * slot + (*p++ - '0');
    } else return -1;
    return !*p || strcmp(p, ".old") == 0 ? slot : -1;
  }

  static StateSlot find(const char* states, int slot) {
    if (!states[0]) return {};
    char dir[1300];
    path(dir, sizeof dir, states, slot);
    struct stat st = {};
    const auto source = state_dir::find(dir, &st);
    return {source, st.st_ino, st.st_mtime, st.st_mtim.tv_nsec};
  }

  // Fill the grid and locate its marker in one pass, without opening any state files.
  template <size_t N>
  static int grid(const char* states, int last_used, bool (&occupied)[N]) {
    int recent = -1;
    StateSlot newest;
    for (int i = 0; i < int(N); ++i) {
      const auto slot = find(states, i);
      occupied[i] = slot.occupied();
      if (occupied[i] && (recent < 0 || slot.saved > newest.saved ||
                          (slot.saved == newest.saved && slot.saved_ns > newest.saved_ns))) {
        newest = slot;
        recent = i;
      }
    }
    return last_used >= 0 && last_used < int(N) && occupied[last_used] ? last_used : recent;
  }

  // Keep the preference beside settings.txt, outside the transferable states directory.
  static bool remember(const char* files, int slot) {
    if (!files[0] || slot < 0 || slot > 99) return false;
    char path[1300], temp[1320], text[8];
    if (size_t(snprintf(path, sizeof path, "%s/last-slot", files)) >= sizeof path) return false;
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    const int fd = mkstemp(temp);
    if (fd < 0) return false;
    const int length = snprintf(text, sizeof text, "%d\n", slot);
    const bool ok = write(fd, text, length) == length;
    if (close(fd) == 0 && ok && rename(temp, path) == 0) return true;
    unlink(temp);
    return false;
  }

  static int recall(const char* files, const char* states) {
    char path[1300], text[4];
    if (!files[0] || !states[0] || size_t(snprintf(path, sizeof path, "%s/last-slot", files)) >= sizeof path)
      return -1;
    const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    const auto length = read(fd, text, sizeof text);
    close(fd);
    if ((length != 2 && length != 3) || text[length - 1] != '\n') return -1;
    int slot = 0;
    for (int i = 0; i < length - 1; ++i) {
      if (text[i] < '0' || text[i] > '9') return -1;
      slot = 10 * slot + text[i] - '0';
    }
    return find(states, slot).occupied() ? slot : -1;
  }

  static void date_text(time_t saved, char* out, size_t size, int language) {
    const char* format = language == 1 ? "%d.%m.%Y %H:%M" :
                         language >= 2 && language <= 4 ? "%d/%m/%Y %H:%M" : "%Y-%m-%d %H:%M";
    struct tm tm;
    if (!localtime_r(&saved, &tm) || !strftime(out, size, format, &tm)) out[0] = '\0';
  }

  void date(char* out, size_t size, int language = 0) const {
    if (occupied()) date_text(saved, out, size, language);
    else out[0] = '\0';
  }

  void preview(const char* states, int slot, state_picture::Picture* picture) const {
    picture->clear();
    if (source == state_dir::kMissing) return;
    char dir[1300], file[1400];
    path(dir, sizeof dir, states, slot);
    snprintf(file, sizeof file, "%s%s/%s", dir, source == state_dir::kBackup ? ".old" : "", state_picture::kFile);
    state_picture::read(file, picture);
  }
};

#endif
