// romtool's core as the app's import uses it (romtool/src/romcore.h): built
// from romtool.cpp with -DROMTOOL_NO_MAIN and the app's -fno-exceptions -fno-rtti, so the core
// compiles the way the app will compile it.
// Usage: t_romcore <aqee.cci> <bad-merkle aqee.cci> <romfs-range line of aqee.cci> <scratch dir>
// <code.elf that `romtool elf` wrote for aqee.cci> <foreign.cci> <bad-exefs aqee.cci>
// <aqee.cci with its last level-3 byte changed>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "romcore.h"

namespace {

int fails = 0;

void expect(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok) ++fails;
}

struct Seen {
  int calls = 0;
  uint64_t last = 0, total = 0;
  bool monotonic = true, same_total = true;
  int stop_after = -1;  // return false on this call (counted from 1); -1: never
};

bool on_progress(void* ctx, uint64_t done, uint64_t total) {
  Seen& s = *static_cast<Seen*>(ctx);
  if (s.calls > 0 && done <= s.last) s.monotonic = false;
  if (s.calls > 0 && total != s.total) s.same_total = false;
  s.last = done;
  s.total = total;
  ++s.calls;
  return s.calls != s.stop_after;
}

std::vector<char> slurp(const std::string& path) {
  std::vector<char> v;
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return v;
  char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) v.insert(v.end(), buf, buf + n);
  std::fclose(f);
  return v;
}

bool exists(const std::string& p) {
  std::error_code ec;
  return std::filesystem::exists(p, ec);
}

struct Change {
  std::filesystem::path selected, other;
  bool replace, ran = false;
};

bool change_source(void* ctx, uint64_t done, uint64_t total) {
  if (done != total) return true;
  auto& change = *static_cast<Change*>(ctx);
  namespace fs = std::filesystem;
  const auto time = fs::last_write_time(change.selected);
  if (change.replace) {
    fs::rename(change.other, change.selected);
  } else {
    fs::copy_file(change.other, change.selected, fs::copy_options::overwrite_existing);
  }
  fs::last_write_time(change.selected, time);
  change.ran = true;
  return true;
}

void put(const std::string& path, const char* text) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (f) std::fputs(text, f), std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 9) {
    std::fprintf(stderr, "usage: t_romcore <aqee.cci> <bad.cci> <range> <scratch> <code.elf> "
                         "<foreign.cci> <bad-exefs.cci> <bad-l3.cci>\n");
    return 2;
  }
  const char *good = argv[1], *bad = argv[2];
  const std::string range = argv[3], scratch = argv[4];

  // A good image: ok, the range romfs-range prints, and progress up to the whole tree.
  Seen seen;
  const romcore::Check c = romcore::check(good, on_progress, &seen);
  expect(c.kind == romcore::Kind::ok, "check accepts the CTR-P-AQEE Rev 1 fixture");
  expect(c.region == "USA", "check names the region of CTR-P-AQEE: USA");
  // The build's identifier (D62): the fixture's .code hash, one of the test hook's.
  const char* known = std::getenv("OKARINA_TEST_BUILD_SHA256");
  expect(c.build.size() == 64 && c.build.find_first_not_of("0123456789abcdef") == std::string::npos &&
             known != nullptr && std::string(",").append(known).append(",").find("," + c.build + ",") != std::string::npos,
         "check names the build by the fixture's .code hash (64 lowercase hex digits)");
  // identify: the header checks alone - the same kind, region and build, no range.
  const romcore::Check id = romcore::identify(good);
  expect(id.kind == romcore::Kind::ok && id.region == "USA" && id.build == c.build &&
             id.romfs_offset == 0 && id.romfs_size == 0,
         "identify names the build and region check names, without a range");
  expect(romcore::identify(argv[6]).kind == romcore::Kind::foreign &&
             romcore::identify(argv[6]).build.empty(),
         "identify refuses another product code as foreign, naming no build");
  expect(romcore::identify(argv[8]).kind == romcore::Kind::ok,
         "identify reads headers only: a changed RomFS level 3 block passes it (check refuses it)");
  expect(romcore::identify((scratch + "/no-such.cci").c_str()).kind == romcore::Kind::unreadable,
         "identify names a missing file unreadable");
  char line[1200];
  std::snprintf(line, sizeof line, "%s:0x%llx:0x%llx", good, (unsigned long long)c.romfs_offset,
                (unsigned long long)c.romfs_size);
  expect(range == line, "check's range is the one romfs-range prints");
  expect(seen.calls > 1, "progress is reported more than once");
  expect(seen.monotonic && seen.same_total, "progress only grows, against one total");
  expect(seen.calls > 0 && seen.last == seen.total, "progress ends at its total");

  // Stopped by the callback on its second report: kind stopped, not ok and not verif.
  Seen stop;
  stop.stop_after = 2;
  const romcore::Check s = romcore::check(good, on_progress, &stop);
  expect(s.kind == romcore::Kind::stopped, "a callback that returns false stops the check");
  expect(stop.calls == 2, "no report after the stop");

  // A damaged RomFS: verif, named; and no callback still checks the whole tree.
  const romcore::Check b = romcore::check(bad, nullptr, nullptr);
  expect(b.kind == romcore::Kind::verif && b.detail.find("merkle") != std::string::npos,
         "a changed RomFS byte is refused as verif, by the merkle chain");
  const romcore::Check none = romcore::check((scratch + "/no-such.cci").c_str());
  expect(none.kind == romcore::Kind::unreadable, "a missing file is unreadable");
  expect(std::strcmp(romcore::kind_name(romcore::Kind::cut_short), "cut_short") == 0 &&
             std::strcmp(romcore::kind_name(romcore::Kind::not_card), "not_card") == 0,
         "kind names are rom.py's");

  // code.elf: the bytes `romtool elf` writes.
  std::string err;
  const bool wrote = romcore::write_code_elf(good, scratch.c_str(), &err);
  expect(wrote, "write_code_elf writes code.elf");
  if (!wrote) std::printf("      %s\n", err.c_str());
  const std::vector<char> mine = slurp(scratch + "/code.elf"), cli = slurp(argv[5]);
  expect(!mine.empty() && mine == cli, "write_code_elf's code.elf is romtool elf's, byte for byte");
  const bool refused = !romcore::write_code_elf((scratch + "/no-such.cci").c_str(),
                                                scratch.c_str(), &err) && !err.empty();
  expect(refused, "write_code_elf refuses a missing ROM with a reason");

  // The import (import_romfs): one pass, romfs.bin is the range byte for byte, code.elf is
  // `romtool elf`'s, nothing .part left; progress as check()'s.
  namespace fs = std::filesystem;
  const std::string imp = scratch + "/import";
  fs::remove_all(imp);
  fs::create_directories(imp);
  Seen ip;
  const romcore::Check i = romcore::import_romfs(good, imp.c_str(), on_progress, &ip);
  expect(i.kind == romcore::Kind::ok, "import_romfs accepts the fixture");
  if (i.kind != romcore::Kind::ok) std::printf("      %s %s\n", romcore::kind_name(i.kind), i.detail.c_str());
  expect(i.romfs_offset == 0 && i.romfs_size == c.romfs_size,
         "the import's range is the whole romfs.bin, check()'s size");
  const std::vector<char> rom = slurp(good), copy = slurp(imp + "/romfs.bin");
  expect(copy.size() == c.romfs_size && c.romfs_offset + c.romfs_size <= rom.size() &&
             std::equal(copy.begin(), copy.end(), rom.begin() + long(c.romfs_offset)),
         "romfs.bin is the ROM's level 3, byte for byte");
  expect(slurp(imp + "/code.elf") == cli, "the import's code.elf is romtool elf's, byte for byte");
  expect(!exists(imp + "/romfs.bin.part") && !exists(imp + "/code.elf.part"), "no .part is left");
  expect(ip.calls > 1 && ip.monotonic && ip.same_total && ip.last == ip.total &&
             ip.total == seen.total,
         "the import's progress grows to check()'s total");

  const std::string card = scratch + "/card", code = scratch + "/private";
  fs::create_directories(card);
  fs::create_directories(code);
  const auto split = romcore::import_romfs(good, code.c_str(), nullptr, nullptr, card.c_str());
  expect(split.kind == romcore::Kind::ok && slurp(card + "/romfs.bin") == copy &&
             slurp(code + "/code.elf") == cli && !exists(card + "/code.elf") &&
             !exists(code + "/romfs.bin"), "the SD import writes only game data to the card");
  const auto failed = romcore::import_romfs(bad, code.c_str(), nullptr, nullptr, card.c_str());
  expect(failed.kind != romcore::Kind::ok && slurp(card + "/romfs.bin") == copy &&
             !exists(card + "/romfs.bin.part") && slurp(code + "/code.elf") == cli,
         "a refused split import preserves both earlier files");

  const auto preserved = [&] {
    return slurp(imp + "/romfs.bin") == copy && slurp(imp + "/code.elf") == cli &&
           !exists(imp + "/romfs.bin.part") && !exists(imp + "/code.elf.part");
  };
  // A document provider grants read access to an open file. It need not
  // supply a path which can be reopened or a file positioned at byte zero.
  const std::string picked = scratch + "/picked.cci";
  fs::copy_file(good, picked, fs::copy_options::overwrite_existing);
  const int fd = ::open(picked.c_str(), O_RDONLY | O_CLOEXEC);
  fs::remove(picked);
  expect(fd >= 0 && ::lseek(fd, 100, SEEK_SET) == 100 &&
             romcore::identify(fd).build == c.build, "identify the open document without its path");
  const auto installed = romcore::import_romfs(fd, code.c_str(), nullptr, nullptr, card.c_str());
  expect(installed.kind == romcore::Kind::ok && installed.region == c.region &&
             slurp(card + "/romfs.bin") == copy && slurp(code + "/code.elf") == cli,
         "the document import has the same verified data on SD and private executable");
  Seen interrupted;
  interrupted.stop_after = 2;
  const auto cancelled = romcore::import_romfs(fd, imp.c_str(), on_progress, &interrupted, nullptr);
  expect(cancelled.kind == romcore::Kind::stopped && preserved(),
         "cancelling an open document preserves the earlier installation");
  expect(::close(fd) == 0, "the caller still owns the selected file descriptor");
  expect(romcore::identify(-1).kind == romcore::Kind::unreadable &&
             romcore::import_romfs(-1, imp.c_str(), nullptr, nullptr, nullptr).kind ==
                 romcore::Kind::unreadable && preserved(),
         "lost document access does not replace the game");
  const int corrupt = ::open(bad, O_RDONLY | O_CLOEXEC);
  const auto rejected = romcore::import_romfs(corrupt, imp.c_str(), nullptr, nullptr, nullptr);
  expect(rejected.kind == romcore::Kind::verif && preserved(),
         "document imports reject a damaged hash tree before publication");
  if (corrupt >= 0) ::close(corrupt);
  Change document{picked, argv[8], false};
  fs::copy_file(good, picked);
  const int changing = ::open(picked.c_str(), O_RDONLY | O_CLOEXEC);
  const auto changed = romcore::import_romfs(changing, imp.c_str(), change_source, &document);
  expect(document.ran && changed.kind == romcore::Kind::verif && preserved(),
         "a document changed during import is refused even with its timestamp restored");
  if (changing >= 0) ::close(changing);
  for (bool replace : {true, false}) {
    Change change{scratch + "/selected.cci", scratch + "/other.cci", replace};
    fs::copy_file(good, change.selected, fs::copy_options::overwrite_existing);
    fs::copy_file(replace ? fs::path(good).parent_path() / "aqep.cci" : fs::path(argv[8]),
                  change.other, fs::copy_options::overwrite_existing);
    const auto result = romcore::import_romfs(change.selected.c_str(), imp.c_str(), change_source, &change);
    expect(change.ran && result.kind == romcore::Kind::verif && preserved(),
           replace ? "a path swap at the last callback preserves the previous import"
                   : "an in-place change with restored mtime preserves the previous import");
  }
  // Make the second rename fail after the first file has been published.
  fs::create_directory(code + "/romfs.bin");
  put(code + "/code.elf", "previous");
  const auto earlier = slurp(code + "/code.elf");
  const auto blocked = romcore::import_romfs(good, code.c_str());
  expect(blocked.kind == romcore::Kind::write && slurp(code + "/code.elf") == earlier &&
         !exists(code + "/romfs.bin.part"), "a publication failure restores the earlier ELF");

  // All refusals remove partial files and keep a complete installation.
  struct { const char* rom; romcore::Kind kind; int stop_after; const char* what; } refusals[] = {
      {bad, romcore::Kind::verif, -1, "a changed RomFS block is refused as verif, earlier files kept"},
      {argv[6], romcore::Kind::foreign, -1, "another title is refused as foreign, earlier files kept"},
      {argv[7], romcore::Kind::verif, -1, "a failed ExeFS hash is refused as verif, earlier files kept"},
      {argv[8], romcore::Kind::verif, -1,
       "a level-3 byte changed is refused while copying, its .part deleted"},
      {good, romcore::Kind::stopped, 2, "a stop on the second report keeps earlier files"},
      {"/no/such.cci", romcore::Kind::unreadable, -1, "a missing ROM is unreadable, earlier files kept"},
  };
  for (const auto& r : refusals) {
    put(imp + "/romfs.bin.part", "half");
    Seen sp;
    sp.stop_after = r.stop_after;
    const romcore::Check x = romcore::import_romfs(r.rom, imp.c_str(), on_progress, &sp);
    expect(x.kind == r.kind && preserved(), r.what);
    if (x.kind != r.kind) std::printf("      got %s %s\n", romcore::kind_name(x.kind), x.detail.c_str());
  }
  // A ROM refused by its ExeFS is refused before level 3: no progress past the small layers.
  Seen ex;
  romcore::import_romfs(argv[7], imp.c_str(), on_progress, &ex);
  expect(ex.calls == 0, "a failed ExeFS hash stops before the hash tree is read");
  // An out_dir that cannot be written: kind write, the ROM is not blamed.
  const romcore::Check w =
      romcore::import_romfs(good, (scratch + "/no-such-dir/x").c_str(), nullptr, nullptr);
  expect(w.kind == romcore::Kind::write && std::strcmp(romcore::kind_name(w.kind), "write") == 0,
         "an output directory that cannot be written is kind write");

  std::printf("ROMCORE: %s\n", fails == 0 ? "PASS" : "FAIL");
  return fails == 0 ? 0 : 1;
}
