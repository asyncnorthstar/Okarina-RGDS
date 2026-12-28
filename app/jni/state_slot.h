// Read-only menu discovery. A guest save may still be between its two renames.
#ifndef APP_JNI_STATE_SLOT_H
#define APP_JNI_STATE_SLOT_H

#include <time.h>

#include "../../runtime/shared/state_dir.h"
#include "state_picture.h"

struct StateSlot {
  state_dir::Source source = state_dir::kMissing;
  ino_t inode = 0;
  time_t saved = 0;

  bool occupied() const { return source != state_dir::kMissing; }
  bool same(const StateSlot& other) const {
    return source == other.source && inode == other.inode && saved == other.saved;
  }

  static void path(char* out, size_t size, const char* states, int slot) {
    if (slot == 0) snprintf(out, size, "%s/quick", states);
    else snprintf(out, size, "%s/slot%d", states, slot);
  }

  static StateSlot find(const char* states, int slot) {
    if (!states[0]) return {};
    char dir[1300];
    path(dir, sizeof dir, states, slot);
    struct stat st = {};
    const auto source = state_dir::find(dir, &st);
    return {source, st.st_ino, st.st_mtime};
  }

  void date(char* out, size_t size) const {
    struct tm tm;
    out[0] = '\0';
    if (source != state_dir::kMissing && localtime_r(&saved, &tm))
      strftime(out, size, "%m-%d %H:%M", &tm);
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
