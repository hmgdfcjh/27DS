/****************************************************************************************
  * @file    sample.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "sample.h"
#include "adc.h"

 
AdcCalcuDef g_sinvVacA = {0};
AdcCalcuDef g_sinvVacC = {0};
AdcCalcuDef g_sinvIac = {0};
AdcCalcuDef g_sinvVdc = {0};
AdcCorrectZero g_adcCorrectZero = {0};

uint16_t g_sinvVacARaw = 0;
uint16_t g_sinvVacCRaw = 0;
uint16_t g_sinvIacRaw = 0;
uint16_t g_sinvVdcRaw = 0;

float g_sinvVac = (0.0f);

// 采样系数的赋值
void static inline SampleParamConfig(AdcCalcuDef * AdcCalcuParam, float k, float b)
{
    AdcCalcuParam->k = k;
    AdcCalcuParam->b = b;
}

// 采样结果计算
void SampleTransfer(AdcCalcuDef * AdcCalcuParam, uint16_t raw)
{
    AdcCalcuParam->raw = raw;
    AdcCalcuParam->real = AdcCalcuParam->raw * AdcCalcuParam->k + AdcCalcuParam->b;
}

// 采样系数的初始化
void SampleParamInit(void)
{
    SampleParamConfig(&g_sinvVacA, (0.048352f), (-92.93f));
    SampleParamConfig(&g_sinvVacC, (0.048352f), (-92.93f));
    SampleParamConfig(&g_sinvIac, (-0.012088f), (23.052f));
    SampleParamConfig(&g_sinvVdc,  (0.032234f), (0.0f)  );
}

// 双采样暂存
void SinvSampleRaw(void)
{
    g_sinvVacARaw = VA_ADC_RAW;
    g_sinvVacCRaw = VC_ADC_RAW;
    g_sinvIacRaw = IA_ADC_RAW;
    g_sinvVdcRaw = VDC_ADC_RAW;
}

// 采样计算
void SinvSampleCalculate(void)
{
    SampleTransfer(&g_sinvVacA, (VA_ADC_RAW + g_sinvVacARaw) >> 1);
    SampleTransfer(&g_sinvVacC, (VC_ADC_RAW + g_sinvVacCRaw) >> 1);
    SampleTransfer(&g_sinvIac, (IA_ADC_RAW + g_sinvIacRaw) >> 1);
    SampleTransfer(&g_sinvVdc, (VDC_ADC_RAW + g_sinvVdcRaw) >> 1);
    g_sinvVac = g_sinvVacA.real - g_sinvVacC.real;
}

