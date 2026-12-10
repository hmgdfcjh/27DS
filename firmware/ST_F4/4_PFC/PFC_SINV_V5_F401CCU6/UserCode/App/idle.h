#ifndef __IDLE_H__
#define __IDLE_H__

#include "stm32f4xx.h"


#define CNT_1S_1MS           1000
// 编码器的指令变量调节步长
// 直流整流电压调节步长为0.5V
#define ENCODER_VDC_STEP     (0.5f)
// 编码器调节指令量的嵌位值
#define ENCODER_VDC_MAX      (70.0f)
#define ENCODER_VDC_MIN      (15.0f)
// 无功电流调节步长为0.1A
#define ENCODER_INACT_STEP   (0.1f)
// 编码器调节电流相位的嵌位值
#define ENCODER_INACT_MAX    (2.0f)
#define ENCODER_INACT_MIN    (-2.0f)
// 电源状态判断标志
#define INV_ON_FLAG          0x0001
#define IS_INV_ON            ((g_sinvLoop.sinvStatusFlag & INV_ON_FLAG) == INV_ON_FLAG)

extern float g_vdcFilter;
extern float g_vacRmsFilter;
extern float g_iacRmsFilter;
extern float g_vdcRefEncoder;
extern float g_iacInactiveRefEncoder;
extern float g_freqFilter;
extern float g_dcBiasOfAcVolt;
extern float g_dcBiasOfAcCurr;

void EncoderDetect(void);
void AdcBiasCorrect(void);
void PowerOnOffSwitch(void);
void AcRmsDcFilter(void);
void SendDataToPc(void);
void LedBreath(void);
void OledFresh(void);

#endif
