#include "audio_player.h"
#include <string.h>

#ifndef HOST_TEST
#include "board_pins.h"
#include "stm32f1xx.h"
#define AUDIO_HOT __attribute__((optimize("O3")))
#else
#define AUDIO_HOT
#endif

/* Logarithmic attenuation table: 0 dB .. -48 dB in 1 dB steps (Q15: 32768 = 1.0) */
static const uint16_t k_db_gain_q15[49] = {
    32768U, 29205U, 26029U, 23198U, 20675U, 18427U, 16423U, 14637U,
    13045U, 11627U, 10362U,  9235U,  8231U,  7336U,  6538U,  5827U,
     5193U,  4629U,  4125U,  3677U,  3277U,  2920U,  2603U,  2320U,
     2068U,  1843U,  1642U,  1464U,  1305U,  1163U,  1036U,   924U,
      823U,   734U,   654U,   583U,   519U,   463U,   413U,   368U,
      328U,   292U,   260U,   232U,   207U,   184U,   164U,   146U,
        0U /* -48 dB => digital mute */
};

/* Q29 (2^29 = 536870912) exact fixed-point biquad coefficients @ fs = 48 kHz:
 *   HPF : 2nd-order HPF @ 340 Hz, Q = 0.95 (steep sub-bass reject + warm lower-mid)
 *   EQ1 : Peaking dip @ 2731 Hz, Q = 3.0, -6.0 dB (surgical DET402 anti-resonance)
 *   EQ2 : Peaking boost @ 6200 Hz, Q = 0.80, +5.5 dB (coil-inductance brilliance) */
#define BQ_HP_B0   ((int32_t) 524327232)
#define BQ_HP_B1   ((int32_t)-1048654465)
#define BQ_HP_B2   ((int32_t) 524327232)
#define BQ_HP_A1   ((int32_t)-1048135006)
#define BQ_HP_A2   ((int32_t) 512303011)

#define BQ_EQ1_B0  ((int32_t) 516488904)
#define BQ_EQ1_B1  ((int32_t)-929303373)
#define BQ_EQ1_B2  ((int32_t) 475530840)
#define BQ_EQ1_A1  ((int32_t)-929303373)
#define BQ_EQ1_A2  ((int32_t) 455148832)

#define BQ_EQ2_B0  ((int32_t) 654667846)
#define BQ_EQ2_B1  ((int32_t)-555589625)
#define BQ_EQ2_B2  ((int32_t) 152459243)
#define BQ_EQ2_A1  ((int32_t)-555589625)
#define BQ_EQ2_A2  ((int32_t) 270256177)

int16_t audio_clamp_volume_q8(int16_t vol_q8) {
  if (vol_q8 < AUDIO_VOL_MIN_Q8) return AUDIO_VOL_MIN_Q8;
  if (vol_q8 > AUDIO_VOL_MAX_Q8) return AUDIO_VOL_MAX_Q8;
  return vol_q8;
}

uint16_t audio_vol_db_to_gain_q15(int16_t vol_q8, bool muted) {
  if (muted || vol_q8 <= AUDIO_VOL_MIN_Q8) {
    return 0U;
  }
  if (vol_q8 >= AUDIO_VOL_MAX_Q8) {
    return k_db_gain_q15[0];
  }
  int32_t neg_q8 = -(int32_t)vol_q8;
  uint32_t atten_db = (uint32_t)((neg_q8 + 128) >> 8);
  if (atten_db >= 48U) return 0U;
  return k_db_gain_q15[atten_db];
}

void audio_engine_reset_dsp(AudioEngine_t *eng) {
  if (!eng) return;
  eng->hp_z1 = 0;
  eng->hp_z2 = 0;
  eng->eq1_z1 = 0;
  eng->eq1_z2 = 0;
  eng->eq2_z1 = 0;
  eng->eq2_z2 = 0;
  eng->avg_abs_q8 = 0;
  eng->rms_gain_q8 = AUDIO_RMS_INIT_Q8;
  eng->rms_div = 0U;
  memset(eng->lim_delay, 0, sizeof(eng->lim_delay));
  eng->lim_blk_min[0] = 32768U;
  eng->lim_blk_min[1] = 32768U;
  eng->lim_blk_min[2] = 32768U;
  eng->lim_blk_min[3] = 32768U;
  eng->lim_blk_cur = 32768U;
  eng->lim_gain_q15 = 32768U;
  eng->lim_idx = 0U;
  eng->lim_blk_pos = 0U;
  eng->lim_blk_idx = 0U;
  eng->up_x0 = 0;
  eng->up_x1 = 0;
  eng->up_x2 = 0;
  eng->sdm_e1 = 0;
  eng->sdm_e2 = 0;
  eng->silent_samples = AUDIO_SILENCE_HOLD_SMP;
}

void audio_engine_init(AudioEngine_t *eng) {
  if (!eng) return;
  memset(eng, 0, sizeof(*eng));
  eng->volume_q8 = AUDIO_VOL_DEFAULT_Q8;
  eng->gain_q15 = audio_vol_db_to_gain_q15(eng->volume_q8, false);
  audio_engine_reset_dsp(eng);
}

void audio_engine_set_volume(AudioEngine_t *eng, int16_t vol_q8) {
  if (!eng) return;
  eng->volume_q8 = audio_clamp_volume_q8(vol_q8);
  eng->gain_q15 = audio_vol_db_to_gain_q15(eng->volume_q8, eng->muted);
}

void audio_engine_set_mute(AudioEngine_t *eng, bool muted) {
  if (!eng) return;
  eng->muted = muted;
  eng->gain_q15 = audio_vol_db_to_gain_q15(eng->volume_q8, eng->muted);
}

static inline int32_t biquad_q29_step(int32_t x,
                                      int32_t b0, int32_t b1, int32_t b2,
                                      int32_t a1, int32_t a2,
                                      int64_t *z1, int64_t *z2) {
  int32_t y = (int32_t)(((int64_t)b0 * (int64_t)x + *z1) >> 29);
  if (y > 33554431) y = 33554431;
  else if (y < -33554432) y = -33554432;
  *z1 = (int64_t)b1 * (int64_t)x - (int64_t)a1 * (int64_t)y + *z2;
  *z2 = (int64_t)b2 * (int64_t)x - (int64_t)a2 * (int64_t)y;
  return y;
}

AUDIO_HOT int16_t audio_dsp_process_sample(AudioEngine_t *eng, int16_t pcm) {
  /* 1) Promote to 24-bit internal path (Q8 over 16-bit PCM) and run 3-biquad
   *    inverse-DET402 studio EQ in Q29 TDF-II (zero limit-cycle / truncation noise). */
  int32_t x_q8 = (int32_t)pcm << 8;
  int32_t hp_y = biquad_q29_step(x_q8, BQ_HP_B0, BQ_HP_B1, BQ_HP_B2,
                                 BQ_HP_A1, BQ_HP_A2, &eng->hp_z1, &eng->hp_z2);
  int32_t e1_y = biquad_q29_step(hp_y, BQ_EQ1_B0, BQ_EQ1_B1, BQ_EQ1_B2,
                                 BQ_EQ1_A1, BQ_EQ1_A2, &eng->eq1_z1, &eng->eq1_z2);
  int32_t e2_y = biquad_q29_step(e1_y, BQ_EQ2_B0, BQ_EQ2_B1, BQ_EQ2_B2,
                                 BQ_EQ2_A1, BQ_EQ2_A2, &eng->eq2_z1, &eng->eq2_z2);

  int32_t eq_s = (e2_y + 128) >> 8;
  if (eq_s > 65534) eq_s = 65534;
  else if (eq_s < -65534) eq_s = -65534;

  /* 2) Symmetric 1-pole true-mean loudness tracker (tau = 4096 smp = 85 ms)
   *    + smooth program makeup gain (1.0x .. 8.0x, noise-gated below -39 dBFS). */
  int32_t abs_eq = (eq_s < 0) ? -eq_s : eq_s;
  eng->avg_abs_q8 += ((abs_eq << 8) - eng->avg_abs_q8) >> 12;

  if ((eng->rms_div & 15U) == 0U) {
    uint32_t avg_abs = (uint32_t)(eng->avg_abs_q8 >> 8);
    uint32_t tgt_q8;
    if (avg_abs > AUDIO_RMS_NOISE_FLOOR) {
      uint32_t denom = (avg_abs > 1800U) ? avg_abs : 1800U;
      tgt_q8 = (AUDIO_RMS_TARGET * 256U) / denom;
      if (tgt_q8 < AUDIO_RMS_MIN_Q8) tgt_q8 = AUDIO_RMS_MIN_Q8;
      if (tgt_q8 > AUDIO_RMS_MAX_Q8) tgt_q8 = AUDIO_RMS_MAX_Q8;
    } else {
      tgt_q8 = AUDIO_RMS_IDLE_Q8;
    }

    uint32_t cur_g = eng->rms_gain_q8;
    if (tgt_q8 < cur_g) {
      uint32_t step = ((cur_g - tgt_q8) >> 5) + 1U;
      eng->rms_gain_q8 = (cur_g - step > tgt_q8) ? (uint16_t)(cur_g - step) : (uint16_t)tgt_q8;
    } else if (tgt_q8 > cur_g) {
      uint32_t step = ((tgt_q8 - cur_g) >> 6) + 1U;
      eng->rms_gain_q8 = (cur_g + step < tgt_q8) ? (uint16_t)(cur_g + step) : (uint16_t)tgt_q8;
    }
  }
  eng->rms_div++;

  /* 3) 64-sample (1.33 ms) Lookahead Brickwall Peak Limiter:
   *    Inspects future peaks 1.33 ms ahead via 4x16 rolling-minimum blocks and
   *    ramps gain down smoothly before the peak leaves the delay line -> massive
   *    loudness with ZERO waveshaping fuzz and ZERO hard-clipping crackle. */
  int32_t pre_lim = (eq_s * (int32_t)eng->rms_gain_q8) >> 8;
  uint32_t abs_pre = (uint32_t)((pre_lim < 0) ? -pre_lim : pre_lim);
  uint16_t req_g = 32768U;
  if (abs_pre > (uint32_t)AUDIO_LIM_CEIL) {
    uint32_t g = ((uint32_t)AUDIO_LIM_CEIL * 32768U) / abs_pre;
    req_g = (uint16_t)g;
  }

  if (req_g < eng->lim_blk_cur) {
    eng->lim_blk_cur = req_g;
  }
  eng->lim_blk_pos++;
  if (eng->lim_blk_pos >= 16U) {
    eng->lim_blk_pos = 0U;
    eng->lim_blk_min[eng->lim_blk_idx] = eng->lim_blk_cur;
    eng->lim_blk_idx = (uint8_t)((eng->lim_blk_idx + 1U) & 3U);
    eng->lim_blk_cur = 32768U;
  }

  uint16_t wmin = eng->lim_blk_cur;
  if (eng->lim_blk_min[0] < wmin) wmin = eng->lim_blk_min[0];
  if (eng->lim_blk_min[1] < wmin) wmin = eng->lim_blk_min[1];
  if (eng->lim_blk_min[2] < wmin) wmin = eng->lim_blk_min[2];
  if (eng->lim_blk_min[3] < wmin) wmin = eng->lim_blk_min[3];

  uint16_t lg = eng->lim_gain_q15;
  if (wmin < lg) {
    /* Fast smooth 0.17 ms attack (99.97% settled within 64-sample lookahead) */
    uint16_t step = (uint16_t)(((lg - wmin) >> 3) + 1U);
    lg = (lg - step > wmin) ? (uint16_t)(lg - step) : wmin;
  } else if (wmin > lg) {
    /* Clean punchy ~10.7 ms release */
    uint16_t step = (uint16_t)(((wmin - lg) >> 9) + 1U);
    lg = (lg + step < wmin) ? (uint16_t)(lg + step) : wmin;
  }
  eng->lim_gain_q15 = lg;

  /* Delay line stores eq_s >> 1 (fits +/-65535 in 128 B SRAM) */
  uint8_t idx = eng->lim_idx;
  int32_t delayed_half = (int32_t)eng->lim_delay[idx];
  eng->lim_delay[idx] = (int16_t)(eq_s >> 1);
  eng->lim_idx = (uint8_t)((idx + 1U) & (AUDIO_LIM_DELAY_LEN - 1U));

  int32_t comb_q8 = ((int32_t)eng->rms_gain_q8 * (int32_t)lg) >> 15;
  int32_t y_out = (delayed_half * comb_q8) >> 7;

  /* Transparent safety soft-ceiling only above 31200 (transient gain-climb guard) */
  int32_t abs_y = (y_out < 0) ? -y_out : y_out;
  if (abs_y > 31200) {
    uint32_t excess = (uint32_t)(abs_y - 31200);
    if (excess > 200000U) excess = 200000U;
    int32_t sat = 31200 + (int32_t)((excess * 1567U) / (excess + 1567U));
    y_out = (y_out >= 0) ? sat : -sat;
  }
  if (y_out > 32767) y_out = 32767;
  else if (y_out < -32768) y_out = -32768;

  return (int16_t)y_out;
}

static inline uint16_t sdm2_quantize(AudioEngine_t *eng, int32_t sample_s16,
                                     int32_t bias_ccr, int32_t amp_ccr,
                                     int32_t c_min, int32_t c_max) {
  /* Target CCR in Q15 fixed-point: (bias_ccr << 15) + sample_s16 * amp_ccr */
  int32_t target_q15 = (bias_ccr << 15) + (sample_s16 * amp_ccr);

  /* Damped 2nd-order error feedback: +1.875*e1 - 0.875*e2 = (15*e1 - 7*e2) >> 3.
   * Pushes quantization noise into ultrasonic 20..48 kHz -> ~14.5-bit vocal DR. */
  int32_t fb = ((15 * eng->sdm_e1) - (7 * eng->sdm_e2)) >> 3;
  int32_t shaped = target_q15 + fb;
  int32_t q = (shaped + 16384) >> 15;
  if (q < c_min) q = c_min;
  else if (q > c_max) q = c_max;

  int32_t err = shaped - (q << 15);
  if (err > 16384) err = 16384;
  else if (err < -16384) err = -16384;
  eng->sdm_e2 = eng->sdm_e1;
  eng->sdm_e1 = err;
  return (uint16_t)q;
}

AUDIO_HOT void audio_process_sample_pair(AudioEngine_t *eng, int16_t pcm,
                                         uint16_t *out_ccr0, uint16_t *out_ccr1) {
  if (!eng) {
    if (out_ccr0) *out_ccr0 = 0U;
    if (out_ccr1) *out_ccr1 = 0U;
    return;
  }

  int32_t dsp_y = (int32_t)audio_dsp_process_sample(eng, pcm);

  /* Apply UAC Windows master volume gain (Q15) */
  int32_t scaled = (dsp_y * (int32_t)eng->gain_q15) >> 15;
  int32_t abs_s = (scaled < 0) ? -scaled : scaled;

  bool want_on = eng->stream_open && !eng->muted && !eng->preempted && (eng->gain_q15 > 0U);
  if (want_on && abs_s > AUDIO_SILENCE_THRESH) {
    eng->silent_samples = 0U;
  } else if (eng->silent_samples < AUDIO_SILENCE_HOLD_SMP) {
    eng->silent_samples++;
  }

  bool active = want_on && (eng->silent_samples < AUDIO_SILENCE_HOLD_SMP);
  eng->audible_active = active;

  /* 4-tap cubic half-band 2x upsampler (48 kHz -> 96 kHz):
   *   x_cur = up_x1 (1-sample latency)
   *   x_mid = (9*(up_x1 + up_x2) - (up_x0 + scaled) + 8) >> 4 */
  int32_t x_even = eng->up_x1;
  int32_t x_odd = (9 * (eng->up_x1 + eng->up_x2) - (eng->up_x0 + scaled) + 8) >> 4;
  if (x_odd > 32767) x_odd = 32767;
  else if (x_odd < -32768) x_odd = -32768;
  eng->up_x0 = eng->up_x1;
  eng->up_x1 = eng->up_x2;
  eng->up_x2 = scaled;

  /* Smooth click-free DC bias ramp (1 CCR / 48 kHz sample => 7.0 ms ramp).
   * Strictly reaches 0 CCR (0 mA DC) during silence, mute, or alarm preemption. */
  if (active) {
    if (eng->bias_ccr < AUDIO_PWM_MID_CCR) {
      eng->bias_ccr++;
    }
  } else {
    if (eng->bias_ccr > 0U) {
      eng->bias_ccr--;
    }
    eng->sdm_e1 = 0;
    eng->sdm_e2 = 0;
    uint16_t b = eng->bias_ccr;
    if (out_ccr0) *out_ccr0 = b;
    if (out_ccr1) *out_ccr1 = b;
    return;
  }

  int32_t bias = (int32_t)eng->bias_ccr;
  int32_t amp = (bias == (int32_t)AUDIO_PWM_MID_CCR)
                    ? (int32_t)AUDIO_PWM_AMP_CCR
                    : ((bias * (int32_t)AUDIO_PWM_AMP_CCR) / (int32_t)AUDIO_PWM_MID_CCR);
  int32_t c_min = bias - amp;
  int32_t c_max = bias + amp;
  if (c_min < 0) c_min = 0;
  if (c_max > (int32_t)AUDIO_PWM_MAX_CCR) c_max = (int32_t)AUDIO_PWM_MAX_CCR;

  uint16_t c0 = sdm2_quantize(eng, x_even, bias, amp, c_min, c_max);
  uint16_t c1 = sdm2_quantize(eng, x_odd,  bias, amp, c_min, c_max);
  if (out_ccr0) *out_ccr0 = c0;
  if (out_ccr1) *out_ccr1 = c1;
}

uint16_t audio_compute_arr(uint16_t buffered_samples, uint16_t current_arr) {
  if (buffered_samples > (AUDIO_TARGET_FILL + AUDIO_DRIFT_DEADBAND)) {
    return AUDIO_PWM_ARR_FAST;
  }
  if (buffered_samples < (AUDIO_TARGET_FILL - AUDIO_DRIFT_DEADBAND)) {
    return AUDIO_PWM_ARR_SLOW;
  }
  if (current_arr == AUDIO_PWM_ARR_FAST &&
      buffered_samples > (AUDIO_TARGET_FILL + AUDIO_DRIFT_HYST)) {
    return AUDIO_PWM_ARR_FAST;
  }
  if (current_arr == AUDIO_PWM_ARR_SLOW &&
      buffered_samples < (AUDIO_TARGET_FILL - AUDIO_DRIFT_HYST)) {
    return AUDIO_PWM_ARR_SLOW;
  }
  return AUDIO_PWM_ARR_NOM;
}

bool audio_engine_is_audible(const AudioEngine_t *eng) {
  if (!eng) return false;
  return eng->audible_active || (eng->bias_ccr > 0U);
}

#ifndef HOST_TEST

static AudioEngine_t     g_audio;
static uint16_t          g_dma_ring[AUDIO_RING_SAMPLES];
static volatile uint16_t g_write_idx = 0U;
static volatile uint16_t g_cur_arr = AUDIO_PWM_ARR_NOM;
static volatile uint8_t  g_hw_running = 0U;
static volatile uint8_t  g_primed = 0U;
static volatile uint8_t  g_rx_seen_sof = 0U;
static volatile uint8_t  g_missed_sofs = 0U;

static uint16_t dma_read_index(void) {
  uint32_t rem = DMA1_Channel2->CNDTR;
  if (rem == 0U || rem > AUDIO_RING_SAMPLES) {
    return 0U;
  }
  return (uint16_t)(AUDIO_RING_SAMPLES - rem);
}

static void pb10_set_af_pwm(void) {
  /* PB10: Alternate Function Push-Pull 50 MHz (CRH bits [11:8] = 0xB) */
  GPIOB->CRH = (GPIOB->CRH & ~(0x0FU << 8U)) | (0x0BU << 8U);
}

static void pb10_set_gpio_low(void) {
  /* PB10: GPIO Push-Pull 2 MHz (CRH bits [11:8] = 0x2), strictly LOW */
  BUZZER_PORT->BRR = BUZZER_PIN;
  GPIOB->CRH = (GPIOB->CRH & ~(0x0FU << 8U)) | (0x02U << 8U);
}

static void audio_hw_stop(bool force_pin_low) {
  TIM2->CR1 &= ~TIM_CR1_CEN;
  TIM2->DIER &= ~TIM_DIER_UDE;
  DMA1_Channel2->CCR &= ~DMA_CCR_EN;
  TIM2->CCR3 = 0U;
  TIM2->ARR = AUDIO_PWM_ARR_NOM;
  TIM2->EGR = TIM_EGR_UG;
  g_cur_arr = AUDIO_PWM_ARR_NOM;
  g_hw_running = 0U;
  g_primed = 0U;
  if (force_pin_low) {
    pb10_set_gpio_low();
  }
}

static void audio_hw_start(void) {
  if (g_hw_running || g_audio.preempted) {
    return;
  }
  memset(g_dma_ring, 0, sizeof(g_dma_ring));

  /* Configure DMA1_Channel2 (TIM2_UP @ 96 kHz -> TIM2->CCR3, 16-bit circular M2P) */
  DMA1_Channel2->CCR = 0U;
  DMA1->IFCR = DMA_IFCR_CGIF2;
  DMA1_Channel2->CPAR = (uint32_t)&TIM2->CCR3;
  DMA1_Channel2->CMAR = (uint32_t)g_dma_ring;
  DMA1_Channel2->CNDTR = AUDIO_RING_SAMPLES;
  DMA1_Channel2->CCR = DMA_CCR_PL_1 |       /* High priority */
                       DMA_CCR_MSIZE_0 |    /* 16-bit memory */
                       DMA_CCR_PSIZE_0 |    /* 16-bit peripheral */
                       DMA_CCR_MINC |       /* Memory increment */
                       DMA_CCR_CIRC |       /* Circular ring */
                       DMA_CCR_DIR |        /* Memory to peripheral */
                       DMA_CCR_EN;

  g_write_idx = AUDIO_TARGET_FILL; /* even-aligned */
  g_cur_arr = AUDIO_PWM_ARR_NOM;
  g_primed = 1U;

  TIM2->CR1 &= ~TIM_CR1_CEN;
  TIM2->PSC = 0U;
  TIM2->ARR = AUDIO_PWM_ARR_NOM;
  TIM2->CCR3 = 0U;
  TIM2->CNT = 0U;
  TIM2->EGR = TIM_EGR_UG;
  TIM2->SR = 0U;
  TIM2->DIER = TIM_DIER_UDE;

  pb10_set_af_pwm();
  TIM2->CR1 |= TIM_CR1_CEN;
  g_hw_running = 1U;
}

AUDIO_HOT static void push_pcm_samples_isr(const uint8_t *pcm_bytes, uint16_t count) {
  if (!g_hw_running) {
    return;
  }

  uint16_t r_idx = dma_read_index();
  uint16_t buffered = (uint16_t)((g_write_idx + AUDIO_RING_SAMPLES - r_idx) % AUDIO_RING_SAMPLES);

  /* Resync write pointer (even-aligned for center-aligned up/down phase) on underrun/overrun */
  if (!g_primed || buffered < AUDIO_DMA_SAMPLES_PER_MS ||
      buffered > (AUDIO_RING_SAMPLES - (AUDIO_DMA_SAMPLES_PER_MS * 2U))) {
    g_write_idx = (uint16_t)(((r_idx + AUDIO_TARGET_FILL) & ~1U) % AUDIO_RING_SAMPLES);
    g_primed = 1U;
    buffered = AUDIO_TARGET_FILL;
  }

  uint16_t w = g_write_idx;
  for (uint16_t i = 0U; i < count; i++) {
    int16_t s = 0;
    if (pcm_bytes != NULL) {
      s = (int16_t)((uint16_t)pcm_bytes[2U * i] |
                    ((uint16_t)pcm_bytes[2U * i + 1U] << 8U));
    }
    uint16_t c0 = 0U;
    uint16_t c1 = 0U;
    audio_process_sample_pair(&g_audio, s, &c0, &c1);
    g_dma_ring[w] = c0;
    w++;
    if (w >= AUDIO_RING_SAMPLES) w = 0U;
    g_dma_ring[w] = c1;
    w++;
    if (w >= AUDIO_RING_SAMPLES) w = 0U;
  }
  g_write_idx = w;

  uint16_t next_arr = audio_compute_arr(buffered, g_cur_arr);
  if (next_arr != g_cur_arr) {
    g_cur_arr = next_arr;
    TIM2->ARR = next_arr;
  }
}

void audio_init(void) {
  audio_engine_init(&g_audio);
  memset(g_dma_ring, 0, sizeof(g_dma_ring));
  g_write_idx = 0U;
  g_cur_arr = AUDIO_PWM_ARR_NOM;
  g_hw_running = 0U;
  g_primed = 0U;
  g_rx_seen_sof = 0U;
  g_missed_sofs = 0U;

  /* Enable AFIO, GPIOB, TIM2, DMA1 clocks */
  RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPBEN;
  RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
  RCC->AHBENR |= RCC_AHBENR_DMA1EN;

  /* Remap TIM2_CH3 from PA2 to PB10 (Partial Remap 2) while keeping SWJ JTAG-disabled */
  AFIO->MAPR = (AFIO->MAPR & ~(AFIO_MAPR_SWJ_CFG | AFIO_MAPR_TIM2_REMAP)) |
               AFIO_MAPR_SWJ_CFG_JTAGDISABLE | AFIO_MAPR_TIM2_REMAP_PARTIALREMAP2;

  /* Configure TIM2_CH3 Center-Aligned PWM1 (CMS=01) with ARR + CCR3 preload */
  TIM2->CR1 = TIM_CR1_ARPE | TIM_CR1_CMS_0;
  TIM2->PSC = 0U;
  TIM2->ARR = AUDIO_PWM_ARR_NOM;
  TIM2->CCR3 = 0U;
  TIM2->CCMR2 = (6U << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE;
  TIM2->CCER = TIM_CCER_CC3E;
  TIM2->DIER = 0U;
  TIM2->EGR = TIM_EGR_UG;

  pb10_set_gpio_low();
}

void audio_usb_stream_open(void) {
  g_audio.stream_open = true;
  audio_engine_reset_dsp(&g_audio);
  g_rx_seen_sof = 0U;
  g_missed_sofs = 0U;
  if (!g_audio.preempted) {
    audio_hw_start();
  }
}

void audio_usb_stream_close(void) {
  g_audio.stream_open = false;
  g_audio.audible_active = false;
  g_audio.bias_ccr = 0U;
  audio_engine_reset_dsp(&g_audio);
  g_rx_seen_sof = 0U;
  g_missed_sofs = 0U;
  /* Do not disturb PB10 if buzzer alarm currently owns it */
  audio_hw_stop(!g_audio.preempted);
}

void audio_usb_rx_pcm(const uint8_t *pcm_bytes, uint16_t len_bytes) {
  if (!g_audio.stream_open || !pcm_bytes || len_bytes < 2U) {
    return;
  }
  g_rx_seen_sof = 1U;
  g_missed_sofs = 0U;

  if (g_audio.preempted) {
    return;
  }
  if (!g_hw_running) {
    audio_hw_start();
  }

  uint16_t n_samples = len_bytes >> 1U;
  if (n_samples > (AUDIO_SAMPLES_PER_MS + 4U)) {
    n_samples = AUDIO_SAMPLES_PER_MS + 4U;
  }
  push_pcm_samples_isr(pcm_bytes, n_samples);
}

void audio_usb_sof_tick(void) {
  if (!g_audio.stream_open || !g_hw_running || g_audio.preempted) {
    return;
  }
  if (g_rx_seen_sof) {
    g_rx_seen_sof = 0U;
    g_missed_sofs = 0U;
    return;
  }
  /* Host stopped sending ISO packets while Alt 1 stays open: feed zeros so
   * bias smoothly ramps down to 0 without replaying stale ring-buffer audio. */
  if (g_missed_sofs < 25U) {
    g_missed_sofs++;
  }
  if (g_missed_sofs >= 2U) {
    push_pcm_samples_isr(NULL, AUDIO_SAMPLES_PER_MS);
  }
}

void audio_set_mute(bool muted) {
  audio_engine_set_mute(&g_audio, muted);
}

bool audio_get_mute(void) {
  return g_audio.muted;
}

void audio_set_volume_q8(int16_t vol_q8) {
  audio_engine_set_volume(&g_audio, vol_q8);
}

int16_t audio_get_volume_q8(void) {
  return g_audio.volume_q8;
}

void audio_tick_10ms(bool buzzer_preempted) {
  /* Fast path: zero IRQ masking overhead when ownership has not changed */
  if (buzzer_preempted == g_audio.preempted) {
    return;
  }

  uint32_t primask = __get_PRIMASK();
  __disable_irq();

  if (buzzer_preempted) {
    g_audio.preempted = true;
    g_audio.audible_active = false;
    g_audio.bias_ccr = 0U;
    /* Stop TIM2/DMA but leave PB10 to buzzer_hw_apply */
    audio_hw_stop(false);
  } else {
    g_audio.preempted = false;
    if (g_audio.stream_open) {
      audio_engine_reset_dsp(&g_audio);
      audio_hw_start();
    }
  }

  if (primask == 0U) {
    __enable_irq();
  }
}

bool audio_is_playing(void) {
  return g_audio.stream_open && !g_audio.preempted && audio_engine_is_audible(&g_audio);
}

#endif /* !HOST_TEST */
