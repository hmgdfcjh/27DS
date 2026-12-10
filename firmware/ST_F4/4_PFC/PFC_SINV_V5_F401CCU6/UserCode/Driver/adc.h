#ifndef __ADC_H__
#define __ADC_H__

#include "stm32f4xx.h"


#define VDC_ADC_RAW g_adcResult[0]
#define IO_ADC_RAW  g_adcResult[1]
#define VO_ADC_RAW  g_adcResult[2]
#define IA_ADC_RAW  g_adcResult[3]
#define IB_ADC_RAW  g_adcResult[4]
#define IC_ADC_RAW  g_adcResult[5]
#define VA_ADC_RAW  g_adcResult[6]
#define VB_ADC_RAW  g_adcResult[7]
#define VC_ADC_RAW  g_adcResult[8]

extern uint16_t g_adcResult[9];

void AdcInit(void);

#endif
