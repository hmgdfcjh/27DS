#ifndef __SAMPLE_H__
#define __SAMPLE_H__

#include "stm32f4xx.h"


// 采样计算值的宏定义
#define    INV3P_VA    g_inv3pVacA.real
#define    INV3P_VB    g_inv3pVacB.real
#define    INV3P_VC    g_inv3pVacC.real
#define    INV3P_IA    g_inv3pIacA.real
#define    INV3P_IB    g_inv3pIacB.real
#define    INV3P_IC    g_inv3pIacC.real
#define    INV3P_VDC   g_inv3pVdc.real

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
    uint16_t vbRealZero;
    uint16_t vcRealZero;
    uint16_t iaRealZero;
    uint16_t ibRealZero;
    uint16_t icRealZero;
} AdcCorrectZero;

extern AdcCalcuDef g_inv3pVacA;
extern AdcCalcuDef g_inv3pVacB;
extern AdcCalcuDef g_inv3pVacC;
extern AdcCalcuDef g_inv3pIacA;
extern AdcCalcuDef g_inv3pIacB;
extern AdcCalcuDef g_inv3pIacC;
extern AdcCalcuDef g_inv3pVdc;
extern AdcCorrectZero g_adcCorrectZero;

void SampleParamInit(void);
void SampleTransfer(AdcCalcuDef * AdcCalcuParam, uint16_t raw);
void Inv3pSampleCalculate(void);
void Inv3pSampleRaw(void);

#endif
