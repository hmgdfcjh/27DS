#ifndef __SAMPLE_H__
#define __SAMPLE_H__

#include "stm32f4xx.h"


// 采样计算值的宏定义
#define    SINV_VA    g_sinvVacA.real
#define    SINV_VC    g_sinvVacC.real
#define    SINV_VAC   g_sinvVac
#define    SINV_IAC   g_sinvIac.real
#define    SINV_VDC   g_sinvVdc.real

// 采样计算结构体
typedef struct {
    uint16_t raw;     
    uint16_t rsv;     
    float k;          
    float b;          
    float real;
} AdcCalcuDef;

// 零偏校准结构体
typedef struct {
    uint16_t vaRealZero;
    uint16_t vcRealZero;
    uint16_t iacRealZero;
} AdcCorrectZero;

extern float g_sinvVac;
extern AdcCalcuDef g_sinvVacA;
extern AdcCalcuDef g_sinvVacC;
extern AdcCalcuDef g_sinvIac;
extern AdcCalcuDef g_sinvVdc;
extern AdcCorrectZero g_adcCorrectZero;

void SampleParamInit(void);
void SampleTransfer(AdcCalcuDef * AdcCalcuParam, uint16_t raw);
void SinvSampleCalculate(void);
void SinvSampleRaw(void);

#endif
