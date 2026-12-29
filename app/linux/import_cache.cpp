// import_cache.h: the BananaOS import of the player's dump.
#include "import_cache.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#include "romsource.h"
#include "sha256.h"

namespace import_cache {

namespace {

// The stamp's first line; a stamp of another version is an import to redo.
constexpr const char kStampHead[] = "okarina-import 3";

// One line for the player: what is wrong in words, then romcore's detail. A detail that quotes
// hashes read from the dump ("expected <hex> got <hex>") is cut there, as app/jni/import.cpp
// cuts it (no ROM-derived bytes in logs).
std::string words(const romcore::Check& c) {
  using romcore::Kind;
  const char* w = "";
  switch (c.kind) {
    case Kind::ok: w = "ok"; break;
    case Kind::unreadable: w = "the file cannot be read"; break;
    case Kind::cut_short: w = "the file is cut short"; break;
    case Kind::not_card: w = "not a 3DS card image (.cci or .3ds)"; break;
    case Kind::no_game: w = "the card image holds no game"; break;
    case Kind::foreign: w = "not Ocarina of Time 3D"; break;
    case Kind::encrypted: w = "an encrypted dump: Okarina needs a decrypted .cci or .3ds"; break;
    case Kind::revision: w = "a version of the game Okarina does not know"; break;
    case Kind::verif: w = "the dump is damaged"; break;
    case Kind::stopped: w = "the import was stopped"; break;
    case Kind::write: w = "the import could not be written"; break;
  }
  std::string d = c.detail;
  if (const size_t at = d.find(" expected "); at != std::string::npos) d.resize(at);
  for (char& ch : d)
    if (ch == '\n' || ch == '\r') ch = ' ';
  return d.empty() ? std::string(w) : std::string(w) + " (" + d + ")";
}

struct Source {
  uint64_t size = 0;
  std::string stamp;
  bool has_identity = false;
};

bool source_of(const std::string& path, Source* source) {
  struct stat st;
  if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
  source->has_identity = st.st_ino != 0 && (st.st_ctim.tv_sec || st.st_ctim.tv_nsec);
  source->size = uint64_t(st.st_size);
  // Encode the canonical path so even a newline cannot add a field to rom.txt.
  std::string header = std::string(kStampHead) + "\npath ";
  constexpr char hex[] = "0123456789abcdef";
  for (unsigned char b : path) {
    header += hex[b >> 4];
    header += hex[b & 15];
  }
  using std::to_string;
  source->stamp = header + "\nfile " + to_string(st.st_dev) + " " + to_string(st.st_ino) +
                  "\nsize " + to_string(st.st_size) +
                  "\nmtime " + to_string(st.st_mtim.tv_sec) + " " + to_string(st.st_mtim.tv_nsec) +
                  "\nctime " + to_string(st.st_ctim.tv_sec) + " " + to_string(st.st_ctim.tv_nsec) + "\n";
  return true;
}

// ASSUMPTION: On the listed file systems a replacement or rewrite changes
// device, inode or ctime. Remove a type if different contents can retain all
// three after restoring mtime. Always recheck on BananaOS exFAT cards.
bool reliable_metadata(const std::string& path) {
  struct statfs fs;
  if (statfs(path.c_str(), &fs) != 0) return false;
  switch (fs.f_type) {
    case EXT4_SUPER_MAGIC:
    case BTRFS_SUPER_MAGIC:
    case XFS_SUPER_MAGIC:
    case F2FS_SUPER_MAGIC:
    case TMPFS_MAGIC:
      return true;
    default:
      return false;
  }
}

// Hash only the ELF on a hit. Reject a size mismatch before reading file data.
bool elf_digest(const std::string& path, uint64_t* size, std::string* digest) {
  struct stat st;
  if (lstat(path.c_str(), &st) != 0) return false;
  if (!S_ISREG(st.st_mode) || st.st_size <= 0 || (*size && *size != uint64_t(st.st_size))) {
    errno = EINVAL;
    return false;
  }
  FILE* f = fopen(path.c_str(), "re");
  if (!f) return false;
  Sha256 hash;
  uint8_t buf[65536];
  uint64_t total = 0;
  while (const size_t n = fread(buf, 1, sizeof buf, f)) {
    hash.update(buf, n);
    total += n;
  }
  const bool ok = !ferror(f) && total == uint64_t(st.st_size);
  fclose(f);
  if (!ok) {
    errno = EIO;
    return false;
  }
  *size = total;
  constexpr char hex[] = "0123456789abcdef";
  digest->clear();
  for (uint8_t b : hash.digest()) {
    *digest += hex[b >> 4];
    *digest += hex[b & 15];
  }
  return true;
}

bool sync_fd_path(const std::string& path, int flags) {
  const int fd = open(path.c_str(), flags | O_CLOEXEC);
  if (fd < 0) return false;
  const bool ok = fsync(fd) == 0;
  close(fd);
  return ok;
}

// The stamp's fields; false when it is missing, of another version or malformed.
bool matches(const std::string& path, const Source& dump, const std::string& elf,
             uint64_t* off, uint64_t* size, bool* same_source) {
  FILE* f = fopen(path.c_str(), "re");
  if (f == nullptr) return false;
  std::string header(dump.stamp.size(), '\0');
  char expected[65] = "";
  unsigned long long o = 0, n = 0, bytes = 0;
  *same_source = fread(header.data(), 1, header.size(), f) == header.size() && header == dump.stamp;
  const bool ok = *same_source &&
                  fscanf(f, "romfs %llu %llu\nelf %llu %64[0-9a-f]", &o, &n, &bytes, expected) == 4 &&
                  n > 0 && bytes > 0 && strlen(expected) == 64 && fgetc(f) == '\n';
  fclose(f);
  if (!ok || o > dump.size || n > dump.size - o) return false;
  uint64_t length = bytes;
  std::string digest;
  if (!elf_digest(elf, &length, &digest) || digest != expected) return false;
  *off = o;
  *size = n;
  return true;
}

std::string spec(const std::string& rom, uint64_t off, uint64_t size) {
  return rom + ":" + std::to_string(off) + ":" + std::to_string(size);
}

}  // namespace

Result identify(const char* rom) {
  Result r;
  const romcore::Check c = romcore::identify(rom);
  if (c.kind != romcore::Kind::ok) {
    r.why = words(c);
    return r;
  }
  r.ok = true;
  r.build = c.build;
  r.region = c.region;
  return r;
}

Result prepare(const char* rom_in, const char* root, romcore::ProgressFn progress, void* ctx) {
  Result r;
  char abs[PATH_MAX];
  if (realpath(rom_in, abs) == nullptr) {
    r.why = std::string("the file cannot be read (") + strerror(errno) + ")";
    return r;
  }
  const std::string rom = abs;
  // The guest's --romfs is <file>:<offset>:<size>: a colon in the path would split it (exFAT
  // allows none; another file system might).
  if (rom.find(':') != std::string::npos) {
    r.why = "the dump's path holds a ':'; rename the file or its folder";
    return r;
  }
  romcore::PinnedRom source(rom.c_str());
  Source before;
  if (source.version.empty() || !source_of(rom, &before)) {
    r.why = "the file cannot be read (not a regular file)";
    return r;
  }
  const auto changed = [&] {
    if (!source.changed() && source.version == romcore::source_version(rom_in)) return false;
    r.why = "the dump changed while it was imported; start it again";
    return true;
  };
  if (changed()) return r;
  Result id = identify(source.path.c_str());
  if (!id.ok) return id;
  r.build = id.build;
  r.region = id.region;
  r.dir = std::string(root) + "/" + r.build;
  const std::string stamp = r.dir + "/rom.txt", elf = r.dir + "/code.elf";
  uint64_t off = 0, size = 0;
  bool same_source = false;
  const bool hit = matches(stamp, before, elf, &off, &size, &same_source);
  if (hit && before.has_identity && reliable_metadata(rom)) {
    if (changed()) return r;
    r.ok = r.reused = true;
    r.romfs = spec(rom, off, size);
    return r;
  }
  if (!hit) {
    if (mkdir(r.dir.c_str(), 0755) != 0 && errno != EEXIST) {
      r.why = "the import could not be written (" + r.dir + ": " + strerror(errno) + ")";
      return r;
    }
    // Discard a broken cache marker, but preserve a working import of another source.
    if (same_source && unlink(stamp.c_str()) != 0 && errno != ENOENT) {
      r.why = "the import could not be written (" + stamp + ": " + strerror(errno) + ")";
      return r;
    }
  }
  const romcore::Check c = romcore::check(source.path.c_str(), progress, ctx);
  if (c.kind != romcore::Kind::ok) {
    r.why = words(c);
    return r;
  }
  if (changed()) return r;
  if (c.build != r.build) {  // the file was replaced between the two reads
    r.why = "the dump changed while it was imported; start it again";
    return r;
  }
  // With weak metadata only the ELF can be reused. The checked dump
  // supplies the RomFS range even if the cached range looked valid.
  if (hit) {
    r.ok = r.reused = true;
    r.romfs = spec(rom, c.romfs_offset, c.romfs_size);
    return r;
  }
  // code.elf: written into a directory of its own, then renamed over the old one.
  const std::string part = r.dir + "/import.part";
  std::string err, digest;
  uint64_t length = 0;
  unlink((part + "/code.elf").c_str());
  rmdir(part.c_str());
  if (mkdir(part.c_str(), 0755) != 0) {
    r.why = "the import could not be written (" + part + ": " + strerror(errno) + ")";
    return r;
  }
  if (!romcore::write_code_elf(source.path.c_str(), part.c_str(), &err, &c.build) ||
      !sync_fd_path(part + "/code.elf", O_RDONLY) ||
      !elf_digest(part + "/code.elf", &length, &digest)) {
    if (err.empty()) err = strerror(errno);
    unlink((part + "/code.elf").c_str());
    rmdir(part.c_str());
    r.why = "the import could not be written (code.elf: " + err + ")";
    return r;
  }
  const std::string stamp_part = stamp + ".part";
  FILE* f = fopen(stamp_part.c_str(), "we");
  bool wrote = f != nullptr &&
               fprintf(f, "%sromfs %llu %llu\nelf %llu %s\nregion %s\n", before.stamp.c_str(),
                       (unsigned long long)c.romfs_offset,
                       (unsigned long long)c.romfs_size, (unsigned long long)length, digest.c_str(),
                       c.region.c_str()) > 0;
  if (f != nullptr) {
    wrote = fflush(f) == 0 && fsync(fileno(f)) == 0 && wrote;
    wrote = fclose(f) == 0 && wrote;
  }
  if (!wrote) {
    r.why = "the import could not be written (rom.txt: " + std::string(strerror(errno)) + ")";
  } else if (!changed() &&
             !romcore::publish_import(part + "/code.elf", elf, stamp_part, stamp, err)) {
    r.why = "the import could not be written (" + err + ")";
  }
  unlink(stamp_part.c_str());
  unlink((part + "/code.elf").c_str());
  rmdir(part.c_str());
  if (!r.why.empty()) return r;
  r.ok = true;
  r.romfs = spec(rom, c.romfs_offset, c.romfs_size);
  return r;
}

}  // namespace import_cache
