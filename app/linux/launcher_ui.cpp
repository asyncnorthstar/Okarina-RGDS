// The self-extracting launcher carries this display separately from the player.
// It can explain a broken download before there is an installation on disk.
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "app_log.h"
#include "launcher.h"
#include "message.h"

void app_log(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vfprintf(stderr, fmt, args);
  va_end(args);
  fputc('\n', stderr);
}

namespace {
struct Dialog {
  const kms::Panel* panels;
  const char* title;
  const char* labels;
  const launcher::Home* home;
  message::Selection selection{};
  message::Board board{};
  launcher::Rows rows{};
  int last_selection = -1;
  int percent = -1;
};

text::Rect paint(void* data, const text::Canvas& canvas, const char* label, bool top, int64_t elapsed) {
  auto& d = *static_cast<Dialog*>(data);
  const auto& menu = d.selection;
  const int selected = menu.count ? menu.index : -1;
  const int paused = menu.paused_at < 0 ? -1 : int(elapsed - menu.paused_at);
  if (!top && selected >= 0 && selected == d.last_selection)
    return launcher::animate_pointer(canvas, d.rows, selected, elapsed);
  if (top && !d.home && menu.count && elapsed > 0) return {};
  if (top && getenv("OKARINA_PREVIEW")) {
    launcher::preview(canvas, label, getenv("OKARINA_PREVIEW"));
    return {0, 0, canvas.width, canvas.height};
  }
  const auto rows = launcher::draw(canvas, label, top, d.home, elapsed, paused, d.percent, selected);
  if (!top) {
    d.rows = rows;
    const bool countdown = d.home && d.home->autostart && paused < launcher::kPauseMs;
    d.last_selection = countdown ? -1 : selected;
  }
  return {0, 0, canvas.width, canvas.height};
}

void redraw(void* data, int64_t elapsed) {
  auto* d = static_cast<Dialog*>(data);
  message::board_draw(&d->board, d->panels, d->title, d->labels, elapsed);
}

// The producer closes the stream before the next dialog or the player takes KMS.
bool progress(kms::Device* device, kms::Panel* panels, const char* title, const char* hint,
              char* error, size_t size) {
  Dialog dialog{panels, title, hint, nullptr};
  if (!message::board_open(device, panels, &dialog.board, error, size, paint, &dialog, title, hint))
    return false;
  pollfd input{STDIN_FILENO, POLLIN, 0};
  std::string line, activity;
  int dots = 0;
  bool ok = true;
  for (;;) {
    // Keep the display moving during unpacking, file sync and pauses
    // between reports. A single pipe read can contain part of a line or
    // several reports, so draw only the last available percentage.
    const int ready = poll(&input, 1, 350);
    if (!ready) {
      dots = dots % 3 + 1;
      activity = std::string(title) + std::string(dots, '.');
      dialog.title = activity.c_str();
      redraw(&dialog, 0);
      continue;
    }
    char bytes[1024];
    const ssize_t n = ready < 0 ? -1 : read(input.fd, bytes, sizeof bytes);
    if (n == 0) break;
    if (n < 0) {
      if (errno == EINTR) continue;
      snprintf(error, size, "progress: %s", strerror(errno));
      ok = false;
      break;
    }
    int next = dialog.percent;
    for (ssize_t i = 0; i < n; ++i) {
      if (bytes[i] == '\n') {
        int percent;
        char unit;
        // 100% counts only hashed or downloaded bytes. Verification,
        // writing the executable and publishing files can still fail.
        if (sscanf(line.c_str(), "import: %3d %c", &percent, &unit) == 2 &&
            unit == '%' && percent >= 0 && percent <= 100)
          next = percent < 100 ? percent : -1;
        line.clear();
      } else if (line.size() < sizeof bytes) {
        line += bytes[i];
      }
    }
    if (next != dialog.percent) {
      dialog.percent = next;
      redraw(&dialog, 0);
    }
  }
  message::board_close(device, &dialog.board);
  return ok;
}
}  // namespace

int main(int argc, char** argv) {
  const bool stream = argc == 4 && !strcmp(argv[1], "progress");
  std::vector<std::string> actions;
  if (!stream) {
    if (argc != 5 || (strcmp(argv[4], "auto") && strcmp(argv[4], "wait"))) return 2;
    // The shelf supplies one action ID for each line of translated text.
    std::string_view ids = argv[1], labels = argv[3];
    for (;;) {
      const auto comma = ids.find(',');
      if (ids.empty() || !comma) return 2;
      actions.emplace_back(ids.substr(0, comma));
      if (comma == ids.npos) break;
      ids.remove_prefix(comma + 1);
    }
    if (labels.empty() || int(actions.size()) != 1 + std::count(labels.begin(), labels.end(), '\n'))
      return 2;
  }
  char error[512] = {};
  kms::Device* device = kms::device_open("/dev/dri/card0", error, sizeof error);
  if (!device) {
    LOG("%s", error);
    return 1;
  }
  int nc = 0, nr = 0;
  const auto* connectors = kms::connectors(device, &nc);
  const auto* crtcs = kms::crtcs(device, &nr);
  const char* names[] = {"DSI-2", "DSI-1"};
  kms::Panel panels[2];
  bool ok = kms::choose(connectors, nc, crtcs, nr, names, panels, error, sizeof error);
  if (ok && stream) {
    ok = progress(device, panels, argv[2], argv[3], error, sizeof error);
  } else if (ok) {
    const char* model = text::model(panels[0].width, panels[0].height,
                                    panels[1].width, panels[1].height);
    const char* version = getenv("OKARINA_VERSION");
    const char* region = getenv("OKARINA_REGION");
    const char* last_save = getenv("OKARINA_LAST_SAVE");
    const char* autostart = getenv("OKARINA_AUTOSTART");
    const char* lang = getenv("OKARINA_LANGUAGE");
    const int language = lang && *lang >= '0' && *lang <= '4' ? *lang - '0' : 0;
    const launcher::Home home{*model ? model : "BananaOS", version, region, language,
                              true, last_save ? last_save : "",
                              !autostart || strcmp(autostart, "0") != 0};
    Dialog dialog{panels, argv[2], argv[3], region && *region && version && *version ? &home : nullptr};
    const bool automatic = dialog.home && home.autostart && !strcmp(argv[4], "auto");
    auto& menu = dialog.selection;
    menu.count = int(actions.size());
    if (!automatic) menu.paused_at = 0;
    if (const char* focus = getenv("OKARINA_FOCUS")) {
      auto item = std::find(actions.begin(), actions.end(), focus);
      if (item != actions.end()) menu.index = int(item - actions.begin());
    }
    ok = message::board_open(device, panels, &dialog.board, error, sizeof error,
                             paint, &dialog, dialog.title, dialog.labels);
    if (ok) {
      uint32_t key = 0;
      message::wait_for_key(message::Selection::kKeys, automatic ? 2 : 600, "/dev/input", &key,
                            redraw, &dialog, &menu);
      message::board_close(device, &dialog.board);
      if (key == message::Selection::kConfirm) puts(actions[menu.index].c_str());
      else if (key == message::Selection::kBack) puts("back");
      else if (!key && menu.paused_at < 0) puts("none");
      else puts("home");
    }
  }
  kms::device_close(device);
  if (!ok) LOG("%s", error);
  return ok ? 0 : 1;
}
