// save-file: oot3ds save 052
#include "save_test.h"
void test_main(void) {   // 4 bytes inside the 16-byte file, 4 beyond
  static uint8_t path[32];
  static uint8_t buf[8];
  const uint32_t fs = sv_session();
  sv_open_file(fs, sv_save_archive(fs), 1, 4, path, sv_utf16(path, 0, "/read.bin"));
  uint32_t* cmd = t_cmd();
  const uint32_t file = cmd[3];
  for (unsigned i = 0; i < sizeof buf; ++i) buf[i] = 0x55;
  cmd[0] = 0x080200C2u; cmd[1] = 12; cmd[2] = 0; cmd[3] = 8; cmd[4] = (8u << 4) | 0xC;
  cmd[5] = (uint32_t)buf;
  sv_send(file);
  CHECK(cmd[0] == 0x08020080u && cmd[1] == 0 && cmd[2] == 4);
  CHECK(buf[0] == '0' && buf[1] == '5' && buf[2] == '2' && buf[3] == '\n');
  for (unsigned i = 4; i < sizeof buf; ++i) CHECK(buf[i] == 0x55);
  cmd[0] = 0x080200C2u; cmd[1] = 16; cmd[2] = 0; cmd[3] = 8; cmd[4] = (8u << 4) | 0xC;
  cmd[5] = (uint32_t)buf;
  sv_send(file);
  CHECK(cmd[0] == 0x08020080u && cmd[1] == 0 && cmd[2] == 0 && buf[0] == '0');
  PASS("fs_save_read_end");
}
