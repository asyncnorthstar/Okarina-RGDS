#include "dsp_mix_test.h"

// The mixer on DSP ADPCM voices (ledgers A271, A274, A275). Input 2 plays a tone our
// own encoder made (tests/guest/dsp_mix.py, from the decoding rule in docs/reference/DSP (File
// Format) - Retro Modding Wiki.html) with our own eight coefficient pairs: 1000 samples in the
// embedded buffer, then 210 looping ones in a queued buffer whose ADPCM data carries the
// history the first one ends with. Rate 1.25, gains left 0.75, right 0.5. tests/run.sh compares
// the --audio-out file with dsp_mix.py's model (model_adpcm) of these 10 frames.
void test_main(void) {
  dv_setup();
  dm_copy(0x14002000u, kAdpcm1, sizeof kAdpcm1);
  dm_copy(0x14003000u, kAdpcm2, sizeof kAdpcm2);
  // The coefficients (structure 4, dirty bit 2, as the game's 0x004A0148 writes them).
  volatile uint8_t* co = DV_COEFF(dv_area(), 2);
  for (uint32_t k = 0; k < 16; ++k) dv_w16(co + 2 * k, (uint16_t)kCoefs[k]);
  dm_start(2, 0x20002000u, ADPCM1_SAMPLES, DM_ADPCM, 1, ADPCM1_HEADER, 0, 0, DM_F32_125);
  volatile uint8_t* c = DV_CONFIG(dv_area(), 2);
  dv_dirty(c, DV_COEFFS);
  static const uint32_t g[12] = {DM_F32_THREEQ, DV_F32_HALF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  dm_gains(c, g);
  // The queued buffer (0x004BACC4): slot 0, id 2, looping, ADPCM data given (+14).
  volatile uint8_t* b = c + 76;
  dv_w32s(b, 0x20003000u);
  dv_w32s(b + 4, ADPCM2_SAMPLES);
  b[8] = ADPCM2_HEADER;
  b[9] = 0;
  dv_w16(b + 10, (uint16_t)ADPCM2_HIST1);
  dv_w16(b + 12, (uint16_t)ADPCM2_HIST2);
  b[14] = 1;
  b[15] = 1;
  dv_w16(b + 16, 2);
  dv_w16(c + 74, 1);
  dv_dirty(c, DV_QUEUE);
  // Input 3 starts with two predictor products summing to 2^31. The second
  // block uses zero coefficients and the largest scale with both nibble signs.
  static const uint8_t edge[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0x1F, 0x87, 0x1F};
  dm_copy(0x14001000u, edge, sizeof edge);
  volatile uint8_t* scale = DV_COEFF(dv_area(), 3);
  for (uint32_t k = 0; k < 16; ++k) dv_w16(scale + 2 * k, k < 2 ? 0x8000 : 0);
  dm_start(3, 0x20001000u, 28, DM_ADPCM, 3, 0, -32768, -32768, DV_F32_1);
  volatile uint8_t* edge_config = DV_CONFIG(dv_area(), 3);
  dv_dirty(edge_config, DV_COEFFS);
  static const uint32_t right[12] = {0, DM_F32_QUARTER};
  dm_gains(edge_config, right);
  // Input 4 reaches position 225 at rate 225/160, but the last sample
  // requested is 223. The header for 224 is invalid until the next frame.
  static const uint8_t late[136] = {[128] = 0x80};
  dm_copy(0x14004000u, late, sizeof late);
  dm_start(4, 0x20004000u, 226, DM_ADPCM, 0, 0, 0, 0, 0x3FB40000u);
  // Input 5 at 1/256 decodes only one sample in frame 1. Its predictor
  // history differs from the previous audio sample, initially zero.
  static const uint8_t slow[8] = {0x0C, 0x14, 0xE2, 0xA1, 0x73};
  dm_copy(0x14005000u, slow, sizeof slow);
  dm_start(5, 0x20005000u, 14, DM_ADPCM, 1, 0x0C, 1024, -2048, 0x3B800000u);
  dm_gains(DV_CONFIG(dv_area(), 5), right);
  dv_frame();
  CHECK(dv_status_is(4, 1, 0, 1, 225, 1));
  *(volatile uint8_t*)0x14004080u = 0;
  for (uint32_t f = 2; f <= 10; ++f) dv_frame();
  // 10 × 200 = 2000 = 1000 + 4 × 210 + 160: the loop buffer plays, at 160.
  CHECK(dv_status_is(2, 1, 0, 1, 160, 2));
  CHECK(dv_status_is(3, 1, 0, 1, 4, 1));
  PASS("dsp_mix_adpcm");
}
