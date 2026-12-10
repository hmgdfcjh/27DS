#include "voltage_control.h"
#include "voltage_sampling.h"
#include <math.h>

#define BASE_AMPLITUDE_CAL          (32.0f / 32.287f)
#define NO_LOAD_GAIN_U               1.0000f
#define NO_LOAD_GAIN_V               1.0000f
#define NO_LOAD_GAIN_W               1.0000f

#define LOAD_GAIN_U                  1.0004f
#define LOAD_GAIN_V                  1.0043f
#define LOAD_GAIN_W                  1.0126f
#define LOAD_ALPHA                   0.05f
#define FULL_LOAD_CURRENT_A          2.0f
#define LOAD_CURRENT_DEADBAND_A      0.10f
#define CURRENT_FEEDFORWARD_K        0.00575f
#define CURRENT_FEEDFORWARD_MAX      0.03f
#define MAX_LOAD_COMPENSATION        0.04f
#define CONTROL_PERIOD_S             0.1f
#define INTEGRAL_MIN                -10.0f
#define INTEGRAL_MAX                 10.0f
#define SOFT_START_STEP              0.0001f
#define CURRENT_RMS_SAMPLES          2000U

static volatile u8 control_running = 0U;
static volatile u8 closed_loop_enabled = 0U;
static volatile float soft_start = 0.0f;
static volatile float amplitude = BASE_AMPLITUDE_CAL;
static volatile float amplitude_test_scale = 1.0f;
static volatile float load_test_gain = 1.0f;

static volatile float gain_u = NO_LOAD_GAIN_U;
static volatile float gain_v = NO_LOAD_GAIN_V;
static volatile float gain_w = NO_LOAD_GAIN_W;
static volatile float load_factor = 0.0f;
static volatile float current_feedforward = 0.0f;
static volatile float pi_compensation = 0.0f;
static volatile float voltage_integral = 0.0f;
static volatile float output_current_rms = 0.0f;
static u32 processed_rms_sequence = 0U;

static volatile float current_square_sum = 0.0f;
static volatile float current_square_ready = 0.0f;
static volatile u16 current_sample_count = 0U;
static volatile u8 current_rms_ready = 0U;

static volatile u16 last_ccr_u = 1050U;
static volatile u16 last_ccr_v = 1050U;
static volatile u16 last_ccr_w = 1050U;

static float LimitFloat(float value, float minimum, float maximum)
{
    if (value > maximum) return maximum;
    if (value < minimum) return minimum;
    return value;
}

static float ApplyDeadband(float error)
{
    return (fabsf(error) < VOLTAGE_DEADBAND_V) ? 0.0f : error;
}

static void ResetLoadCompensation(void)
{
    voltage_integral = 0.0f;
    pi_compensation = 0.0f;
    current_feedforward = 0.0f;
    load_factor = 0.0f;
    amplitude = BASE_AMPLITUDE_CAL;
    gain_u = NO_LOAD_GAIN_U;
    gain_v = NO_LOAD_GAIN_V;
    gain_w = NO_LOAD_GAIN_W;
    current_square_sum = 0.0f;
    current_square_ready = 0.0f;
    current_sample_count = 0U;
    current_rms_ready = 0U;
    output_current_rms = 0.0f;
}

void VoltageControl_Init(void)
{
    control_running = 0U;
    closed_loop_enabled = 0U;
    soft_start = 0.0f;
    amplitude_test_scale = 1.0f;
    load_test_gain = 1.0f;
    processed_rms_sequence = 0U;
    last_ccr_u = 1050U;
    last_ccr_v = 1050U;
    last_ccr_w = 1050U;
    ResetLoadCompensation();
}

void VoltageControl_SetRunning(u8 running)
{
    control_running = (running != 0U) ? 1U : 0U;
    soft_start = 0.0f;
    processed_rms_sequence = VoltageSampling_GetSequence();
    ResetLoadCompensation();
}

void VoltageControl_CurrentSampleISR(float ia, float ic)
{
    float ib;

    if (control_running == 0U) return;
    ib = -ia - ic;
    current_square_sum += (ia * ia + ib * ib + ic * ic) / 3.0f;
    current_sample_count++;
    if (current_sample_count >= CURRENT_RMS_SAMPLES)
    {
        current_square_ready = current_square_sum /
                               (float)CURRENT_RMS_SAMPLES;
        current_square_sum = 0.0f;
        current_sample_count = 0U;
        current_rms_ready = 1U;
    }
}

void VoltageControl_SampleISR(float uv, float vw)
{
    (void)uv;
    (void)vw;
}

float VoltageControl_SoftStartStepISR(void)
{
    float value;

    if (control_running == 0U) return 0.0f;
    value = soft_start;
    if (value < 1.0f)
    {
        value += SOFT_START_STEP;
        if (value > 1.0f) value = 1.0f;
        soft_start = value;
    }
    return value;
}

void VoltageControl_Process(void)
{
    float rms_uv;
    float rms_vw;
    float voltage_average;
    float voltage_error;
    float candidate_integral;
    float load_factor_target;
    float effective_current;
    float target_gain;
    u32 sequence = VoltageSampling_GetSequence();

    if (current_rms_ready != 0U)
    {
        u32 primask = __get_PRIMASK();
        float square;
        __disable_irq();
        square = current_square_ready;
        current_rms_ready = 0U;
        if (primask == 0U) __enable_irq();
        output_current_rms = sqrtf(square);
    }

    if (sequence == processed_rms_sequence) return;
    processed_rms_sequence = sequence;
    if ((control_running == 0U) || (soft_start < 0.999f)) return;

    effective_current = output_current_rms;
    if (effective_current < LOAD_CURRENT_DEADBAND_A) effective_current = 0.0f;
    if (closed_loop_enabled != 0U)
        load_factor_target = LimitFloat(effective_current /
                                        FULL_LOAD_CURRENT_A, 0.0f, 1.0f);
    else
        load_factor_target = 0.0f;
    load_factor += LOAD_ALPHA * (load_factor_target - load_factor);

    target_gain = NO_LOAD_GAIN_U *
                  (1.0f + load_factor * (LOAD_GAIN_U - 1.0f));
    gain_u += LOAD_ALPHA * (target_gain - gain_u);
    target_gain = NO_LOAD_GAIN_V *
                  (1.0f + load_factor * (LOAD_GAIN_V - 1.0f));
    gain_v += LOAD_ALPHA * (target_gain - gain_v);
    target_gain = NO_LOAD_GAIN_W *
                  (1.0f + load_factor * (LOAD_GAIN_W - 1.0f));
    gain_w += LOAD_ALPHA * (target_gain - gain_w);

    gain_u = LimitFloat(gain_u, VOLTAGE_GAIN_MIN, VOLTAGE_GAIN_MAX);
    gain_v = LimitFloat(gain_v, VOLTAGE_GAIN_MIN, VOLTAGE_GAIN_MAX);
    gain_w = LimitFloat(gain_w, VOLTAGE_GAIN_MIN, VOLTAGE_GAIN_MAX);

    if (closed_loop_enabled != 0U)
        current_feedforward = LimitFloat(CURRENT_FEEDFORWARD_K *
                                         effective_current,
                                         0.0f, CURRENT_FEEDFORWARD_MAX);
    else
        current_feedforward = 0.0f;

    if (closed_loop_enabled != 0U)
    {
        /* Only UV and VW are independently sampled ADC channels. */
        rms_uv = VoltageSampling_GetRmsUV();
        rms_vw = VoltageSampling_GetRmsVW();
        voltage_average = (rms_uv + rms_vw) * 0.5f;
        voltage_error = ApplyDeadband(VOLTAGE_TARGET_RMS_V - voltage_average);

        candidate_integral = LimitFloat(voltage_integral +
                                        voltage_error * CONTROL_PERIOD_S,
                                        INTEGRAL_MIN, INTEGRAL_MAX);
        if (!((pi_compensation >= MAX_LOAD_COMPENSATION) &&
              (voltage_error > 0.0f)) &&
            !((pi_compensation <= 0.0f) && (voltage_error < 0.0f)))
        {
            voltage_integral = candidate_integral;
        }

        pi_compensation = LimitFloat(VOLTAGE_KP * voltage_error +
                                     VOLTAGE_KI * voltage_integral,
                                     0.0f, MAX_LOAD_COMPENSATION);

        if (voltage_average > 32.10f)
        {
            pi_compensation *= 0.8f;
            voltage_integral *= 0.8f;
        }

        /* Unloading must return all load-only compensation to zero. */
        if (load_factor_target < 0.03f)
        {
            pi_compensation *= 0.8f;
            voltage_integral *= 0.8f;
        }
    }
    else
    {
        pi_compensation = 0.0f;
        voltage_integral = 0.0f;
    }

    amplitude = BASE_AMPLITUDE_CAL *
                (1.0f + current_feedforward + pi_compensation);
    amplitude = LimitFloat(amplitude, BASE_AMPLITUDE_CAL,
                           BASE_AMPLITUDE_CAL *
                           (1.0f + CURRENT_FEEDFORWARD_MAX +
                            MAX_LOAD_COMPENSATION));
}

float VoltageControl_ApplyPhase(float modulation, u8 phase)
{
    float phase_gain;
    float result;

    if (phase == 0U) phase_gain = gain_u;
    else if (phase == 1U) phase_gain = gain_v;
    else phase_gain = gain_w;
    result = modulation * amplitude * load_test_gain * phase_gain;
    return LimitFloat(result, -VOLTAGE_MODULATION_LIMIT,
                       VOLTAGE_MODULATION_LIMIT);
}

float VoltageControl_GetReferenceScale(void)
{
    /* Enter the fast PR reference path so load compensation cannot be
       cancelled by invt_loop(). */
    return amplitude * amplitude_test_scale * load_test_gain;
}

void VoltageControl_SetAmplitudeTest(float scale)
{
    amplitude_test_scale = LimitFloat(scale, 0.80f, 1.05f);
}

void VoltageControl_SetLoadTestGain(float gain)
{
    load_test_gain = LimitFloat(gain, 1.0f, 1.03f);
}

void VoltageControl_SetClosedLoop(u8 enabled)
{
    closed_loop_enabled = (enabled != 0U) ? 1U : 0U;
    voltage_integral = 0.0f;
    pi_compensation = 0.0f;
    processed_rms_sequence = VoltageSampling_GetSequence();
}

u8 VoltageControl_GetClosedLoop(void) { return closed_loop_enabled; }

void VoltageControl_RecordCCR(u16 ccr_u, u16 ccr_v, u16 ccr_w)
{
    last_ccr_u = ccr_u;
    last_ccr_v = ccr_v;
    last_ccr_w = ccr_w;
}

float VoltageControl_GetRmsUV(void) { return VoltageSampling_GetRmsUV(); }
float VoltageControl_GetRmsVW(void) { return VoltageSampling_GetRmsVW(); }
float VoltageControl_GetRmsUW(void) { return VoltageSampling_GetRmsUW(); }
float VoltageControl_GetAmplitude(void) { return amplitude; }
float VoltageControl_GetAmplitudeTest(void) { return amplitude_test_scale; }
float VoltageControl_GetLoadTestGain(void) { return load_test_gain; }
float VoltageControl_GetGainU(void) { return gain_u; }
float VoltageControl_GetGainV(void) { return gain_v; }
float VoltageControl_GetGainW(void) { return gain_w; }
float VoltageControl_GetLoadFactor(void) { return load_factor; }
float VoltageControl_GetCurrentRms(void) { return output_current_rms; }
float VoltageControl_GetCurrentFeedforward(void) { return current_feedforward; }
float VoltageControl_GetPiCompensation(void) { return pi_compensation; }
float VoltageControl_GetIntegral(void) { return voltage_integral; }
u16 VoltageControl_GetCcrU(void) { return last_ccr_u; }
u16 VoltageControl_GetCcrV(void) { return last_ccr_v; }
u16 VoltageControl_GetCcrW(void) { return last_ccr_w; }
