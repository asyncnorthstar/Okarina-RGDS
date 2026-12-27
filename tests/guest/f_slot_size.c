// frames: 4
#include "transfer_test.h"

// At the boundary the second frame fits exactly. The third outgrows
// the slot only when the final FBINFO is appended. Without a boundary
// both must fit in the guest's growable recording buffer.
static void flush(uint32_t bytes) {
  uint32_t* cmd = t_cmd();
  cmd[0] = 0x00080082; cmd[1] = DT_LINEAR; cmd[2] = bytes;
  cmd[3] = 0; cmd[4] = 0xFFFF8001u;
  struct Regs r = {{dt_gsp, 0, 0, 0, 0, 0}};
  svc_call(0x32, &r);
  CHECK(!r.r[0] && !cmd[1]);
}

void test_main(void) {
  struct Regs l = {{0x10003, 0, 0, 8u << 20, 3, 0}};
  svc_call(0x01, &l);
  CHECK(!l.r[0] && l.r[1] == DT_LINEAR);
  dt_gsp = gsp_session();
  gsp_acquire(dt_gsp, 0, 0, 0xFFFF8001u);
  vb_relay = gsp_new_event();
  gsp_map(gsp_register(dt_gsp, 1, 0, vb_relay));
  vb_done = gsp_new_event();
  CHECK(!vb_start_reader());
  // Slot header, frame header, MEMORY header and FBINFO, in bytes.
  const uint32_t limit = (8u << 20) - 64 - 16 - 16 - 136;
  for (uint32_t frame = 0; frame < 3; ++frame) {
    *(volatile uint32_t*)DT_LINEAR = frame;
    flush(frame == 0 ? 128 : frame == 1 ? limit : limit + 4);
    CHECK(!vb_wait(vb_done));
  }
  PASS("slot_size");
  for (;;) vb_wait(vb_done);
}
