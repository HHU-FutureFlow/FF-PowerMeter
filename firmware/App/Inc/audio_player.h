/**
 * @file audio_player.h
 * @brief USB UAC 1.0 48 kHz mono high-fidelity PWM audio player for PB10 buzzer.
 *
 * Uses TIM2_CH3 (Partial Remap 2 -> PB10) in Center-Aligned Dual-Update PWM
 * mode (48 kHz ultrasonic carrier, 96 kHz DMA1_Channel2 CCR updates) with:
 *   - 24-bit fixed-point Q29 3-biquad inverse-DET402 acoustic EQ
 *   - True-mean loudness leveller + 64-sample (1.33 ms) lookahead peak limiter
 *   - 4-tap cubic half-band 2x upsampler (48 kHz -> 96 kHz)
 *   - Damped 2nd-order error-feedback Delta-Sigma noise shaping (~14.5-bit vocal DR)
 *   - Strict < 45% active average duty cap and 0% (0 mA) idle DC protection
 */
#ifndef AUDIO_PLAYER_H
#define AUDIO_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

/* Audio stream format: 48 kHz, 16-bit signed mono PCM (96 bytes / 1 ms frame) */
#define AUDIO_SAMPLE_RATE_HZ     48000U
#define AUDIO_SAMPLES_PER_MS     48U
#define AUDIO_USB_PKT_BYTES      (AUDIO_SAMPLES_PER_MS * 2U) /* 96 B = 3 * 32 B */

/* Center-Aligned TIM2 PWM: 72 MHz / (2 * 750) = 48.000 kHz carrier,
 * TIM2_UP fires on both overflow & underflow -> 96.000 kHz DMA update rate (2x) */
#define AUDIO_PWM_ARR_NOM        750U
#define AUDIO_PWM_ARR_FAST       749U /* +1335 ppm: drain ring faster */
#define AUDIO_PWM_ARR_SLOW       751U /* -1332 ppm: let ring refill */
#define AUDIO_DMA_SAMPLES_PER_MS (AUDIO_SAMPLES_PER_MS * 2U) /* 96 half-words/ms */

/* Hardware duty limits for PB10 -> R14 (22 Ohm) -> Q1 (MMBT3904M) -> DET402:
 *   D_mid = 337/750 = 44.93% (strictly < 45% thermal cap, matching BUZ_VOL_HIGH)
 *   D_amp = 300/750 = +/-40.00% symmetric AC swing (80% p-p linear range)
 *   D_min =  37/750 =  4.93% (avoids BJT turn-on dead-zone & coil DCM crossover)
 *   D_max = 637/750 = 84.93% (>= 3.14 us OFF recovery per 20.8 us PWM cycle)
 *   Idle  =   0/750 =  0.00% (0 mA DC after 150 ms silence gate) */
#define AUDIO_PWM_MID_CCR        337U
#define AUDIO_PWM_AMP_CCR        300U
#define AUDIO_PWM_MIN_CCR        (AUDIO_PWM_MID_CCR - AUDIO_PWM_AMP_CCR) /* 37 */
#define AUDIO_PWM_MAX_CCR        (AUDIO_PWM_MID_CCR + AUDIO_PWM_AMP_CCR) /* 637 */

/* Circular 96 kHz DMA buffer: 768 * 2 B = 1536 B SRAM (8.0 ms ring, 4.0 ms latency) */
#define AUDIO_RING_SAMPLES       768U
#define AUDIO_TARGET_FILL        (AUDIO_RING_SAMPLES / 2U) /* 384 (4.0 ms) */
#define AUDIO_DRIFT_DEADBAND     64U
#define AUDIO_DRIFT_HYST         16U

/* UAC 1.0 volume control range in 1/256 dB (signed 16-bit) */
#define AUDIO_VOL_MIN_Q8         ((int16_t)(-48 * 256)) /* -48.0 dB */
#define AUDIO_VOL_MAX_Q8         ((int16_t)0)           /*   0.0 dB */
#define AUDIO_VOL_RES_Q8         ((int16_t)256)         /*   1.0 dB */
#define AUDIO_VOL_DEFAULT_Q8     ((int16_t)0)           /*   0.0 dB */

/* Idle silence gate (evaluated post-limiter & post-volume): ramp to 0 mA after 150 ms */
#define AUDIO_SILENCE_THRESH     220
#define AUDIO_SILENCE_HOLD_SMP   7200U /* 150 ms @ 48 kHz */

/* Mastering loudness leveller & 64-sample (1.33 ms) lookahead brickwall limiter */
#define AUDIO_RMS_TARGET         28000U
#define AUDIO_RMS_NOISE_FLOOR    280U
#define AUDIO_RMS_MIN_Q8         256U  /* 1.0x (  0.0 dB) */
#define AUDIO_RMS_INIT_Q8        512U  /* 2.0x ( +6.0 dB) */
#define AUDIO_RMS_IDLE_Q8        384U  /* 1.5x ( +3.5 dB, no noise pumping) */
#define AUDIO_RMS_MAX_Q8         2048U /* 8.0x (+18.1 dB) */
#define AUDIO_LIM_DELAY_LEN      64U   /* 1.33 ms lookahead @ 48 kHz (power of 2) */
#define AUDIO_LIM_CEIL           30720 /* -0.56 dBFS (leaves headroom for 4-tap interp) */

typedef struct {
  int16_t  volume_q8;
  uint16_t gain_q15;
  bool     muted;
  bool     stream_open;
  bool     preempted;

  /* 3x Q29 TDF-II 24-bit biquad states:
   *   1) 340 Hz Q=0.95 2nd-order HPF (clean sub-bass rejection + warm lower-mid)
   *   2) 2731 Hz Q=3.0 -6.0 dB surgical anti-resonance dip (tames DET402 peak)
   *   3) 6200 Hz Q=0.80 +5.5 dB brilliance boost (compensates coil inductance) */
  int64_t  hp_z1;
  int64_t  hp_z2;
  int64_t  eq1_z1;
  int64_t  eq1_z2;
  int64_t  eq2_z1;
  int64_t  eq2_z2;

  /* True-mean loudness leveller state */
  int32_t  avg_abs_q8;
  uint16_t rms_gain_q8;
  uint8_t  rms_div;

  /* 64-sample (1.33 ms) lookahead brickwall peak limiter (128 B delay line) */
  int16_t  lim_delay[AUDIO_LIM_DELAY_LEN]; /* stores eq_s >> 1 (+/-65535 range) */
  uint16_t lim_blk_min[4];
  uint16_t lim_blk_cur;
  uint16_t lim_gain_q15;
  uint8_t  lim_idx;
  uint8_t  lim_blk_pos;
  uint8_t  lim_blk_idx;

  /* 4-tap cubic half-band 2x upsampler history (48 kHz -> 96 kHz) */
  int32_t  up_x0;
  int32_t  up_x1;
  int32_t  up_x2;

  /* Damped 2nd-order error-feedback Delta-Sigma modulator state (Q15 fractional CCR) */
  int32_t  sdm_e1;
  int32_t  sdm_e2;

  /* Soft-ramped DC bias (0..AUDIO_PWM_MID_CCR) to prevent clicks and idle DC */
  uint16_t bias_ccr;
  uint32_t silent_samples;
  bool     audible_active;
} AudioEngine_t;

/* Pure testable DSP / control functions (compiled in both firmware and HOST_TEST) */
void     audio_engine_init(AudioEngine_t *eng);
void     audio_engine_reset_dsp(AudioEngine_t *eng);
int16_t  audio_clamp_volume_q8(int16_t vol_q8);
uint16_t audio_vol_db_to_gain_q15(int16_t vol_q8, bool muted);
void     audio_engine_set_volume(AudioEngine_t *eng, int16_t vol_q8);
void     audio_engine_set_mute(AudioEngine_t *eng, bool muted);
int16_t  audio_dsp_process_sample(AudioEngine_t *eng, int16_t pcm);
void     audio_process_sample_pair(AudioEngine_t *eng, int16_t pcm,
                                   uint16_t *out_ccr0, uint16_t *out_ccr1);
uint16_t audio_compute_arr(uint16_t buffered_samples, uint16_t current_arr);
bool     audio_engine_is_audible(const AudioEngine_t *eng);

#ifndef HOST_TEST
void     audio_init(void);
void     audio_usb_stream_open(void);
void     audio_usb_stream_close(void);
void     audio_usb_rx_pcm(const uint8_t *pcm_bytes, uint16_t len_bytes);
void     audio_usb_sof_tick(void);
void     audio_set_mute(bool muted);
bool     audio_get_mute(void);
void     audio_set_volume_q8(int16_t vol_q8);
int16_t  audio_get_volume_q8(void);
void     audio_tick_10ms(bool buzzer_preempted);
bool     audio_is_playing(void);
#endif

#endif /* AUDIO_PLAYER_H */
