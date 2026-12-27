// expect-stop: DSP input 4: buffer at physical 0x2bf82000 of 160 samples is not in guest memory
#include "dsp_mix_test.h"

// Subtracting the mapping offset alone would reach the mapped TLS area.
// The mixer must first check the physical range of the entire buffer.
void test_main(void) {
  dv_setup();
  dm_start(4, 0x2BF82000u, 160, DM_PCM16, 0, 0, 0, 0, DV_F32_1);
  dv_frame();
  PASS("dsp_mix_fcram");
}
