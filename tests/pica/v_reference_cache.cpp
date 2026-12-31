// Exercise the real compiler as well as the preflight cache format.
#include "pica_test.h"
#include "reference.h"
#include "reference-cache.h"
#include <filesystem>
#include <sys/stat.h>
#include <sys/wait.h>

namespace fs = std::filesystem;
using namespace reference;

int main() {
  char dir[] = "/tmp/pica-shaders.XXXXXX";
  CHECK(mkdtemp(dir));
  CHECK(!setenv("PREFLIGHT_SHADER_CACHE", dir, 1));
  CHECK(!unsetenv("CI"));
  CHECK(!setenv("PREFLIGHT_GLSLANG_ID", "test compiler", 1));
  const std::string source = "#version 450\nvoid main() {}\n";
  auto vertex = compile(source, true);
  CHECK(!vertex.empty());
  auto first = fs::directory_iterator(dir);
  CHECK(first != fs::directory_iterator{});
  fs::path file = first->path();
  CHECK(file.extension() == ".spv");
  struct stat before, after;
  CHECK(!stat(file.c_str(), &before));
  CHECK(compile(source, true) == vertex);
  CHECK(!stat(file.c_str(), &after) && before.st_ino == after.st_ino);
  CHECK(compile(source, false) != vertex);
  CHECK(compile(source + "// another input\n", true) == vertex);
  CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 3);

  // A changed flag, compiler or source invalidates the key.
  const char* args[] = {"glslangValidator", "-V", nullptr};
  const char* other[] = {"glslangValidator", "-G", nullptr};
  const std::string id = "test compiler";
  auto key = cache::key(id, args, source);
  CHECK(cache::key(id, other, source) != key);
  CHECK(cache::key(id + "x", args, source) != key);
  CHECK(!unsetenv("PREFLIGHT_GLSLANG_ID"));
  CHECK(cache::Entry(args, source).path.empty());
  CHECK(!setenv("PREFLIGHT_GLSLANG_ID", id.c_str(), 1));

  // Substituting another entry or truncating the file must trigger a rebuild.
  cache::Entry wrong(args, "other shader");
  wrong.write(vertex);
  fs::rename(wrong.path, file);
  CHECK(!stat(file.c_str(), &before));
  CHECK(compile(source, true) == vertex);
  CHECK(!stat(file.c_str(), &after) && before.st_ino != after.st_ino);
  fs::resize_file(file, 64);
  CHECK(compile(source, true) == vertex && fs::file_size(file) > 64);

  // A local opt-out and a CI run both bypass the cache, even on a miss.
  fs::remove(file);
  CHECK(!setenv("CI", "true", 1));
  CHECK(cache::Entry(args, source).path.empty());
  CHECK(compile(source, true) == vertex && !fs::exists(file));
  CHECK(!unsetenv("CI") && !setenv("PREFLIGHT_SHADER_CACHE", "0", 1));
  CHECK(cache::Entry(args, source).path.empty());
  CHECK(compile(source, true) == vertex && !fs::exists(file));

  // Racing publishers leave a complete entry and no work files.
  pid_t child = fork();
  CHECK(child >= 0);
  for (int i = 0; i < 10; ++i) {
    wrong.write(vertex);
    CHECK(wrong.read() == vertex);
  }
  if (!child) _exit(0);
  int status;
  CHECK(waitpid(child, &status, 0) == child && !status);
  CHECK(fs::remove_all(dir) == 4);
  return pass("reference_cache");
}
