// Bind the path-based readers to one open file on Linux and Android. Reopening
// /proc/self/fd/N gives each reader its own seek position on the pinned inode.
#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>

namespace romcore {

inline std::string source_version(const char* path) {
  struct stat s;
  if (::stat(path, &s) != 0 || !S_ISREG(s.st_mode)) return {};
  using std::to_string;
  return to_string(s.st_dev) + ":" + to_string(s.st_ino) + ":" + to_string(s.st_size) +
         ":" + to_string(s.st_mtim.tv_sec) + ":" + to_string(s.st_mtim.tv_nsec) +
         ":" + to_string(s.st_ctim.tv_sec) + ":" + to_string(s.st_ctim.tv_nsec);
}

class PinnedRom {
  const int fd;
  const std::string original;

 public:
  const std::string path, version;

  explicit PinnedRom(const char* name)
      : fd(::open(name, O_RDONLY | O_CLOEXEC)), original(name),
        path("/proc/self/fd/" + std::to_string(fd)), version(source_version(path.c_str())) {}
  PinnedRom(const PinnedRom&) = delete;
  ~PinnedRom() { if (fd >= 0) ::close(fd); }

  bool changed() const {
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
