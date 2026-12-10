#include "debug_capture.h"
#include "adc_convert.h"
#include <string.h>

static DebugCaptureSample s_samples[DEBUG_CAPTURE_SAMPLE_COUNT];
static volatile uint16_t s_write_index;
static volatile uint16_t s_sample_count;
static volatile uint8_t s_state;
static volatile uint8_t s_fault_code;
static volatile uint32_t s_freeze_tick_ms;

static int16_t scale_i16(float value, float scale)
{
    float scaled = value * scale;

    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    return (int16_t)((scaled >= 0.0f) ? (scaled + 0.5f) : (scaled - 0.5f));
}

static uint16_t scale_u16(float value, float scale)
{
    float scaled = value * scale;

    if (scaled <= 0.0f) return 0U;
    if (scaled >= 65535.0f) return 65535U;
    return (uint16_t)(scaled + 0.5f);
}

void DebugCapture_Init(void)
{
    s_write_index = 0U;
    s_sample_count = 0U;
    s_state = DEBUG_CAPTURE_IDLE;
    s_fault_code = 0U;
    s_freeze_tick_ms = 0U;
    memset(s_samples, 0, sizeof(s_samples));
}

void DebugCapture_Arm(void)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    s_write_index = 0U;
    s_sample_count = 0U;
    s_fault_code = 0U;
    s_freeze_tick_ms = 0U;
    s_state = DEBUG_CAPTURE_ARMED;
    if (primask == 0U) {
        __enable_irq();
    }
}

void DebugCapture_PushISR(float vac, float iac, float vdc, float idc,
                          float modulation, float phase,
                          float iref, float iamp,
                          const volatile uint16_t *adc_raw)
{
    DebugCaptureSample *sample;

    if ((s_state != DEBUG_CAPTURE_ARMED) || (adc_raw == NULL)) {
        return;
    }

    sample = &s_samples[s_write_index];
    sample->iac_raw = adc_raw[ADC_PFC_IAC_DMA_IDX];
    sample->vdc_raw = adc_raw[ADC_PFC_VDC_DMA_IDX];
    sample->vac_raw = adc_raw[ADC_PFC_VAC_DMA_IDX];
    sample->idc_raw = adc_raw[ADC_PFC_IDC_DMA_IDX];
    sample->vac_deci_v = scale_i16(vac, 10.0f);
    sample->iac_centi_a = scale_i16(iac, 100.0f);
    sample->vdc_deci_v = scale_u16(vdc, 10.0f);
    sample->idc_centi_a = scale_i16(idc, 100.0f);
    sample->modulation_1e4 = scale_i16(modulation, 10000.0f);
    sample->phase_1e4 = scale_i16(phase, 10000.0f);
    sample->iref_centi_a = scale_i16(iref, 100.0f);
    sample->iamp_centi_a = scale_u16(iamp, 100.0f);

    s_write_index++;
    if (s_write_index >= DEBUG_CAPTURE_SAMPLE_COUNT) {
        s_write_index = 0U;
    }
    if (s_sample_count < DEBUG_CAPTURE_SAMPLE_COUNT) {
        s_sample_count++;
    }
}

void DebugCapture_FreezeISR(uint8_t fault_code)
{
    if (s_state != DEBUG_CAPTURE_ARMED) {
        return;
    }

    s_fault_code = fault_code;
    s_freeze_tick_ms = HAL_GetTick();
    s_state = DEBUG_CAPTURE_FROZEN;
}

uint8_t DebugCapture_GetState(void)
{
    return s_state;
}

uint8_t DebugCapture_GetFaultCode(void)
{
    return s_fault_code;
}

uint16_t DebugCapture_GetCount(void)
{
    return s_sample_count;
}

uint32_t DebugCapture_GetFreezeTickMs(void)
{
    return s_freeze_tick_ms;
}

uint8_t DebugCapture_GetSample(uint16_t chronological_index,
                               DebugCaptureSample *sample)
{
    uint16_t oldest;
    uint16_t physical_index;

    if ((sample == NULL) ||
        (s_state != DEBUG_CAPTURE_FROZEN) ||
        (chronological_index >= s_sample_count)) {
        return 0U;
    }

    oldest = (s_sample_count < DEBUG_CAPTURE_SAMPLE_COUNT) ? 0U : s_write_index;
    physical_index = (uint16_t)(oldest + chronological_index);
    if (physical_index >= DEBUG_CAPTURE_SAMPLE_COUNT) {
        physical_index = (uint16_t)(physical_index - DEBUG_CAPTURE_SAMPLE_COUNT);
    }
    *sample = s_samples[physical_index];
    return 1U;
}
