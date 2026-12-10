#include "pfc_pll.h"
#include "control.h"
#include <math.h>

#ifndef PI
#define PI 3.141592653589793f
#endif

/* ===================== Tuning constants ===================== */
#define PLL_TS                    (1.0f / PWM_FREQ_HZ)
#define PLL_FREQ_NOMINAL_HZ       50.0f
#define PLL_FREQ_MIN_HZ           45.0f
#define PLL_FREQ_MAX_HZ           55.0f
#define PLL_VAC_MIN_RMS_V         5.0f

/* SOGI damping: sqrt(2) = critical damping */
#define SOGI_K                    1.41421356f

/* PI loop filter (taken from V5 sinv.c, scaled to our Ts=50us) */
#define PLL_KP                    6.0f
#define PLL_KI                    (300.0f * PLL_TS)  /* = 0.015 */
#define PLL_PI_INTEG_MAX          10.0f              /* anti-windup */
#define PLL_ALPHA_LIMIT_V         300.0f             /* SOGI state saturation */

/* Lock detection thresholds */
#define PLL_LOCK_VQ_THRESH_V      3.0f               /* q-axis error must stay below this */
#define PLL_LOCK_FREQ_MIN_HZ      49.0f
#define PLL_LOCK_FREQ_MAX_HZ      51.0f
#define PLL_LOCK_ALPHA_MIN_V      3.0f               /* in-phase signal presence */
#define PLL_LOCK_COUNT_SAMPLES    1200U              /* 3 cycles @ 50Hz = 60 ms */
#define PLL_UNLOCK_COUNT_SAMPLES  1000U              /* 50 ms of bad conditions */

/* DC bias estimator: very slow first-order LPF, tau ~= 250 ms */
#define PLL_DC_BIAS_ALPHA         0.0002f
#define PLL_DC_BIAS_INIT_V        1.77088f           /* seeded from historical PA4 zero */

/* ===================== 256-point Q15 sine table ===================== */
#define PLL_LUT_BITS              8U
#define PLL_LUT_SIZE              (1U << PLL_LUT_BITS)
#define PLL_LUT_FRAC_BITS         16U
#define PLL_Q15_SCALE             32767.0f
#define PLL_U32_CYCLE_F           4294967296.0f

static const int16_t s_sine_q15[PLL_LUT_SIZE] = {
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

/* ===================== PLL state ===================== */
static float    s_dc_bias      = PLL_DC_BIAS_INIT_V;
static float    s_alpha        = 0.0f;     /* SOGI in-phase output, = Vac at lock */
static float    s_beta         = 0.0f;     /* SOGI quadrature output, = -Vpk*cos at lock */
static float    s_freq_hz      = PLL_FREQ_NOMINAL_HZ;
static float    s_theta        = 0.0f;     /* normalized phase, [0, 1) per cycle */
static float    s_pi_integral  = 0.0f;
static float    s_sin_out      = 0.0f;
static float    s_cos_out      = 1.0f;
static uint8_t  s_locked       = 0U;
static uint16_t s_lock_cnt     = 0U;
static uint16_t s_unlock_cnt   = 0U;

/* ===================== Internal helpers ===================== */
static float sine_lookup_pu(float theta_pu)
{
    uint32_t phase32;
    uint32_t idx;
    uint32_t next;
    uint32_t frac;
    int32_t  y0;
    int32_t  dy;
    int32_t  interp;

    if (theta_pu < 0.0f) {
        theta_pu += 1.0f;
    }
    if (theta_pu >= 1.0f) {
        theta_pu -= 1.0f;
    }

    phase32 = (uint32_t)(theta_pu * PLL_U32_CYCLE_F);
    idx     = phase32 >> (32U - PLL_LUT_BITS);
    next    = (idx + 1U) & (PLL_LUT_SIZE - 1U);
    frac    = (phase32 >> (32U - PLL_LUT_BITS - PLL_LUT_FRAC_BITS)) & 0xFFFFU;
    y0      = s_sine_q15[idx];
    dy      = (int32_t)s_sine_q15[next] - y0;
    interp  = y0 + (int32_t)((dy * (int32_t)frac) >> 16);
    return (float)interp / PLL_Q15_SCALE;
}

static float cos_lookup_pu(float theta_pu)
{
    return sine_lookup_pu(theta_pu + 0.25f);
}

static float absf(float x)
{
    return (x >= 0.0f) ? x : -x;
}

/* ===================== Public API ===================== */
void PfcPll_Reset(void)
{
    s_alpha       = 0.0f;
    s_beta        = 0.0f;
    s_freq_hz     = PLL_FREQ_NOMINAL_HZ;
    s_theta       = 0.0f;
    s_pi_integral = 0.0f;
    s_sin_out     = 0.0f;
    s_cos_out     = 1.0f;
    s_locked      = 0U;
    s_lock_cnt    = 0U;
    s_unlock_cnt  = 0U;
    /* s_dc_bias intentionally kept across resets to retain learned offset */
}

float PfcPll_Update(float vac_v, float vac_rms_v)
{
    float vac_clean;
    float err;
    float omega;
    float vq;
    float freq_dev;
    float alpha_abs;
    float vq_abs;
    uint8_t conditions_ok;

    /* If AC input too low, hold reset */
    if (vac_rms_v < PLL_VAC_MIN_RMS_V) {
        PfcPll_Reset();
        return 0.0f;
    }

    /* DC bias tracking (very slow LPF) */
    s_dc_bias += PLL_DC_BIAS_ALPHA * (vac_v - s_dc_bias);
    vac_clean  = vac_v - s_dc_bias;

    /* SOGI-QSG (forward Euler discretization) */
    err   = vac_clean - s_alpha;
    omega = 2.0f * PI * s_freq_hz;
    s_alpha += PLL_TS * (SOGI_K * omega * err - omega * s_beta);
    s_beta  += PLL_TS * (omega * s_alpha);

    /* SOGI state saturation (defensive against startup transient or noise burst) */
    if (s_alpha >  PLL_ALPHA_LIMIT_V) s_alpha =  PLL_ALPHA_LIMIT_V;
    if (s_alpha < -PLL_ALPHA_LIMIT_V) s_alpha = -PLL_ALPHA_LIMIT_V;
    if (s_beta  >  PLL_ALPHA_LIMIT_V) s_beta  =  PLL_ALPHA_LIMIT_V;
    if (s_beta  < -PLL_ALPHA_LIMIT_V) s_beta  = -PLL_ALPHA_LIMIT_V;

    /* Phase detector via Park transform:
     * Our SOGI convention gives alpha = V·sin(ωt), beta = -V·cos(ωt) at lock.
     * With theta = ωt this yields:
     *   vd = alpha·sin(theta) - beta·cos(theta)   ≈ +V (signal magnitude)
     *   vq = alpha·cos(theta) + beta·sin(theta)   ≈  0 (phase error)
     */
    s_sin_out = sine_lookup_pu(s_theta);
    s_cos_out = cos_lookup_pu(s_theta);
    vq = s_alpha * s_cos_out + s_beta * s_sin_out;

    /* PI loop filter → frequency deviation */
    s_pi_integral += vq * PLL_KI;
    if (s_pi_integral >  PLL_PI_INTEG_MAX) s_pi_integral =  PLL_PI_INTEG_MAX;
    if (s_pi_integral < -PLL_PI_INTEG_MAX) s_pi_integral = -PLL_PI_INTEG_MAX;
    freq_dev = vq * PLL_KP + s_pi_integral;

    s_freq_hz = PLL_FREQ_NOMINAL_HZ + freq_dev;
    if (s_freq_hz > PLL_FREQ_MAX_HZ) s_freq_hz = PLL_FREQ_MAX_HZ;
    if (s_freq_hz < PLL_FREQ_MIN_HZ) s_freq_hz = PLL_FREQ_MIN_HZ;

    /* VCO: free-running phase accumulator (theta normalized to [0,1)) */
    s_theta += s_freq_hz * PLL_TS;
    if (s_theta >= 1.0f) s_theta -= 1.0f;
    if (s_theta <  0.0f) s_theta += 1.0f;

    /* Lock detection: all four conditions must hold */
    alpha_abs = absf(s_alpha);
    vq_abs    = absf(vq);
    conditions_ok =
        (vq_abs    < PLL_LOCK_VQ_THRESH_V)  &&
        (s_freq_hz > PLL_LOCK_FREQ_MIN_HZ)  &&
        (s_freq_hz < PLL_LOCK_FREQ_MAX_HZ)  &&
        (alpha_abs > PLL_LOCK_ALPHA_MIN_V);

    if (conditions_ok) {
        if (s_lock_cnt < PLL_LOCK_COUNT_SAMPLES) {
            s_lock_cnt++;
        }
        s_unlock_cnt = 0U;
        if (s_lock_cnt >= PLL_LOCK_COUNT_SAMPLES) {
            s_locked = 1U;
        }
    } else {
        if (s_unlock_cnt < 0xFFFFU) {
            s_unlock_cnt++;
        }
        s_lock_cnt = 0U;
        if (s_unlock_cnt >= PLL_UNLOCK_COUNT_SAMPLES) {
            s_locked = 0U;
        }
    }

    return s_locked ? s_sin_out : 0.0f;
}

uint8_t PfcPll_IsLocked(void)
{
    return s_locked;
}

float PfcPll_GetFrequencyHz(void)
{
    return s_freq_hz;
}

float PfcPll_GetDcBiasV(void)
{
    return s_dc_bias;
}
