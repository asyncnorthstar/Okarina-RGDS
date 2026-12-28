// The player's dump on BananaOS: the first start from the menu
// imports it into a cache on the card, later starts reuse that. The checks are romcore's
// (romtool/src/romcore.h), the same the Android app's import runs (app/jni/import.cpp): a
// decrypted NCSD of one of the three known builds (D52), named by its .code hash (D62).
//
// Unlike Android's import the RomFS is not copied: the guest reads it from the dump itself
// (--romfs <dump>:<offset>:<size>), so the cache holds only what the dump does not:
//   <root>/<build>/code.elf   romtool elf's image of the dump's .code (the guest's --image)
//   <root>/<build>/rom.txt    the stamp: canonical path, device, inode, size, mtime, ctime,
//                             RomFS range, ELF size and SHA-256. Written last by rename.
//                             A missing stamp forces a new import.
// <root>/<build> is also the run's --files directory (saves, shader caches, logs of the core).
// BananaOS's /data is exFAT: no symlinks or hard links are made, only files and renames.
#ifndef APP_LINUX_IMPORT_CACHE_H
#define APP_LINUX_IMPORT_CACHE_H

#include <stdint.h>

#include <string>

#include "romcore.h"

namespace import_cache {

struct Result {
  bool ok = false;
  bool reused = false;   // reused the verified ELF
  std::string build;     // D62 identifier (64 hex digits)
  std::string region;    // USA, EUR or JPN
  std::string dir;       // <root>/<build>
  std::string romfs;     // "<absolute dump path>:<offset>:<size>", both decimal (cli.h)
  std::string why;       // a refusal, one line in a player's words
};

// The build of `rom` by its headers alone (romcore::identify): milliseconds for any dump, for
// BananaOS's pick hook (it must answer within 3 s). ok with build and region, or why.
Result identify(const char* rom);

// The cache of `rom` under `root` (which must exist): reuse the verified ELF only for a
// matching source stamp. On file systems without reliable identity and change times,
// check the whole dump even on a hit. On a miss, check the dump and write both files.
// `progress` as romcore's. Refuse changes detected during import.
Result prepare(const char* rom, const char* root, romcore::ProgressFn progress = nullptr,
               void* ctx = nullptr);

}  // namespace import_cache

#endif  // APP_LINUX_IMPORT_CACHE_H
