// save-file: handles
#include "save_test.h"

static uint32_t open_read(uint32_t fs, uint32_t archive) {
  static uint8_t path[32];
  sv_open_file(fs, archive, 1, 4, path, sv_utf16(path, 0, "/read.bin"));
  CHECK(t_cmd()[0] == 0x08020042u && t_cmd()[1] == 0 && t_cmd()[3] != 0);
  return t_cmd()[3];
}

static void release(uint32_t handle) {
  struct Regs h = {{handle}};
  svc_call(0x23, &h);
  CHECK(h.r[0] == 0);
}

static void check_read(uint32_t file) {
  static char byte;
  byte = 0;
  uint32_t* cmd = t_cmd();
  cmd[0] = 0x080200C2u; cmd[1] = 0; cmd[2] = 0; cmd[3] = 1;
  cmd[4] = (1u << 4) | 0xC; cmd[5] = (uint32_t)&byte;
  sv_send(file);
  CHECK(cmd[0] == 0x08020080u && cmd[1] == 0 && cmd[2] == 1 && byte == 'h');
}

void test_main(void) {
  const uint32_t fs = sv_session();
  const uint32_t archive = sv_save_archive(fs);

  // run-one.sh limits the host to 64 descriptors. Only CloseHandle ends these sessions.
  for (uint32_t i = 0; i < 128; ++i) release(open_read(fs, archive));

  const uint32_t first = open_read(fs, archive);
  struct Regs dup = {{0, first}};
  svc_call(0x27, &dup);
  CHECK(dup.r[0] == 0 && dup.r[1] != first);
  release(first);
  check_read(dup.r[1]);
  release(dup.r[1]);

  // A new open can reuse the descriptor before the closed session loses its last handle.
  const uint32_t closed = open_read(fs, archive);
  t_cmd()[0] = 0x08080000u;
  sv_send(closed);
  CHECK(t_cmd()[0] == 0x08080040u && t_cmd()[1] == 0);
  const uint32_t next = open_read(fs, archive);
  release(closed);
  check_read(next);
  release(next);
  sv_close_archive(fs, archive);
  CHECK(t_cmd()[1] == 0);
  PASS("fs_save_handles");
}
