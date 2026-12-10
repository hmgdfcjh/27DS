#ifndef __DEBUG_CAPTURE_H__
#define __DEBUG_CAPTURE_H__

#include "main.h"

#define DEBUG_CAPTURE_SAMPLE_RATE_HZ  20000U
#define DEBUG_CAPTURE_SAMPLE_COUNT     2048U

#define DEBUG_CAPTURE_IDLE             0U
#define DEBUG_CAPTURE_ARMED            1U
#define DEBUG_CAPTURE_FROZEN           2U

typedef struct {
    uint16_t iac_raw;
    uint16_t vdc_raw;
    uint16_t vac_raw;
    uint16_t idc_raw;
    int16_t vac_deci_v;
    int16_t iac_centi_a;
    uint16_t vdc_deci_v;
    int16_t idc_centi_a;
    int16_t modulation_1e4;
    int16_t phase_1e4;
    int16_t iref_centi_a;
    uint16_t iamp_centi_a;
} DebugCaptureSample;

void DebugCapture_Init(void);
void DebugCapture_Arm(void);
void DebugCapture_PushISR(float vac, float iac, float vdc, float idc,
                          float modulation, float phase,
                          float iref, float iamp,
                          const volatile uint16_t *adc_raw);
void DebugCapture_FreezeISR(uint8_t fault_code);
uint8_t DebugCapture_GetState(void);
uint8_t DebugCapture_GetFaultCode(void);
uint16_t DebugCapture_GetCount(void);
uint32_t DebugCapture_GetFreezeTickMs(void);
uint8_t DebugCapture_GetSample(uint16_t chronological_index,
                               DebugCaptureSample *sample);

#endif /* __DEBUG_CAPTURE_H__ */
