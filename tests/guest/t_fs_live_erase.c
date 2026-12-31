#include "save_test.h"
#include "vblank_test.h"

// state_live.sh restores the confirmation after the first erase has committed.
static void commit(uint32_t fs, uint32_t archive) {
  static volatile uint8_t in, out;
  uint32_t* cmd = t_cmd();
  cmd[0] = 0x080D0144u; cmd[1] = archive; cmd[2] = 0; cmd[3] = 0; cmd[4] = 1; cmd[5] = 1;
  cmd[6] = 0x1A; cmd[7] = (uint32_t)&in; cmd[8] = 0x1C; cmd[9] = (uint32_t)&out;
  sv_send(fs);
  CHECK(cmd[1] == 0);
}

void test_main(void) {
  static uint8_t path[32];
  const uint32_t bytes = sv_utf16(path, 0, "/save00.bin");
  const uint32_t fs = sv_session(), archive = sv_save_archive(fs);
  sv_open_file(fs, archive, 6, 4, path, bytes);
  uint32_t* cmd = t_cmd();
  CHECK(cmd[1] == 0);
  struct Regs h = {{cmd[3], 0, 0, 0, 0, 0}};
  cmd[0] = 0x08080000u;
  sv_send(h.r[0]);
  svc_call(0x23, &h);
  commit(fs, archive);
  vb_setup(1);
  // Two frames let the player save again after restoring the old menu.
  for (int i = 0; i < 2; ++i) {
    struct Regs wait = {{1000000000, (uint32_t)&vb_relay, 1, 0, 0, 0}};
    svc_call(0x25, &wait);
    CHECK(wait.r[0] == 0);
  }
  cmd[0] = 0x08040142u; cmd[1] = 0; cmd[2] = archive; cmd[3] = 0; cmd[4] = 4; cmd[5] = bytes;
  cmd[6] = (bytes << 14) | 2; cmd[7] = (uint32_t)path;
  sv_send(fs);
  CHECK(cmd[0] == 0x08040040u && cmd[1] == 0);
  commit(fs, archive);
  sv_close_archive(fs, archive);
  CHECK(cmd[1] == 0);
  PASS("fs_live_erase");
}
