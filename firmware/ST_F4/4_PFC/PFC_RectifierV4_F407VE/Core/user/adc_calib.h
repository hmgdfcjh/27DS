#ifndef __ADC_CALIB_H__
#define __ADC_CALIB_H__

#include "adc_convert.h"
#include "control.h"

/* 上电延迟后再自动校准 */
#define ADC_CALIB_POWERON_DELAY_MS   500u
#define ADC_CALIB_SAMPLE_COUNT       1000u
#define ADC_CALIB_DELAY_SAMPLES      ((uint32_t)((ADC_CALIB_POWERON_DELAY_MS * PWM_FREQ_HZ) / 1000u))

void AdcCalib_Init(void);
void AdcCalib_ProcessISR(void);
void AdcCalib_Request(void);
uint8_t AdcCalib_IsBusy(void);
uint8_t AdcCalib_IsReady(void);
float AdcCalib_GetBiasVin(uint8_t dma_idx);

#endif /* __ADC_CALIB_H__ */
