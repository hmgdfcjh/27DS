#include "voltage_sampling.h"
#include <math.h>

#define ADC_FULL_SCALE_COUNTS        4095.0f
#define OFFSET_CALIBRATION_SAMPLES   2048U
#define RMS_CYCLE_COUNT                 5U
#define RMS_MAX_SAMPLES              5200U
#define RMS_ALPHA                       0.1f

static u16 raw_buffer_ch1[RMS_MAX_SAMPLES];
static u16 raw_buffer_ch2[RMS_MAX_SAMPLES];
static volatile u16 window_index = 0U;
static volatile u16 window_target = 2000U;
static volatile u8 window_ready = 0U;

static volatile u32 offset_count = 0U;
static volatile float offset_sum_ch1 = 0.0f;
static volatile float offset_sum_ch2 = 0.0f;
static volatile u8 offsets_ready = 0U;

static volatile float adc_vref = VOLTAGE_ADC_VREF_DEFAULT;
static volatile float offset_ch1 = VOLTAGE_OFFSET_DEFAULT_CH1;
static volatile float offset_ch2 = VOLTAGE_OFFSET_DEFAULT_CH2;
static volatile float voltage_gain_ch1 = VOLTAGE_GAIN_DEFAULT_CH1;
static volatile float voltage_gain_ch2 = VOLTAGE_GAIN_DEFAULT_CH2;
static volatile float rms_uv = 0.0f;
static volatile float rms_vw = 0.0f;
static volatile float rms_uw = 0.0f;
static volatile u32 rms_sequence = 0U;
static volatile u16 raw_min_ch1 = 0U;
static volatile u16 raw_max_ch1 = 0U;
static volatile u16 raw_min_ch2 = 0U;
static volatile u16 raw_max_ch2 = 0U;
static float rms_history_uv[3] = {0.0f, 0.0f, 0.0f};
static float rms_history_vw[3] = {0.0f, 0.0f, 0.0f};
static float rms_history_uw[3] = {0.0f, 0.0f, 0.0f};
static u8 rms_history_count = 0U;
static u8 rms_history_index = 0U;

static float RawToPinVoltage(u16 raw)
{
    return (float)raw * adc_vref / ADC_FULL_SCALE_COUNTS;
}

static u16 CalculateWindowSamples(float frequency_hz)
{
    float samples_per_cycle;
    u32 samples;

    if (frequency_hz < 1.0f) frequency_hz = 50.0f;
    samples_per_cycle = 20000.0f / frequency_hz;
    samples = (u32)(samples_per_cycle + 0.5f) * RMS_CYCLE_COUNT;
    if (samples < 1000U) samples = 1000U;
    if (samples > RMS_MAX_SAMPLES) samples = RMS_MAX_SAMPLES;
    return (u16)samples;
}

static float Median3(float a, float b, float c)
{
    if (a > b) { float temporary = a; a = b; b = temporary; }
    if (b > c) { float temporary = b; b = c; c = temporary; }
    if (a > b) { float temporary = a; a = b; b = temporary; }
    return b;
}

void VoltageSampling_Init(void)
{
    window_index = 0U;
    window_target = 2000U;
    window_ready = 0U;
    offset_count = 0U;
    offset_sum_ch1 = 0.0f;
    offset_sum_ch2 = 0.0f;
    offsets_ready = 0U;
    adc_vref = VOLTAGE_ADC_VREF_DEFAULT;
    offset_ch1 = VOLTAGE_OFFSET_DEFAULT_CH1;
    offset_ch2 = VOLTAGE_OFFSET_DEFAULT_CH2;
    voltage_gain_ch1 = VOLTAGE_GAIN_DEFAULT_CH1;
    voltage_gain_ch2 = VOLTAGE_GAIN_DEFAULT_CH2;
    rms_uv = 0.0f;
    rms_vw = 0.0f;
    rms_uw = 0.0f;
    rms_sequence = 0U;
    raw_min_ch1 = 0U;
    raw_max_ch1 = 0U;
    raw_min_ch2 = 0U;
    raw_max_ch2 = 0U;
    rms_history_count = 0U;
    rms_history_index = 0U;
}

void VoltageSampling_SampleISR(u16 raw_ch1, u16 raw_ch2,
                               u8 pwm_running, float output_frequency_hz)
{
    if (pwm_running == 0U)
    {
        offset_sum_ch1 += RawToPinVoltage(raw_ch1);
        offset_sum_ch2 += RawToPinVoltage(raw_ch2);
        offset_count++;
        if (offset_count >= OFFSET_CALIBRATION_SAMPLES)
        {
            offset_ch1 = offset_sum_ch1 / (float)offset_count;
            offset_ch2 = offset_sum_ch2 / (float)offset_count;
            offset_sum_ch1 = 0.0f;
            offset_sum_ch2 = 0.0f;
            offset_count = 0U;
            offsets_ready = 1U;
        }
        window_index = 0U;
        window_ready = 0U;
        return;
    }

    if (window_ready != 0U) return;
    if (window_index == 0U)
        window_target = CalculateWindowSamples(output_frequency_hz);

    raw_buffer_ch1[window_index] = raw_ch1;
    raw_buffer_ch2[window_index] = raw_ch2;
    window_index++;
    if (window_index >= window_target) window_ready = 1U;
}

void VoltageSampling_ConvertInstant(u16 raw_ch1, u16 raw_ch2,
                                    float *uv, float *vw)
{
    if (uv != 0)
        *uv = (RawToPinVoltage(raw_ch1) - offset_ch1) * voltage_gain_ch1;
    if (vw != 0)
        *vw = (RawToPinVoltage(raw_ch2) - offset_ch2) * voltage_gain_ch2;
}

void VoltageSampling_Process(void)
{
    float sum_ch1 = 0.0f;
    float sum_ch2 = 0.0f;
    float square_uv = 0.0f;
    float square_vw = 0.0f;
    float square_uw = 0.0f;
    float mean_ch1;
    float mean_ch2;
    float new_uv;
    float new_vw;
    float new_uw;
    u16 count;
    u16 index;
    u16 minimum_ch1 = 4095U;
    u16 maximum_ch1 = 0U;
    u16 minimum_ch2 = 4095U;
    u16 maximum_ch2 = 0U;

    if (window_ready == 0U) return;
    count = window_target;

    /* First pass: obtain an independent DC midpoint for each channel. */
    for (index = 0U; index < count; index++)
    {
        if (raw_buffer_ch1[index] < minimum_ch1) minimum_ch1 = raw_buffer_ch1[index];
        if (raw_buffer_ch1[index] > maximum_ch1) maximum_ch1 = raw_buffer_ch1[index];
        if (raw_buffer_ch2[index] < minimum_ch2) minimum_ch2 = raw_buffer_ch2[index];
        if (raw_buffer_ch2[index] > maximum_ch2) maximum_ch2 = raw_buffer_ch2[index];
        sum_ch1 += RawToPinVoltage(raw_buffer_ch1[index]);
        sum_ch2 += RawToPinVoltage(raw_buffer_ch2[index]);
    }
    mean_ch1 = sum_ch1 / (float)count;
    mean_ch2 = sum_ch2 / (float)count;

    /* Second pass: remove each midpoint before squaring. */
    for (index = 0U; index < count; index++)
    {
        float ac_ch1 = (RawToPinVoltage(raw_buffer_ch1[index]) - mean_ch1) *
                       voltage_gain_ch1;
        float ac_ch2 = (RawToPinVoltage(raw_buffer_ch2[index]) - mean_ch2) *
                       voltage_gain_ch2;
        float ac_uw = ac_ch1 + ac_ch2;
        square_uv += ac_ch1 * ac_ch1;
        square_vw += ac_ch2 * ac_ch2;
        square_uw += ac_uw * ac_uw;
    }

    new_uv = sqrtf(square_uv / (float)count);
    new_vw = sqrtf(square_vw / (float)count);
    new_uw = sqrtf(square_uw / (float)count);

    raw_min_ch1 = minimum_ch1;
    raw_max_ch1 = maximum_ch1;
    raw_min_ch2 = minimum_ch2;
    raw_max_ch2 = maximum_ch2;

    rms_history_uv[rms_history_index] = new_uv;
    rms_history_vw[rms_history_index] = new_vw;
    rms_history_uw[rms_history_index] = new_uw;
    rms_history_index = (u8)((rms_history_index + 1U) % 3U);
    if (rms_history_count < 3U) rms_history_count++;
    if (rms_history_count >= 3U)
    {
        new_uv = Median3(rms_history_uv[0], rms_history_uv[1], rms_history_uv[2]);
        new_vw = Median3(rms_history_vw[0], rms_history_vw[1], rms_history_vw[2]);
        new_uw = Median3(rms_history_uw[0], rms_history_uw[1], rms_history_uw[2]);
    }

    if (rms_sequence == 0U)
    {
        rms_uv = new_uv;
        rms_vw = new_vw;
        rms_uw = new_uw;
    }
    else
    {
        rms_uv += RMS_ALPHA * (new_uv - rms_uv);
        rms_vw += RMS_ALPHA * (new_vw - rms_vw);
        rms_uw += RMS_ALPHA * (new_uw - rms_uw);
    }

    /* Whole-cycle means provide slow, drift-free midpoint tracking. */
    offset_ch1 = mean_ch1;
    offset_ch2 = mean_ch2;
    offsets_ready = 1U;
    rms_sequence++;
    window_index = 0U;
    window_ready = 0U;
}

void VoltageSampling_SetGainCh1(float gain)
{
    if ((gain >= 1.0f) && (gain <= 100.0f)) voltage_gain_ch1 = gain;
}

void VoltageSampling_SetGainCh2(float gain)
{
    if ((gain >= 1.0f) && (gain <= 100.0f)) voltage_gain_ch2 = gain;
}

void VoltageSampling_SetAdcVref(float vref)
{
    if ((vref >= 2.8f) && (vref <= 3.6f)) adc_vref = vref;
}

float VoltageSampling_GetOffsetCh1(void) { return offset_ch1; }
float VoltageSampling_GetOffsetCh2(void) { return offset_ch2; }
float VoltageSampling_GetGainCh1(void) { return voltage_gain_ch1; }
float VoltageSampling_GetGainCh2(void) { return voltage_gain_ch2; }
float VoltageSampling_GetAdcVref(void) { return adc_vref; }
float VoltageSampling_GetRmsUV(void) { return rms_uv; }
float VoltageSampling_GetRmsVW(void) { return rms_vw; }
float VoltageSampling_GetRmsUW(void) { return rms_uw; }
u32 VoltageSampling_GetSequence(void) { return rms_sequence; }
u8 VoltageSampling_OffsetsReady(void) { return offsets_ready; }
u16 VoltageSampling_GetRawMinCh1(void) { return raw_min_ch1; }
u16 VoltageSampling_GetRawMaxCh1(void) { return raw_max_ch1; }
u16 VoltageSampling_GetRawMinCh2(void) { return raw_min_ch2; }
u16 VoltageSampling_GetRawMaxCh2(void) { return raw_max_ch2; }
