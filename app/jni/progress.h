// One transfer covers the committed savedata archive or the complete set
// of state slots. Work files, ROMs and caches stay outside the transfer.
#pragma once

#include <fcntl.h>
#include <sys/file.h>
#include <sys/statvfs.h>

#include <filesystem>
#include <map>

#include "resume.h"
#include "../../romtool/src/sha256.h"

namespace progress {
namespace fs = std::filesystem;
using Path = fs::path;
using std::string;

enum class Result { ready, done, empty, incomplete, space, changed, incompatible, storage, busy };

struct Location {
  Path root;    // One BananaOS build or one Android volume's Okarina-RGDS.
  string saves; // save on BananaOS, saves on Android
  Path live(bool states) const { return states ? root / "states" : root / saves / "savedata"; }
  Path backup(bool states) const { return root / "backups" / (states ? "states" : "saves"); }
};

struct Summary {
  int count = 0;
  time_t latest = 0;
  uint64_t bytes = 0;
  bool occupied = false;
};

struct Plan {
  Summary source, target;
  string token;
};

struct Transfer {
  Location active;
  Path other;  // Android only. Copy into the active installation.
  string game;
  std::function<bool(const string&)> compatible;
  std::function<bool()> connected;
};

inline bool directory(const Path& path) {
  struct stat s{};
  return !lstat(path.c_str(), &s) && S_ISDIR(s.st_mode);
}

inline bool missing(const Path& path) {
  struct stat s{};
  return lstat(path.c_str(), &s) && errno == ENOENT;
}

inline bool sync_directory(const Path& path) {
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
  if (fd < 0) return false;
  bool ok = fsync(fd) == 0;
  close(fd);
  return ok;
}

// Keep the old directory through the final rename. A kill in between
// must restore it before the guest can create a new, empty archive.
inline Path pending(const Path& target) {
  return target.parent_path() / (".okarina-" + target.filename().string() + ".transfer");
}

inline bool marker(const Path&, const string&, bool);
inline bool recover(const Path& target) {
  const Path work = pending(target);
  if (missing(work)) return true;
  if (!directory(work)) return false;
  const Path old = work / "previous";
  if (missing(old)) return true;
  if (!directory(old) || !marker(work / "owner", "Okarina transfer v1", false)) return false;
  if (directory(target)) return true;
  return missing(target) && rename(old.c_str(), target.c_str()) == 0 && sync_directory(target.parent_path());
}

inline bool recover_live(const Location& location) {
  if (!directory(location.root)) return false;
  const Path saves = location.root / location.saves;
  return (missing(saves) || (directory(saves) && recover(location.live(false)))) &&
         recover(location.live(true));
}

inline void add(Sha256& hash, const string& data) {
  hash.update(reinterpret_cast<const uint8_t*>(data.c_str()), data.size() + 1);
}

inline string digest(Sha256& hash) {
  string out;
  for (auto byte : hash.digest()) {
    static constexpr char hex[] = "0123456789abcdef";
    out += hex[byte >> 4];
    out += hex[byte & 15];
  }
  return out;
}

inline bool slot(const string& name) {
  return name == "quick" || ((name.size() == 5 || name.size() == 6) &&
         name.starts_with("slot") && name[4] != '0' && name.find_first_not_of("0123456789", 4) == string::npos);
}

inline bool save_name(const string& name) {
  return !name.empty() && name[0] != '.' && name.size() <= 254 &&
         name.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.-") == string::npos;
}

struct Entry {
  bool dir;
  uint64_t size;
  timespec time;
  string identity;
};

// A sorted inventory also fixes the order of the backup checksum.
// Never follow external links or treat a guest's working copy as final.
struct Tree {
  std::map<string, Entry> files;
  Summary summary;
  string identity;

  bool read(const Path& root, bool states, bool strict) {
    if (missing(root)) return true;
    if (!directory(root)) return false;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      const auto& path = it->path();
      const string name = path.filename();
      const int depth = it.depth();
      struct stat s{};
      if (lstat(path.c_str(), &s) || (!S_ISREG(s.st_mode) && !S_ISDIR(s.st_mode))) return false;
      const bool dir = S_ISDIR(s.st_mode);
      const uint64_t size = dir ? 0 : uint64_t(s.st_size);
      if (states) {
        if (depth == 0) {
          if (!dir || !slot(name)) return false;
          ++summary.count;
          summary.latest = std::max(summary.latest, s.st_mtime);
        } else if (depth == 1) {
          if (dir ? name != "savedata" :
              name != "guest.bin" && name != "renderer.bin" && name != "picture.ppm" &&
              name != "OOT3DSST" && name != "meta.txt") return false;
        } else if (depth != 2 || dir || !save_name(name)) return false;
      } else {
        if (dir || !save_name(name)) return false;
        if (size && name.size() == 10 && name.starts_with("save") && name.ends_with(".bin") &&
            name[4] >= '0' && name[4] <= '9' && name[5] >= '0' && name[5] <= '9') {
          ++summary.count;
          summary.latest = std::max(summary.latest, s.st_mtime);
        }
      }
      string id = resume_state::identity(path, dir);
      if (id.empty()) return false;
      files.emplace(path.lexically_relative(root), Entry{dir, size, s.st_mtim, id});
      summary.bytes += size;
      summary.occupied = true;
    }
    if (ec) return false;
    Sha256 inventory;
    for (const auto& [name, entry] : files) {
      if (strict && states && slot(name)) {
        for (auto part : {"/guest.bin", "/renderer.bin"}) {
          auto found = files.find(name + part);
          if (found == files.end() || !found->second.size) return false;
        }
      }
      add(inventory, name);
      add(inventory, entry.identity);
    }
    identity = digest(inventory);
    return true;
  }
};

struct File {
  int fd;
  explicit File(int value) : fd(value) {}
  ~File() { if (fd >= 0) close(fd); }
  bool finish() {
    if (fsync(fd)) return false;
    int saved = fd;
    fd = -1;
    return close(saved) == 0;
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
};

inline bool write_bytes(int fd, const uint8_t* data, size_t size) {
  while (size) {
    ssize_t n = write(fd, data, size);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    size -= n;
    data += n;
  }
  return true;
}

// Hash the bytes read from the source. Read the staged files independently
// using the same ordered names and lengths before publishing anything.
inline bool stream(const Tree& tree, const Path& root, const Path& copy, string& checksum) {
  std::vector<uint8_t> buffer(128 * 1024);
  Sha256 sum;
  for (const auto& [name, e] : tree.files) {
    add(sum, name);
    add(sum, e.dir ? "dir" : std::to_string(e.size));
    if (e.dir) {
      if (!copy.empty() && mkdir((copy / name).c_str(), 0700)) return false;
      continue;
    }
    File in(open((root / name).c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat s{};
    if (in.fd < 0 || fstat(in.fd, &s) || !S_ISREG(s.st_mode) || uint64_t(s.st_size) != e.size) return false;
    File out(copy.empty() ? -1 : open((copy / name).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (!copy.empty() && out.fd < 0) return false;
    uint64_t left = e.size;
    while (left) {
      ssize_t n = read(in.fd, buffer.data(), std::min<uint64_t>(left, buffer.size()));
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      sum.update(buffer.data(), n);
      if (out.fd >= 0 && !write_bytes(out.fd, buffer.data(), n)) return false;
      left -= n;
    }
    if (out.fd >= 0 && !out.finish()) return false;
  }
  if (!copy.empty()) {
    // Stamp slot directories after their last file. Continue sorts by this time.
    for (auto it = tree.files.rbegin(); it != tree.files.rend(); ++it) {
      const auto& [name, e] = *it;
      timespec times[] = {{0, UTIME_OMIT}, e.time};
      const Path path = copy / name;
      if (utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW) ||
          (e.dir && !sync_directory(path))) return false;
    }
  }
  checksum = digest(sum);
  return true;
}

inline bool marker(const Path& path, const string& value, bool create) {
  if (create) {
    File out(open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (out.fd < 0 || !write_bytes(out.fd, reinterpret_cast<const uint8_t*>(value.data()), value.size()) ||
        !out.finish()) return false;
  }
  File in(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  struct stat s{};
  string content(value.size(), ' ');
  return in.fd >= 0 && !fstat(in.fd, &s) && S_ISREG(s.st_mode) && size_t(s.st_size) == value.size() &&
         read(in.fd, content.data(), content.size()) == ssize_t(content.size()) && content == value;
}

inline bool ensure(const Path& dir) {
  return directory(dir) || (missing(dir) && !mkdir(dir.c_str(), 0700));
}

inline bool clear_work(const Path& work) {
  if (missing(work)) return true;
  if (!directory(work)) return false;
  if (!marker(work / "owner", "Okarina transfer v1", false)) return rmdir(work.c_str()) == 0;
  std::error_code ec;
  fs::remove_all(work, ec);
  return !ec;
}

inline Result io_error() {
  return errno == ENOSPC || errno == EDQUOT ? Result::space : Result::storage;
}

// Do not replace unrelated files in a folder that happens to have the
// backup name. A missing checksum or missing data is still an occupied target.
inline bool archive_files(const Path& archive, string& identity) {
  if (missing(archive)) return true;
  identity = resume_state::identity(archive, true);
  if (identity.empty()) return false;
  std::error_code ec;
  fs::directory_iterator it(archive, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const auto& file = it->path();
    if (file.filename() == "data") {
      if (!directory(file)) return false;
    } else if (file.filename() == "sha256") {
      string stamp = resume_state::identity(file, false);
      if (stamp.empty()) return false;
      identity += ":" + stamp;
    } else return false;
  }
  return !ec;
}

inline Result transfer(const Transfer& job, bool states, const string& action, const string& pin, Plan& plan) {
  const bool backup = action == "backup", restore = action == "restore";
  const Location& active = job.active;
  const Location origin = action == "copy" ? Location{job.other, active.saves} : active;
  if (!backup && !restore && (action != "copy" || origin.root == active.root)) return Result::storage;
  if (!job.connected() || !recover_live(active) || !recover_live(origin)) return Result::storage;
  if (!states && (!missing(active.root / active.saves / "savedata.undo") ||
                  !missing(origin.root / origin.saves / "savedata.undo"))) return Result::busy;
  const Path archive = active.backup(states);
  if ((backup || restore) && !missing(archive.parent_path()) &&
      (!directory(archive.parent_path()) || !recover(archive))) return Result::storage;
  string manifest;
  if ((backup || restore) && !archive_files(archive, manifest)) return Result::incomplete;
  const Path from = restore ? archive / "data" : origin.live(states);
  const Path target = backup ? archive : active.live(states);
  const Path into = backup ? archive / "data" : target;
  if (!missing(target) && !directory(target)) return Result::storage;

  Tree src, dst;
  if (!src.read(from, states, true) || !dst.read(into, states, false)) return Result::incomplete;
  if (!src.summary.count) return restore && directory(archive) ? Result::incomplete : Result::empty;
  plan.source = src.summary;
  plan.target = dst.summary;
  if (backup && directory(archive)) plan.target.occupied = true;
  const string prefix = "Okarina v1 " + job.game + (states ? " states " : " saves ");
  Sha256 confirmation;
  for (const string& field : {prefix, action, from.string(), target.string(), src.identity, dst.identity, manifest})
    add(confirmation, field);
  plan.token = digest(confirmation);
  if (pin.empty()) return Result::ready;
  if (pin != plan.token) return Result::changed;

  if (!ensure(target.parent_path())) return io_error();
  File lock(open(target.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  if (lock.fd < 0 || flock(lock.fd, LOCK_EX | LOCK_NB)) return Result::busy;
  Path work = pending(target);
  if (!clear_work(work)) return Result::storage;
  struct statvfs space{};
  if (statvfs(target.parent_path().c_str(), &space)) return Result::storage;
  if (src.summary.bytes > uint64_t(space.f_bavail) * space.f_frsize) return Result::space;
  if (mkdir(work.c_str(), 0700)) return io_error();
  if (!marker(work / "owner", "Okarina transfer v1", true)) {
    const auto error = io_error();
    unlink((work / "owner").c_str());
    rmdir(work.c_str());
    return error;
  }

  const Path stage = work / "next", old = work / "previous";
  const Path data = backup ? stage / "data" : stage;
  auto prepare = [&]() {
    if (!ensure(stage) || !ensure(data)) return io_error();
    string written, checked;
    if (!stream(src, from, data, written)) return io_error();
    if (restore && !marker(archive / "sha256", prefix + written, false)) return Result::incomplete;
    Tree staged;
    if (!staged.read(data, states, true) || !stream(staged, data, {}, checked) || written != checked)
      return Result::incomplete;
    if (backup && !marker(stage / "sha256", prefix + written, true)) return io_error();
    if (states && !backup) {
      for (const auto& [name, entry] : staged.files) {
        if (entry.dir && slot(name) && !job.compatible((data / name).string())) return Result::incompatible;
      }
    }
    // Persist the staging directory and its owner before moving the old
    // target into it. The parent of a new backup may itself be new.
    if (!sync_directory(data) || (backup && !sync_directory(stage)) || !sync_directory(work) ||
        !sync_directory(target.parent_path()) || !sync_directory(active.root)) return io_error();
    Tree source_now, target_now;
    string manifest_now;
    if (!source_now.read(from, states, true) || source_now.identity != src.identity ||
        !target_now.read(into, states, false) || target_now.identity != dst.identity ||
        ((backup || restore) && (!archive_files(archive, manifest_now) || manifest_now != manifest)))
      return Result::changed;
    return job.connected() ? Result::ready : Result::storage;
  };
  Result result = prepare();
  if (result != Result::ready) {
    // A missing card also makes the state compatibility check fail.
    if (!job.connected()) return Result::storage;
    clear_work(work);
    return result;
  }

  if (!missing(target) && (rename(target.c_str(), old.c_str()) || !sync_directory(work) ||
                           !sync_directory(target.parent_path()))) {
    recover(target);
    return Result::storage;
  }
  if (rename(stage.c_str(), target.c_str())) {
    recover(target);
    return Result::storage;
  }
  if (!sync_directory(target.parent_path())) return Result::storage;
  clear_work(work);
  return Result::done;
}
}  // namespace progress
