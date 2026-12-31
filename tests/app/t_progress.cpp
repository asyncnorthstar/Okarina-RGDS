// Launcher's transfers, with two test volumes. No device or ROM required.
#include "progress_menu.h"

#include <cassert>
#include <fstream>
#include <iostream>

using namespace progress;

static bool full;
extern "C" int __real_statvfs(const char*, struct statvfs*);
extern "C" int __wrap_statvfs(const char* path, struct statvfs* out) {
  const int result = __real_statvfs(path, out);
  if (!result && full) out->f_bavail = 0;
  return result;
}

static void put(const Path& file, const string& data) {
  fs::create_directories(file.parent_path());
  std::ofstream out(file);
  out << data;
  assert(out.good());
}

static string get(const Path& file) {
  std::ifstream in(file);
  return string(std::istreambuf_iterator<char>(in), {});
}

int main(int argc, char** argv) {
  assert(argc == 2);
  const Path temp = argv[1];
  Location internal{temp / "internal", "saves"}, card{temp / "card", "saves"};
  bool present = true;
  auto compatible = [](const string& path) { return get(Path(path) / "guest.bin") == "valid"; };
  Transfer job{internal, card.root, "USA Rev 1", compatible, [&] { return present; }};
  auto run = [&](bool states, const string& action) {
    Plan p;
    auto r = transfer(job, states, action, "", p);
    if (r != Result::ready) return r;
    Plan confirmed;
    return transfer(job, states, action, p.token, confirmed);
  };
  const auto file = internal.live(false) / "save00.bin", other = card.live(false) / "save00.bin";
  const auto quick = internal.live(true) / "quick";
  put(file, "A");
  put(file.parent_path() / "system.dat", "system");
  put(quick / "guest.bin", "valid");
  put(quick / "renderer.bin", "image");
  put(quick / "savedata/save00.bin", "prior");
  put(quick / "picture.ppm", "preview");
  put(other, "B");
  Menu menu{job, 0, true, false, "1234-AAAA"};
  const auto summary = menu.page("menu");
  assert(summary.find("In-game saves   1") != string::npos && summary.find("Save states   1") != string::npos);
  assert(menu.page("saves:copy").find("saves|Cancel\nsaves:copy:") != string::npos);
  const auto preview = menu.page("saves:copy");
  assert(preview.find("Replace all") != string::npos && preview.find("1234-AAAA") != string::npos);
  assert(preview.ends_with("|\t\tReplace") && menu.page("saves:backup").ends_with("|Copy"));
  assert(get(file) == "A" && get(other) == "B");
  assert(run(false, "backup") == Result::done);
  assert(run(true, "backup") == Result::done);
  auto saved = internal.backup(false) / "data/save00.bin";
  assert(get(saved) == "A");
  put(file, "new");
  put(quick / "guest.bin", "broken");
  assert(run(false, "restore") == Result::done && get(file) == "A");
  assert(get(quick / "guest.bin") == "broken");
  assert(run(true, "restore") == Result::done && get(quick / "guest.bin") == "valid");
  assert(get(quick / "picture.ppm") == "preview" && get(quick / "savedata/save00.bin") == "prior");
  assert(run(false, "copy") == Result::done && get(file) == "B" && get(other) == "B");
  assert(run(true, "copy") == Result::empty);
  job.active = card;
  job.other = internal.root;
  put(file, "updated");
  assert(run(false, "copy") == Result::done && get(other) == "updated" && get(file) == "updated");
  assert(run(true, "copy") == Result::done);
  const Path target = card.live(true) / "quick/guest.bin";
  // Android checks that both volumes are still mounted during compatibility checks.
  job.active = internal;
  job.other = card.root;
  put(quick / "guest.bin", "before");
  job.compatible = [&](const string&) { present = false; return false; };
  assert(run(true, "copy") == Result::storage);
  assert(get(quick / "guest.bin") == "before" && get(target) == "valid");
  present = true;
  job.compatible = compatible;
  assert(run(true, "copy") == Result::done);
  assert(get(quick / "guest.bin") == "valid" && get(target) == "valid");
  assert(!fs::exists(pending(internal.live(true))));
  job.active = card;
  job.other = internal.root;
  put(quick / "guest.bin", "incompatible");
  assert(run(true, "copy") == Result::incompatible && get(target) == "valid");
  fs::remove(quick / "renderer.bin");
  assert(run(true, "copy") == Result::incomplete && get(target) == "valid");
  job.active = internal;
  job.other = card.root;
  put(saved, "X"); // Same length as the original.
  assert(run(false, "restore") == Result::incomplete && get(file) == "updated");
  fs::remove(saved);
  assert(run(false, "restore") == Result::incomplete && get(file) == "updated");
  Plan plan, changed;
  assert(transfer(job, false, "copy", "", plan) == Result::ready);
  put(file, "unconfirmed");
  assert(transfer(job, false, "copy", plan.token, changed) == Result::changed && get(file) == "unconfirmed");
  present = false;
  assert(run(false, "copy") == Result::storage && get(file) == "unconfirmed");
  present = true;
  const auto work = pending(internal.live(false));
  put(work / "owner", "Okarina transfer v1");
  put(work / "next/save00.bin", "partial");
  // Process exit while writing, then after the first rename.
  assert(recover_live(internal) && get(file) == "unconfirmed");
  fs::rename(internal.live(false), work / "previous");
  assert(recover_live(internal) && get(file) == "unconfirmed");
  const auto link = card.live(false) / "link";
  std::error_code ec;
  fs::create_symlink(file, link, ec);
  if (ec) {
    // Plus exFAT and Android shared storage reject symlinks. A nested directory
    // is also invalid in the flat savedata archive.
    assert(ec == std::errc::operation_not_permitted || ec == std::errc::operation_not_supported ||
           ec == std::errc::function_not_supported);
    assert(fs::create_directory(link));
    std::cout << "Using nested directory on a volume without symlinks\n";
  }
  assert(run(false, "copy") == Result::incomplete && get(file) == "unconfirmed");
  fs::remove(link);
  assert(run(false, "copy") == Result::done && get(file) == "updated");
  put(internal.backup(false) / "unrelated", "keep");
  assert(run(false, "backup") == Result::incomplete && get(internal.backup(false) / "unrelated") == "keep");
  full = true;
  assert(run(false, "copy") == Result::space && get(file) == "updated");
  std::cout << "PASS progress\n";
}
