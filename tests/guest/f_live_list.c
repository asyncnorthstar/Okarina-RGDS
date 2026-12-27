// frames: 2
#include "transfer_test.h"

// One page submitted twice. The first list guards the page. A store
// after the second flush changes its last colour and triggers a fault.
static void submit(uint32_t command) {
  volatile uint32_t* e = GSP_ENTRY(GSP_QUEUE[0]);
  e[0] = command; e[1] = DT_LINEAR; e[2] = 4096;
  for (uint32_t i = 3; i < 8; ++i) e[i] = 0;
  GSP_QUEUE[1] = 1;
  CHECK(gsp_trigger(dt_gsp) == 0);
}

void test_main(void) {
  dt_setup(1);
  vb_done = gsp_new_event();
  CHECK(vb_start_reader() == 0);
  CHECK(vb_wait(vb_done) == 0);   // frame 1 is measured
  volatile uint32_t* list = (volatile uint32_t*)DT_LINEAR;
  for (uint32_t i = 0; i < 1024; i += 2) {
    list[i] = 1;
    list[i + 1] = 0x000F0103;   // BLEND_COLOR
  }
  list[1023] = 0x000F0010;      // FINALIZE
  submit(5);   // FlushCacheRegions
  submit(1);   // ProcessCommandList
  submit(5);
  list[1020] = 0xA5;
  submit(1);
  PASS("live_list");
  for (;;) vb_wait(vb_done);
}
