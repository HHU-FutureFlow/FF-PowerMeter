#include <stdbool.h>
#include <stdint.h>
#include "audio_player.h"
#include "usbd_composite.h"
#include "test_assert.h"

static uint16_t rd_le16(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8U);
}

static uint32_t rd_le24(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U);
}

static void test_composite_descriptor_structure(void) {
  uint16_t desc_len = 0U;
  const uint8_t *desc = usbd_composite_get_cfg_desc_ro(&desc_len);
  TEST_ASSERT(desc != NULL);
  TEST_ASSERT_EQ_U32(desc_len, USBD_COMPOSITE_CFG_DESC_SIZE);

  /* Configuration header */
  TEST_ASSERT_EQ_U32(desc[0], 9U);
  TEST_ASSERT_EQ_U32(desc[1], 0x02U);
  TEST_ASSERT_EQ_U32(rd_le16(&desc[2]), desc_len);
  TEST_ASSERT_EQ_U32(desc[4], 4U); /* 4 interfaces: CDC(0,1) + UAC(2,3) */

  /* Walk every descriptor block strictly by bLength */
  uint16_t pos = 0U;
  uint8_t iad_count = 0U;
  bool found_cdc_out = false, found_cdc_in = false, found_cdc_cmd = false;
  bool found_ac_hdr = false, found_fu = false, found_ot_spk = false;
  bool found_as_alt0 = false, found_as_alt1 = false, found_fmt_48k = false;
  bool found_audio_ep = false;
  uint16_t ac_cs_bytes = 0U;
  uint8_t cur_if = 0xFFU;

  while (pos < desc_len) {
    uint8_t blen = desc[pos];
    uint8_t btype = desc[pos + 1U];
    TEST_ASSERT(blen >= 2U);
    TEST_ASSERT((uint32_t)pos + (uint32_t)blen <= (uint32_t)desc_len);

    if (btype == 0x0BU) { /* IAD */
      TEST_ASSERT_EQ_U32(blen, 8U);
      if (iad_count == 0U) {
        TEST_ASSERT_EQ_U32(desc[pos + 2U], USBD_IF_CDC_CTRL);
        TEST_ASSERT_EQ_U32(desc[pos + 3U], 2U);
        TEST_ASSERT_EQ_U32(desc[pos + 4U], 0x02U); /* CDC */
      } else if (iad_count == 1U) {
        TEST_ASSERT_EQ_U32(desc[pos + 2U], USBD_IF_AUDIO_CTRL);
        TEST_ASSERT_EQ_U32(desc[pos + 3U], 2U);
        TEST_ASSERT_EQ_U32(desc[pos + 4U], 0x01U); /* Audio */
      }
      iad_count++;
    } else if (btype == 0x04U) { /* Interface */
      TEST_ASSERT_EQ_U32(blen, 9U);
      cur_if = desc[pos + 2U];
      uint8_t alt = desc[pos + 3U];
      uint8_t num_ep = desc[pos + 4U];
      if (cur_if == USBD_IF_AUDIO_STREAM && alt == 0U) {
        TEST_ASSERT_EQ_U32(num_ep, 0U);
        found_as_alt0 = true;
      } else if (cur_if == USBD_IF_AUDIO_STREAM && alt == 1U) {
        TEST_ASSERT_EQ_U32(num_ep, 1U);
        found_as_alt1 = true;
      }
    } else if (btype == 0x24U) { /* CS_INTERFACE */
      uint8_t sub = desc[pos + 2U];
      if (cur_if == USBD_IF_AUDIO_CTRL) {
        ac_cs_bytes = (uint16_t)(ac_cs_bytes + blen);
        if (sub == 0x01U) { /* AC HEADER */
          TEST_ASSERT_EQ_U32(rd_le16(&desc[pos + 3U]), 0x0100U);
          TEST_ASSERT_EQ_U32(rd_le16(&desc[pos + 5U]), USBD_UAC_AC_TOTAL_LEN);
          TEST_ASSERT_EQ_U32(desc[pos + 8U], USBD_IF_AUDIO_STREAM);
          found_ac_hdr = true;
        } else if (sub == 0x06U) { /* FEATURE_UNIT */
          TEST_ASSERT_EQ_U32(desc[pos + 3U], UAC_ENTITY_FEATURE_UNIT);
          TEST_ASSERT_EQ_U32(desc[pos + 6U], 0x03U); /* Mute + Volume */
          found_fu = true;
        } else if (sub == 0x03U) { /* OUTPUT_TERMINAL */
          TEST_ASSERT_EQ_U32(rd_le16(&desc[pos + 4U]), 0x0301U); /* Speaker */
          found_ot_spk = true;
        }
      } else if (cur_if == USBD_IF_AUDIO_STREAM && sub == 0x02U) { /* FORMAT_TYPE */
        TEST_ASSERT_EQ_U32(desc[pos + 3U], 1U);  /* PCM Type I */
        TEST_ASSERT_EQ_U32(desc[pos + 4U], 1U);  /* Mono */
        TEST_ASSERT_EQ_U32(desc[pos + 5U], 2U);  /* 2 bytes/sample */
        TEST_ASSERT_EQ_U32(desc[pos + 6U], 16U); /* 16-bit */
        TEST_ASSERT_EQ_U32(rd_le24(&desc[pos + 8U]), AUDIO_SAMPLE_RATE_HZ);
        found_fmt_48k = true;
      }
    } else if (btype == 0x05U) { /* Endpoint */
      uint8_t ep = desc[pos + 2U];
      uint16_t mps = rd_le16(&desc[pos + 4U]);
      if (ep == USBD_COMP_CDC_OUT_EP) {
        TEST_ASSERT_EQ_U32(mps, 64U);
        found_cdc_out = true;
      } else if (ep == USBD_COMP_CDC_IN_EP) {
        TEST_ASSERT_EQ_U32(mps, 64U);
        found_cdc_in = true;
      } else if (ep == USBD_COMP_CDC_CMD_EP) {
        TEST_ASSERT_EQ_U32(mps, 8U);
        found_cdc_cmd = true;
      } else if (ep == USBD_COMP_AUDIO_OUT_EP) {
        TEST_ASSERT_EQ_U32(blen, 9U);             /* UAC 1.0 audio EP is 9 bytes */
        TEST_ASSERT_EQ_U32(desc[pos + 3U], 0x09U); /* Isochronous + Adaptive */
        TEST_ASSERT_EQ_U32(mps, AUDIO_USB_PKT_BYTES);
        TEST_ASSERT_EQ_U32(mps % 32U, 0U);        /* Exact STM32F103 PMA 32B block multiple */
        found_audio_ep = true;
      }
    }

    pos = (uint16_t)(pos + blen);
  }

  TEST_ASSERT_EQ_U32(pos, desc_len);
  TEST_ASSERT_EQ_U32(iad_count, 2U);
  TEST_ASSERT_EQ_U32(ac_cs_bytes, USBD_UAC_AC_TOTAL_LEN);
  TEST_ASSERT(found_cdc_out && found_cdc_in && found_cdc_cmd);
  TEST_ASSERT(found_ac_hdr && found_fu && found_ot_spk);
  TEST_ASSERT(found_as_alt0 && found_as_alt1 && found_fmt_48k && found_audio_ep);
}

static void test_volume_and_gain_curve(void) {
  TEST_ASSERT_EQ_U32(audio_vol_db_to_gain_q15(0, false), 32768U);
  TEST_ASSERT_EQ_U32(audio_vol_db_to_gain_q15(0, true), 0U);
  TEST_ASSERT_EQ_U32(audio_vol_db_to_gain_q15(AUDIO_VOL_MIN_Q8, false), 0U);
  TEST_ASSERT_EQ_U32(audio_vol_db_to_gain_q15((int16_t)(-60 * 256), false), 0U);

  /* Monotonic non-decreasing gain from -48 dB to 0 dB */
  uint16_t prev = 0U;
  for (int db = -48; db <= 0; db++) {
    uint16_t g = audio_vol_db_to_gain_q15((int16_t)(db * 256), false);
    TEST_ASSERT(g >= prev);
    prev = g;
  }
  TEST_ASSERT_EQ_U32(prev, 32768U);

  TEST_ASSERT(audio_clamp_volume_q8((int16_t)(-99 * 256)) == AUDIO_VOL_MIN_Q8);
  TEST_ASSERT(audio_clamp_volume_q8((int16_t)(10 * 256)) == AUDIO_VOL_MAX_Q8);
}

static void test_pwm_safety_cap_loudness_and_silence_gate(void) {
  AudioEngine_t eng;
  audio_engine_init(&eng);
  eng.stream_open = true;
  audio_engine_set_volume(&eng, AUDIO_VOL_MAX_Q8); /* 0 dB worst-case full scale */

  /* Default volume is 0 dB (full loudness) */
  TEST_ASSERT_EQ_U32(eng.volume_q8, AUDIO_VOL_DEFAULT_Q8);
  TEST_ASSERT_EQ_U32(eng.gain_q15, 32768U);

  /* Before any non-zero audio, bias stays at 0 (0 mA idle DC) */
  for (uint32_t i = 0U; i < 100U; i++) {
    uint16_t c0 = 99U, c1 = 99U;
    audio_process_sample_pair(&eng, 0, &c0, &c1);
    TEST_ASSERT_EQ_U32(c0, 0U);
    TEST_ASSERT_EQ_U32(c1, 0U);
  }
  TEST_ASSERT(!audio_engine_is_audible(&eng));

  /* Worst-case full-scale alternating +/-32767 square wave (~1.5 kHz, 16-sample half-period)
   * must NEVER exceed AUDIO_PWM_MAX_CCR (637/750 = 84.9%) and long-term average duty
   * must stay near AUDIO_PWM_MID_CCR (337/750 = 44.9% < 45% thermal cap) */
  uint16_t max_ccr = 0U;
  uint16_t min_ccr = 999U;
  uint64_t sum_ccr = 0U;
  uint32_t steady_n = 0U;
  for (uint32_t i = 0U; i < 4000U; i++) {
    int16_t s = ((i / 16U) & 1U) ? 32767 : -32768;
    uint16_t c0 = 0U, c1 = 0U;
    audio_process_sample_pair(&eng, s, &c0, &c1);
    TEST_ASSERT(c0 <= AUDIO_PWM_MAX_CCR);
    TEST_ASSERT(c1 <= AUDIO_PWM_MAX_CCR);
    if (i >= 1000U) {
      if (c0 > max_ccr) max_ccr = c0;
      if (c1 > max_ccr) max_ccr = c1;
      if (c0 < min_ccr) min_ccr = c0;
      if (c1 < min_ccr) min_ccr = c1;
      sum_ccr += (uint64_t)c0 + (uint64_t)c1;
      steady_n += 2U;
    }
  }
  /* Full symmetric AC swing inside [AUDIO_PWM_MIN_CCR .. AUDIO_PWM_MAX_CCR] */
  TEST_ASSERT(max_ccr >= 580U && max_ccr <= AUDIO_PWM_MAX_CCR);
  TEST_ASSERT(min_ccr >= AUDIO_PWM_MIN_CCR && min_ccr <= 95U);
  uint32_t avg_ccr = (uint32_t)(sum_ccr / steady_n);
  /* Average duty stays tightly centered on 337/750 = 44.9% (< 45.0% thermal limit) */
  TEST_ASSERT(avg_ccr >= 325U && avg_ccr <= 345U);
  TEST_ASSERT(audio_engine_is_audible(&eng));

  /* Quiet music (~3000 PCM @ 1.5 kHz) gets smoothly boosted by the true-mean
   * loudness leveller + lookahead limiter to full clean swing without clipping */
  AudioEngine_t eng_q;
  audio_engine_init(&eng_q);
  eng_q.stream_open = true;
  uint16_t quiet_max = 0U;
  for (uint32_t i = 0U; i < 24000U; i++) {
    int16_t s = ((i / 16U) & 1U) ? 3000 : -3000;
    uint16_t c0 = 0U, c1 = 0U;
    audio_process_sample_pair(&eng_q, s, &c0, &c1);
    TEST_ASSERT(c0 <= AUDIO_PWM_MAX_CCR);
    TEST_ASSERT(c1 <= AUDIO_PWM_MAX_CCR);
    if (i >= 20000U) {
      if (c0 > quiet_max) quiet_max = c0;
      if (c1 > quiet_max) quiet_max = c1;
    }
  }
  TEST_ASSERT(eng_q.rms_gain_q8 >= 1000U);
  TEST_ASSERT(quiet_max >= 580U && quiet_max <= AUDIO_PWM_MAX_CCR);

  /* Sustained silence must auto-ramp bias cleanly down to 0 (0 mA DC) & zero SDM */
  for (uint32_t i = 0U; i < (AUDIO_SILENCE_HOLD_SMP + AUDIO_PWM_MID_CCR + 600U); i++) {
    uint16_t c0 = 0U, c1 = 0U;
    audio_process_sample_pair(&eng, 0, &c0, &c1);
    TEST_ASSERT(c0 <= AUDIO_PWM_MAX_CCR);
    TEST_ASSERT(c1 <= AUDIO_PWM_MAX_CCR);
  }
  TEST_ASSERT_EQ_U32(eng.bias_ccr, 0U);
  TEST_ASSERT_EQ_U32((uint32_t)eng.sdm_e1, 0U);
  TEST_ASSERT_EQ_U32((uint32_t)eng.sdm_e2, 0U);
  TEST_ASSERT(!audio_engine_is_audible(&eng));

  /* Alarm preemption ramps down to 0 even while full-scale audio arrives */
  for (uint32_t i = 0U; i < 600U; i++) {
    uint16_t c0 = 0U, c1 = 0U;
    audio_process_sample_pair(&eng, ((i / 16U) & 1U) ? 20000 : -20000, &c0, &c1);
  }
  TEST_ASSERT(eng.bias_ccr > 0U);
  eng.preempted = true;
  for (uint32_t i = 0U; i < (AUDIO_PWM_MID_CCR + 10U); i++) {
    uint16_t c0 = 0U, c1 = 0U;
    audio_process_sample_pair(&eng, ((i / 16U) & 1U) ? 20000 : -20000, &c0, &c1);
  }
  TEST_ASSERT_EQ_U32(eng.bias_ccr, 0U);
  TEST_ASSERT(!audio_engine_is_audible(&eng));
}

static void test_adaptive_arr_clock_tracking(void) {
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL, AUDIO_PWM_ARR_NOM), AUDIO_PWM_ARR_NOM);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL + AUDIO_DRIFT_DEADBAND, AUDIO_PWM_ARR_NOM),
                     AUDIO_PWM_ARR_NOM);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL - AUDIO_DRIFT_DEADBAND, AUDIO_PWM_ARR_NOM),
                     AUDIO_PWM_ARR_NOM);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL + AUDIO_DRIFT_DEADBAND + 1U, AUDIO_PWM_ARR_NOM),
                     AUDIO_PWM_ARR_FAST);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL - AUDIO_DRIFT_DEADBAND - 1U, AUDIO_PWM_ARR_NOM),
                     AUDIO_PWM_ARR_SLOW);

  /* Hysteresis holds FAST/SLOW until fill returns within +/-AUDIO_DRIFT_HYST */
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL + AUDIO_DRIFT_HYST + 1U, AUDIO_PWM_ARR_FAST),
                     AUDIO_PWM_ARR_FAST);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL + AUDIO_DRIFT_HYST, AUDIO_PWM_ARR_FAST),
                     AUDIO_PWM_ARR_NOM);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL - AUDIO_DRIFT_HYST - 1U, AUDIO_PWM_ARR_SLOW),
                     AUDIO_PWM_ARR_SLOW);
  TEST_ASSERT_EQ_U32(audio_compute_arr(AUDIO_TARGET_FILL - AUDIO_DRIFT_HYST, AUDIO_PWM_ARR_SLOW),
                     AUDIO_PWM_ARR_NOM);
}

int main(void) {
  test_composite_descriptor_structure();
  test_volume_and_gain_curve();
  test_pwm_safety_cap_loudness_and_silence_gate();
  test_adaptive_arr_clock_tracking();
  TEST_SUMMARY("test_audio_uac");
}
