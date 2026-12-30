// Bind all phases of an import to one open file on Linux and Android.
#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string>

namespace romcore {

inline std::string source_version(const struct stat& s) {
  if (!S_ISREG(s.st_mode)) return {};
  using std::to_string;
  return to_string(s.st_dev) + ":" + to_string(s.st_ino) + ":" + to_string(s.st_size) +
         ":" + to_string(s.st_mtim.tv_sec) + ":" + to_string(s.st_mtim.tv_nsec) +
         ":" + to_string(s.st_ctim.tv_sec) + ":" + to_string(s.st_ctim.tv_nsec);
}

inline std::string source_version(const char* path) {
  struct stat s;
  return ::stat(path, &s) == 0 ? source_version(s) : std::string{};
}

inline std::string source_version(int fd) {
  struct stat s;
  return ::fstat(fd, &s) == 0 ? source_version(s) : std::string{};
}

class PinnedRom {
  const int fd;
  const std::string original;

 public:
  const std::string path, version;

  explicit PinnedRom(const char* name)
      : fd(::open(name, O_RDONLY | O_CLOEXEC)), original(name),
        path("/proc/self/fd/" + std::to_string(fd)), version(source_version(path.c_str())) {}
  // A document provider grants access to the open file only. Do not
  // resolve a path or reopen the file through /proc for this source.
  explicit PinnedRom(int borrowed)
      : fd(::fcntl(borrowed, F_DUPFD_CLOEXEC, 0)), version(source_version(fd)) {}
  PinnedRom(const PinnedRom&) = delete;
  ~PinnedRom() { if (fd >= 0) ::close(fd); }

  // Readers run sequentially and seek to explicit offsets. Each owns its
  // stream and closes it before the next reader uses the shared offset.
  std::FILE* reader() const {
    if (version.empty()) {
      errno = EINVAL;
      return nullptr;
    }
    if (::lseek(fd, 0, SEEK_SET) < 0) return nullptr;
    const int copy = ::fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) return nullptr;
    std::FILE* file = ::fdopen(copy, "rb");
    if (!file) ::close(copy);
    return file;
  }

  bool changed() const {
    if (path.empty()) return version.empty() || version != source_version(fd);
    return version.empty() || version != source_version(path.c_str()) ||
           version != source_version(original.c_str());
  }
};

// Publish the synced ELF and its companion (RomFS or Linux cache stamp).
// On failure restore any previous pair. The caller removes staging files.
bool publish_import(const std::filesystem::path& elf_part, const std::filesystem::path& elf,
                    const std::filesystem::path& other_part, const std::filesystem::path& other,
                    std::string& err);

}  // namespace romcore
