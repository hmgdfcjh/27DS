#include "pfc_phase_lut.h"
#include "control.h"

#define PFC_PHASE_LUT_BITS                8U
#define PFC_PHASE_LUT_SIZE                (1U << PFC_PHASE_LUT_BITS)
#define PFC_PHASE_LUT_FRAC_BITS           16U
#define PFC_PHASE_Q15_SCALE               32767.0f
#define PFC_PHASE_U32_CYCLE_F             4294967296.0f

/* Flywheel + soft-correction phase tracker */
#define PFC_PHASE_DEFAULT_FREQ_HZ         50.0f
#define PFC_PHASE_MIN_FREQ_HZ             40.0f   /* widened from 45 → 40 Hz */
#define PFC_PHASE_MAX_FREQ_HZ             60.0f   /* widened from 55 → 60 Hz */
#define PFC_PHASE_MIN_VAC_RMS_V            5.0f
#define PFC_PHASE_ZC_ARM_V                  1.0f
#define PFC_PHASE_LOCK_PERIODS              3U
#define PFC_PHASE_FILTER_ALPHA              0.25f
#define PFC_PHASE_PERIOD_TOLERANCE_SAMPLES  2U

/* Soft correction: nudge phase accumulator 1/8 toward zero on each valid crossing */
#define PFC_PHASE_SOFT_CORRECTION_SHIFT    3U

/* Lock loss: 5 cycles (~100 ms at 50 Hz) without any valid crossing */
#define PFC_PHASE_LOCK_LOSS_CYCLES         5U

/* PA4 low-pass filter for zero-crossing detection: alpha=0.15 → fc≈477 Hz
 * At 50 Hz: -0.05 dB gain, -6° phase lag (consistent, compensated by soft correction)
 * At 20 kHz PWM: -52 dB attenuation */
#define PFC_PHASE_LPF_ALPHA                0.15f

#define PFC_PHASE_MIN_PERIOD_SAMPLES \
    ((uint16_t)((PWM_FREQ_HZ / PFC_PHASE_MAX_FREQ_HZ) - \
                PFC_PHASE_PERIOD_TOLERANCE_SAMPLES))
#define PFC_PHASE_MAX_PERIOD_SAMPLES \
    ((uint16_t)((PWM_FREQ_HZ / PFC_PHASE_MIN_FREQ_HZ) + 1.0f + \
                PFC_PHASE_PERIOD_TOLERANCE_SAMPLES))
#define PFC_PHASE_LOSS_SAMPLES \
    ((uint16_t)((float)PFC_PHASE_LOCK_LOSS_CYCLES * PWM_FREQ_HZ / PFC_PHASE_DEFAULT_FREQ_HZ))

static const int16_t s_sine_q15[PFC_PHASE_LUT_SIZE] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
    30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179, 6393, 5602, 4808, 4011, 3212, 2410, 1608, 804,
    0, -804, -1608, -2410, -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
    -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
    -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804
};

static uint32_t s_phase_acc;
static uint32_t s_phase_inc;
static uint16_t s_samples_since_cross;
static float s_period_filtered;
static float s_frequency_hz;
static float s_prev_vac_lpf;     /* previous filtered VAC for zero-crossing */
static float s_vac_lpf;          /* PA4 low-pass filtered for ZC detection */
static uint8_t s_have_cross;
static uint8_t s_negative_armed;
static uint8_t s_good_periods;
static uint8_t s_locked;

static uint32_t phase_increment_from_period(float period_samples)
{
    float increment;

    if (period_samples < 1.0f) {
        period_samples = PWM_FREQ_HZ / PFC_PHASE_DEFAULT_FREQ_HZ;
    }
    increment = PFC_PHASE_U32_CYCLE_F / period_samples;
    if (increment < 1.0f) {
        increment = 1.0f;
    }
    if (increment > 4294967040.0f) {
        increment = 4294967040.0f;
    }
    return (uint32_t)increment;
}

static float sine_lookup(uint32_t phase)
{
    uint32_t index = phase >> (32U - PFC_PHASE_LUT_BITS);
    uint32_t next = (index + 1U) & (PFC_PHASE_LUT_SIZE - 1U);
    uint32_t fraction = (phase >> (32U - PFC_PHASE_LUT_BITS - PFC_PHASE_LUT_FRAC_BITS))
                      & 0xFFFFU;
    int32_t y0 = s_sine_q15[index];
    int32_t dy = (int32_t)s_sine_q15[next] - y0;
    int32_t interpolated = y0 + (int32_t)((dy * (int32_t)fraction) >> 16);

    return (float)interpolated / PFC_PHASE_Q15_SCALE;
}

void PfcPhase_Reset(void)
{
    s_phase_acc = 0U;
    s_phase_inc = phase_increment_from_period(PWM_FREQ_HZ / PFC_PHASE_DEFAULT_FREQ_HZ);
    s_samples_since_cross = 0U;
    s_period_filtered = PWM_FREQ_HZ / PFC_PHASE_DEFAULT_FREQ_HZ;
    s_frequency_hz = PFC_PHASE_DEFAULT_FREQ_HZ;
    s_prev_vac_lpf = 0.0f;
    s_vac_lpf = 0.0f;
    s_have_cross = 0U;
    s_negative_armed = 0U;
    s_good_periods = 0U;
    s_locked = 0U;
}

float PfcPhase_Update(float vac_v, float vac_rms_v)
{
    uint8_t positive_cross = 0U;
    uint16_t period_samples;
    uint32_t acc;

    if (vac_rms_v < PFC_PHASE_MIN_VAC_RMS_V) {
        PfcPhase_Reset();
        return 0.0f;
    }

    /* PA4 low-pass filter (fc≈477 Hz) for zero-crossing detection.
     * RMS calculation still uses raw vac_v (unchanged). */
    s_vac_lpf += PFC_PHASE_LPF_ALPHA * (vac_v - s_vac_lpf);

    if (s_samples_since_cross < 0xFFFFU) {
        s_samples_since_cross++;
    }

    /* Zero-crossing detection on FILTERED signal */
    if (s_vac_lpf <= -PFC_PHASE_ZC_ARM_V) {
        s_negative_armed = 1U;
    }
    if (s_negative_armed && (s_prev_vac_lpf < 0.0f) && (s_vac_lpf >= 0.0f)) {
        positive_cross = 1U;
        s_negative_armed = 0U;
    }
    s_prev_vac_lpf = s_vac_lpf;

    /* VCO: phase accumulator always advances (flywheel) */
    s_phase_acc += s_phase_inc;

    if (positive_cross) {
        period_samples = s_samples_since_cross;
        if (!s_have_cross) {
            /* First crossing: hard-align to establish initial phase */
            s_samples_since_cross = 0U;
            s_phase_acc = 0U;
            s_have_cross = 1U;
        } else if (period_samples < PFC_PHASE_MIN_PERIOD_SAMPLES) {
            /* Too early after last crossing — noise spike, ignore entirely.
             * Don't reset counter, don't update filter, flywheel keeps spinning. */
        } else {
            /* Real crossing (valid or slightly out-of-range period) */
            s_samples_since_cross = 0U;

            /* Soft phase correction: nudge accumulator 12.5% toward zero.
             * This replaces the old hard reset (s_phase_acc = 0) and eliminates
             * phase discontinuities from noisy/late crossings. */
            acc = s_phase_acc;
            if (acc < 0x80000000U) {
                /* Acc is ahead of zero: subtract correction */
                s_phase_acc = acc - (acc >> PFC_PHASE_SOFT_CORRECTION_SHIFT);
            } else {
                /* Acc is behind zero (near wrap): add correction */
                uint32_t behind = 0U - acc;
                s_phase_acc = acc + (behind >> PFC_PHASE_SOFT_CORRECTION_SHIFT);
            }

            /* Update period filter only for in-range periods.
             * Out-of-range periods: keep last good frequency (flywheel). */
            if (period_samples <= PFC_PHASE_MAX_PERIOD_SAMPLES) {
                if (s_good_periods == 0U) {
                    s_period_filtered = (float)period_samples;
                } else {
                    s_period_filtered += PFC_PHASE_FILTER_ALPHA
                                       * ((float)period_samples - s_period_filtered);
                }
                s_phase_inc = phase_increment_from_period(s_period_filtered);
                s_frequency_hz = PWM_FREQ_HZ / s_period_filtered;
            }

            /* Any real crossing counts toward lock (even if period was bad) */
            if (s_good_periods < PFC_PHASE_LOCK_PERIODS) {
                s_good_periods++;
            }
            if (s_good_periods >= PFC_PHASE_LOCK_PERIODS) {
                s_locked = 1U;
            }
        }
    }

    /* Lock loss: only after 5 cycles (~100 ms) without ANY crossing.
     * Old code used 27 ms — too aggressive, caused false unlocks. */
    if (s_have_cross && (s_samples_since_cross > PFC_PHASE_LOSS_SAMPLES)) {
        s_have_cross = 0U;
        s_good_periods = 0U;
        s_locked = 0U;
        s_frequency_hz = PFC_PHASE_DEFAULT_FREQ_HZ;
    }

    return s_locked ? sine_lookup(s_phase_acc) : 0.0f;
}

uint8_t PfcPhase_IsLocked(void)
{
    return s_locked;
}

float PfcPhase_GetFrequencyHz(void)
{
    return s_frequency_hz;
}
