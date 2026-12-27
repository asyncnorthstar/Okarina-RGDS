// frames: 8
#include "cfg_test.h"
#include "dma_test.h"

// --measure's second line, "guest: MEASURE faults ...",
// counts the write faults' shape and the re-guard (capture.cpp, FaultShape). Under --capture
// --measure 1 (tests/guest/run.sh) each frame has a line, and this program writes a known pattern
// of heap pages P0..P7 (0x1000 bytes each, 0x14000000 + 0x1000 * n). A RequestDMA compares
// dirty pages. The first changed page stays writable if it also changed first at the previous
// DMA. A store of the original zero still faults on a protected page but leaves it unchanged.
//   frame 0: the first compare guards P0..P7 (not in a window).
//   frame 1: write P0, P1: the fault on P0 unguards P0..P7 (the fault ahead stops at the end of
//            the heap), so P1 does not fault; DMA (compare: P0..P7 guarded in one call of eight
//            pages); write P0 again (a re-fault, again P0..P7) and P4. Faults 2, distinct 1,
//            re-faults 1, adjacent 0, hot 0. Guard calls 1, pages 8, multi-page 1, bridgeable 0.
//   frame 2: DMA first (compare: P0..P7 guarded again, one call of 8 pages); write P4 (the fault
//            unguards P4..P7), P0 (P0..P3, the run stops at the unguarded P4), P2 (no fault); DMA
//            (compare: P0..P7 dirty, guarded in one call of 8 pages). Faults 2, distinct 2,
//            re-faults 0, adjacent 0, hot 1 (P0, as in frame 1). Guard calls 2, pages 16.
//   frame 3: nothing written: no faults, and a DMA that compares no page.
//   frame 4: three changes of P3. The first DMA guards P3..P7, the second guards only P4..P7,
//            the third still sees P3 without another fault.
//   frame 5: P3 changes twice more across the frame boundary, without faults or guard calls.
//   frame 6: P1 changes before P3. Guard P1..P3, then another write to P3 faults (P3..P7).
//   frame 7: P3 changes first again. Guard P4..P7. A DMA with no change guards P3 alone,
//            so writing P3 once more faults and the last DMA guards P3..P7.
#define HEAP ((volatile uint8_t*)DT_LINEAR)
#define PAGE(n) (HEAP + 0x1000 * (n))

static void dma_wait(void) {
  dma_entry(GSP_QUEUE[0], DT_LINEAR, DT_VRAM + 0x100, 0x40, 0);
  GSP_QUEUE[1] = 1;
  CHECK(gsp_trigger(dt_gsp) == 0);
  CHECK(vb_wait(vb_done) == 0);                       // the idle that delivers the DMA's end
}
static void idle(void) { CHECK(vb_wait(vb_done) == 0); }   // the idle that raises the VBlank pair

void test_main(void) {
  dt_setup(1);
  struct Regs more = {{0x10003, 0, 0, 0x6000, 3, 0}};   // P2..P7
  svc_call(0x01, &more);
  vb_done = gsp_new_event();
  CHECK(vb_start_reader() == 0);
  for (uint32_t n = 0; n < 8; ++n) PAGE(n)[0] = (uint8_t)(n + 1);
  dma_wait();                                         // frame 0: P0..P7 compared and guarded
  idle();
  PAGE(0)[1] = 0; PAGE(1)[1] = 1;                     // frame 1: P1 changes first
  dma_wait();
  PAGE(0)[2] = 2; PAGE(4)[2] = 2;
  idle();
  dma_wait();                                         // frame 2
  PAGE(4)[3] = 3; PAGE(0)[3] = 0; PAGE(2)[3] = 3;     // P2 changes first in address order
  dma_wait();
  idle();
  dma_wait();                                         // frame 3
  idle();
  PAGE(3)[4] = 4; dma_wait();                         // frame 4
  PAGE(3)[5] = 5; dma_wait();
  PAGE(3)[6] = 6; dma_wait();
  idle();
  PAGE(3)[7] = 7; dma_wait();                         // frame 5
  PAGE(3)[8] = 8; dma_wait();
  idle();
  PAGE(1)[9] = 9; PAGE(3)[9] = 9; dma_wait();         // frame 6
  PAGE(3)[10] = 10; dma_wait();
  idle();
  PAGE(3)[11] = 11; dma_wait();                       // frame 7
  dma_wait();
  PAGE(3)[12] = 12; dma_wait();
  idle();
  PASS("measure_shape");
  for (;;) vb_wait(vb_done);                          // the next idle is the END
}
