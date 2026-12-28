// Standalone host replay from the first frame of the encounter.
#include "catalogue.h"
#include "fight.h"
#include "png.h"
#include "reference.h"
#include "replay.h"
#include "scene.h"
#include <vector>

int main(int argc, char **argv) {
  TEST(argc == 4);
  reference::pair_log = observe;
  uint32_t first;
  Session *session = session_open_state(argv[1], &first);
  TEST(session && first == FightFirst);
  FILE *data = fopen(argv[2], "rb"), *index = fopen(argv[3], "rb");
  TEST(data && index && !fseek(index, 16 * (first + 1), SEEK_SET));
  std::vector<uint8_t> bytes;
  std::vector<uint8_t> shown(400 * 240 * 4);
  for (unsigned k = first; k <= FightLast; ++k) {
    uint32_t h[4];
    TEST(fread(h, sizeof h, 1, index) && h[0] == k && h[1] >= 16 &&
         h[1] <= (8u << 20));
    TEST(!fseeko(data, (uint64_t(h[3]) << 32) + h[2], SEEK_SET));
    bytes.resize(h[1]);
    TEST(fread(bytes.data(), bytes.size(), 1, data));
    if (session_frame(session, bytes.data(), bytes.size(), k, nullptr)) {
      fprintf(stderr, "pica: STOP %u %s\n", k, session_line(session));
      return 1;
    }
    if (!session_screen_loaded(session, 0) || !session_screen_loaded(session, 1))
      continue;
    uint32_t crc[2];
    for (int i = 0; i < 2; ++i) {
      uint32_t rows;
      auto *pixels = session_screen(session, i, &rows);
      TEST(pixels && rows == (i ? 320u : 400u));
      screen_shown(pixels, rows, shown.data());
      crc[i] = png::crc32(shown.data(), size_t(rows) * 240 * 4);
    }
    printf("frame %u top %08X bottom %08X\n", k, crc[0], crc[1]);
  }
  TEST(fgetc(index) == EOF && !ferror(index));
  TEST(!fclose(data) && !fclose(index));
  session_close(session);
  TEST(!pairs.empty());
  for (auto &[key, count] : pairs) {
    auto [vertex, instances, fragment] = key;
    printf("pair %016llx instances %u fragment %016llx uses %llu\n",
           (unsigned long long)vertex, instances, (unsigned long long)fragment,
           (unsigned long long)count);
  }
  TEST(!fflush(stdout));
}
