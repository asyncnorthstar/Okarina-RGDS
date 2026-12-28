// Exercise resident addresses through the live player, without a draw.
static void framebuffer_writes() {
  using namespace st;
  Session *s = session_open();
  TEST(s);
  constexpr uint32_t src = kLinear + 0x500000;
  std::vector<uint8_t> gray(kTopBytes, 123);
  unsigned frame = 0;
  auto check = [&](Frame &f, unsigned serial, uint8_t intensity) {
    auto record = f.record(frame);
    TEST(!boss::game_frame(s, record.data(), record.size(), frame));
    ++frame;
    boss::wait_game();
    TEST(session_screen_changes_of(s, 0) == serial);
    uint32_t rows, width, height;
    auto slot = boss::game_texture(0, &rows, &width, &height);
    TEST(slot && width == 480 && height == 800);
    auto *bgr = session_screen(s, 0, &rows);
    TEST(bgr && bgr[0] == intensity);
    auto *rgba = read_screen(0, slot - 1);
    for (unsigned y = 0; y < height; ++y)
      for (unsigned x = 0; x < width; ++x) {
        auto *p = bgr + 3 * (((height - 1 - y) / 2) * 240 + x / 2);
        TEST(rgba[0] == p[2] && rgba[1] == p[1] && rgba[2] == p[0]);
        rgba += 4;
      }
  };
  auto select = [&](Frame &f, uint32_t address) {
    f.gx({4, src, kLinear, 16, 0, 0, 8});
    f.fbinfo(true, address);
  };
  Frame initial;
  select(initial, kTopOut);
  check(initial, 1, 0);
  Frame memory;
  memory.memory_bytes(kTopOut, gray.data(), kTopBytes);
  memory.fbinfo(true);
  check(memory, 2, 123);
  Frame copy;
  std::fill(gray.begin(), gray.end(), 77);
  copy.memory_bytes(src, gray.data(), kTopBytes);
  copy.gx({4, src, kTopOut, kTopBytes, 0, 0, 8});
  copy.fbinfo(true);
  check(copy, 3, 77);
  Frame partial;
  uint8_t channels[] = {11, 22, 33, 44};
  partial.memory_bytes(kTopOut + 721, channels, sizeof channels);
  partial.fbinfo(true);
  check(partial, 4, 77);
  Frame other;
  select(other, kTopOut2);
  check(other, 5, 0);
  Frame hidden;
  std::fill(gray.begin(), gray.end(), 91);
  hidden.memory_bytes(src, gray.data(), 192);
  hidden.gx({4, src, kTopOut, 192, 6, 0x10006, 12});
  hidden.fbinfo(true, kTopOut2);
  check(hidden, 5, 0);
  Frame back;
  select(back, kTopOut);
  check(back, 6, 91);
  session_close(s);
}

static void check_draw_patch(Session *s) {
  using namespace st;
  // Patch a red draw in the same record, before normal submission.
  // Guest BGR memory still holds black outside the four written bytes.
  Frame patch;
  List l;
  l.w = draw_setup();
  l.put(0x104, 0);
  l.draw();
  l.put(0x111, 1);
  l.put(0x010, 0x12345678);
  patch.list(kLinear, l.w);
  display_quad(patch);
  uint8_t channels[] = {51, 52, 53, 54};
  patch.memory_bytes(kBottomOut, channels, sizeof channels);
  patch.fbinfo(true);
  auto bytes = patch.record(5);
  TEST(!boss::game_frame(s, bytes.data(), bytes.size(), 5));
  boss::wait_game();
  auto pixels = read_screen(1, 0);
  for (int y = 0; y < PanelHeight(1); ++y)
    for (int x = 0; x < PanelWidth(1); ++x) {
      bool first = y >= PanelHeight(1) - 2;
      TEST(pixels[0] == (first && x < 2 ? 53 : 255));
      TEST(pixels[1] == (first && x < 2 ? 52 : 0));
      TEST(pixels[2] == (first && x < 4 ? (x < 2 ? 51 : 54) : 0));
      pixels += 4;
    }
}
