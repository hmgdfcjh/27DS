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

 
AdcCalcuDef g_inv3pVacA = {0};
AdcCalcuDef g_inv3pVacB = {0};
AdcCalcuDef g_inv3pVacC = {0};
AdcCalcuDef g_inv3pIacA = {0};
AdcCalcuDef g_inv3pIacB = {0};
AdcCalcuDef g_inv3pIacC = {0};
AdcCalcuDef g_inv3pVdc = {0};
AdcCorrectZero g_adcCorrectZero = {0};

uint16_t g_inv3pVacARaw = 0;
uint16_t g_inv3pVacBRaw = 0;
uint16_t g_inv3pVacCRaw = 0;
uint16_t g_inv3pIacARaw = 0;
uint16_t g_inv3pIacBRaw = 0;
uint16_t g_inv3pIacCRaw = 0;
uint16_t g_inv3pVdcRaw = 0;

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
    SampleParamConfig(&g_inv3pVacA, (0.048352f), (-92.93f));
    SampleParamConfig(&g_inv3pVacB, (0.048352f), (-92.93f));
    SampleParamConfig(&g_inv3pVacC, (0.048352f), (-92.93f));
    SampleParamConfig(&g_inv3pIacA, (-0.012088f), (23.052f));
    SampleParamConfig(&g_inv3pIacB, (-0.012088f), (23.052f));
    SampleParamConfig(&g_inv3pIacC, (-0.012088f), (23.052f));
    SampleParamConfig(&g_inv3pVdc,  (0.032234f), (0.0f)  );
}

// 双采样暂存
void Inv3pSampleRaw(void)
{
    g_inv3pVacARaw = VA_ADC_RAW;
    g_inv3pVacBRaw = VB_ADC_RAW;
    g_inv3pVacCRaw = VC_ADC_RAW;
    g_inv3pIacARaw = IA_ADC_RAW;
    g_inv3pIacBRaw = IB_ADC_RAW;
    g_inv3pIacCRaw = IC_ADC_RAW;
    g_inv3pVdcRaw = VDC_ADC_RAW;
}

// 采样计算
void Inv3pSampleCalculate(void)
{
    SampleTransfer(&g_inv3pVacA, (VA_ADC_RAW + g_inv3pVacARaw) >> 1);
    SampleTransfer(&g_inv3pVacB, (VB_ADC_RAW + g_inv3pVacBRaw) >> 1);
    SampleTransfer(&g_inv3pVacC, (VC_ADC_RAW + g_inv3pVacCRaw) >> 1);
    SampleTransfer(&g_inv3pIacA, (IA_ADC_RAW + g_inv3pIacARaw) >> 1);
    SampleTransfer(&g_inv3pIacB, (IB_ADC_RAW + g_inv3pIacBRaw) >> 1);
    SampleTransfer(&g_inv3pIacC, (IC_ADC_RAW + g_inv3pIacCRaw) >> 1);
    SampleTransfer(&g_inv3pVdc, (VDC_ADC_RAW + g_inv3pVdcRaw) >> 1);
}

