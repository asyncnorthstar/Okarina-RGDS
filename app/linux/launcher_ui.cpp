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
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "app_log.h"
#include "launcher.h"
#include "message.h"
#include "state_picture.h"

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
  std::optional<launcher::Step> step{};
  message::Selection selection{};
  message::Board board{};
  launcher::Rows rows{};
  launcher::Selection transition{};
  int options_language = -1;
  int64_t last_status_ms = -1000;
  int last_selection = -1;
  int percent = -1;
  int last_percent = -1;
  int continue_row = -1;
  std::optional<state_picture::Picture> thumbnail{};
};

launcher::Home details(const kms::Panel* panels) {
  const char* model = text::model(panels[0].width, panels[0].height,
                                  panels[1].width, panels[1].height);
  const char* version = getenv("OKARINA_VERSION");
  const char* region = getenv("OKARINA_REGION");
  const char* last_save = getenv("OKARINA_LAST_SAVE");
  const char* free_space = getenv("OKARINA_FREE_SPACE");
  const char* autostart = getenv("OKARINA_AUTOSTART");
  const char* lang = getenv("OKARINA_LANGUAGE");
  const int language = lang && *lang >= '0' && *lang <= '4' ? *lang - '0' : 0;
  return {*model ? model : "BananaOS", version ? version : "", region ? region : "", language,
          true, last_save ? last_save : "", autostart && strcmp(autostart, "1") == 0,
          free_space ? free_space : ""};
}

text::Rect paint(void* data, const text::Canvas& canvas, const char* label, bool top, int64_t elapsed) {
  auto& d = *static_cast<Dialog*>(data);
  if (d.step) {
    const text::Startup startup{d.home->language, true};
    if (top) {
      launcher::startup_title(canvas, d.home->model, d.home->version, d.board.title_ms(elapsed),
                              startup, *d.step);
    } else {
      // Only an indeterminate bar needs animation between reports.
      if (d.percent >= 0 && d.percent == d.last_percent) return {};
      launcher::import_progress(canvas, *d.step, d.percent, elapsed, startup);
      d.last_percent = d.percent;
    }
    return {0, 0, canvas.width, canvas.height};
  }
  const auto& menu = d.selection;
  const int selected = menu.count ? menu.index : -1;
  const int paused = menu.paused_at < 0 ? -1 : int(elapsed - menu.paused_at);
  if (!top && selected >= 0 && selected == d.last_selection && !d.transition.moving())
    return launcher::animate_pointer(canvas, d.rows, selected, elapsed);
  if (top && d.options_language >= 0) {
    if (elapsed - d.last_status_ms < 1000) return {};
    d.last_status_ms = elapsed;
  } else if (top && !d.home && menu.count && elapsed > 0) {
    return {};
  }
  if (top && getenv("OKARINA_PREVIEW")) {
    launcher::preview(canvas, label, getenv("OKARINA_PREVIEW"));
    return {0, 0, canvas.width, canvas.height};
  }
  const bool show_picture = !top && selected >= 0 && selected == d.continue_row;
  if (show_picture && !d.thumbnail)
    launcher::load_picture(getenv("OKARINA_THUMBNAIL"), &d.thumbnail.emplace());
  const auto rows = launcher::draw(canvas, label, top, d.home, elapsed, paused, d.percent, selected,
                                   d.options_language, top ? nullptr : &d.transition,
                                   show_picture ? &*d.thumbnail : nullptr);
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
bool progress(kms::Device* device, Dialog& dialog, char* error, size_t size) {
  const char* title = dialog.title;
  if (!message::board_open(device, dialog.panels, &dialog.board, error, size, paint, &dialog,
                           title, dialog.labels))
    return false;
  pollfd input{STDIN_FILENO, POLLIN, 0};
  std::string line, activity;
  int dots = 0;
  using namespace std::chrono;
  const auto start = steady_clock::now();
  auto age = [&] { return duration_cast<milliseconds>(steady_clock::now() - start).count(); };
  constexpr int fps = 30;
  int64_t next_frame = (1000 + fps - 1) / fps;
  bool ok = true;
  for (;;) {
    int timeout = 350;
    if (dialog.step) {
      // Keep the frame deadline even when the pipe is continuously readable.
      const auto elapsed = age();
      if (elapsed >= next_frame) {
        redraw(&dialog, elapsed);
        const auto frame = elapsed * fps / 1000 + 1;
        next_frame = (frame * 1000 + fps - 1) / fps;
      }
      timeout = int(std::max<int64_t>(0, next_frame - age()));
    }
    const int ready = poll(&input, 1, timeout);
    if (!ready) {
      if (dialog.step) continue;
      dots = dots % 3 + 1;
      activity = std::string(title) + std::string(dots, '.');
      dialog.title = activity.c_str();
      redraw(&dialog, 0);
      continue;
    }
    // A single pipe read can contain part of a line or several reports.
    // Draw only the last available percentage.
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
      if (!dialog.step) redraw(&dialog, 0);
    }
  }
  message::board_close(device, &dialog.board);
  return ok;
}
}  // namespace

int main(int argc, char** argv) {
  std::optional<launcher::Step> step;
  if (argc == 3 && !strcmp(argv[1], "startup")) {
    if (!strcmp(argv[2], "package")) step = launcher::Step::Package;
    else if (!strcmp(argv[2], "game")) step = launcher::Step::Game;
    else if (!strcmp(argv[2], "install")) step = launcher::Step::Install;
    else return 2;
  }
  const bool stream = step || (argc == 4 && !strcmp(argv[1], "progress"));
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
    const auto home = details(panels);
    Dialog dialog{panels, argv[2], step ? "" : argv[3], step ? &home : nullptr, step};
    ok = progress(device, dialog, error, sizeof error);
  } else if (ok) {
    const auto home = details(panels);
    Dialog dialog{panels, argv[2], argv[3], *home.region && *home.version ? &home : nullptr};
    if (const char* options = getenv("OKARINA_OPTIONS"); options && !strcmp(options, "1")) {
      dialog.home = nullptr;
      dialog.options_language = home.language;
    }
    const bool automatic = dialog.home && home.autostart && !strcmp(argv[4], "auto");
    auto& menu = dialog.selection;
    menu.count = int(actions.size());
    const auto resume = std::find(actions.begin(), actions.end(), "continue");
    if (resume != actions.end() && getenv("OKARINA_THUMBNAIL"))
      dialog.continue_row = int(resume - actions.begin());
    for (const auto& action : actions)
      menu.adjustable.push_back(action == "language" || action == "game" || action == "autostart");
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
      if (key == message::Selection::kConfirm || key == message::Selection::kNext)
        puts(actions[menu.index].c_str());
      else if (key == message::Selection::kPrevious) printf("prev-%s\n", actions[menu.index].c_str());
      else if (key == message::Selection::kBack) puts("back");
      else if (!key && menu.paused_at < 0) puts("none");
      else puts("home");
    }
  }
  kms::device_close(device);
  if (!ok) LOG("%s", error);
  return ok ? 0 : 1;
}
