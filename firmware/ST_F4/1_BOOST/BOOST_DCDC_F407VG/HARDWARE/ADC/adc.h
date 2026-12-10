#ifndef __ADC_H
#define	__ADC_H


#include "stm32f10x.h"

enum
{
  ADC_SAMPLE_V1 = 0,
  ADC_SAMPLE_I1,
  ADC_SAMPLE_V2,
  ADC_SAMPLE_I2,
  ADC_SAMPLE_CHANNEL_COUNT
};

extern __IO uint16_t ADC_ConvertedValue[ADC_SAMPLE_CHANNEL_COUNT];
void Init_adc(void);

#endif /* __ADC_H */


