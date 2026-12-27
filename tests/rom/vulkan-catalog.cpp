// Print the same key as the host's catalog.json for each device job.
#include "native.h"
#include <map>

int main(int argc, char **argv) {
  TEST(argc == 1 || (argc == 2 && !strcmp(argv[1], "float")));
  const BootRecipe *recipes;
  unsigned count = build_catalog(&recipes, argc == 1);
  std::map<unsigned long long, int *> programs;
  for (unsigned i = 0; i < count; ++i) {
    const auto &r = recipes[i];
    const auto &s = r.state;
    unsigned long long hash = 0xcbf29ce484222325ULL;
    for (auto p = r.fragment; *p; ++p)
      hash = (hash ^ static_cast<unsigned char>(*p)) * 0x100000001b3ULL;
    // Every layout and fixed state of this material must see the same
    // program slot. A different material starts with its own empty slot.
    TEST(r.vertex == recipes[0].vertex && r.program);
    auto [slot, first] = programs.emplace(hash, r.program);
    if (first) {
      TEST(!*r.program);
      *r.program = int(i + 1);
    } else {
      TEST(slot->second == r.program && *r.program);
    }
    printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %016llx\n",
           s.mode, s.cull, s.depth, s.write, s.blend, s.sr, s.dr, s.sa, s.da,
           s.eq, s.ae, s.mask, r.packed, hash);
  }
  // The white-intensity alternative in USA Rev 1 adds two jobs after the
  // ranked list, with and without depth writes. Both share one program.
  TEST(append_intensity_jobs(&recipes) == count + 2);
  const auto &a = recipes[count], &b = recipes[count + 1];
  TEST(a.program == b.program && !*a.program && a.state.write != b.state.write);
  TEST(!a.packed && !b.packed && a.vertex == b.vertex);
  for (const auto &[hash, slot] : programs) TEST(slot != a.program);
  const int alternate = int(count + 1);
  *a.program = alternate;
  release_catalog();
  int bases = 0;
  for (unsigned i = 1; i <= count; ++i)
    if (intensity_program(int(i))) {
      TEST(intensity_program(int(i)) == alternate);
      ++bases;
    }
  TEST(bases == 1);
  reset_intensity_programs();
  for (unsigned i = 1; i <= count; ++i) TEST(!intensity_program(int(i)));
}
