#ifndef __IDLE_H__
#define __IDLE_H__

#include "stm32f4xx.h"


#define CNT_1S_1MS           1000
// 额定AC电压频率
#define RATED_FREQ           (25.0f)
// 编码器的指令变量调节步长
// 频率调节步长为1Hz
// 输出线电压调节步长为0.25V
#define ENCODER_FREQ_STEP    (1.0f)
#define ENCODER_VAC_STEP     (0.05f)
// 编码器调节指令量的嵌位值
#define ENCODER_FREQ_MAX     (100.0f)
#define ENCODER_FREQ_MIN     (20.0f)
#define ENCODER_VAC_MAX      (38.0f)
#define ENCODER_VAC_MIN      (0.0f)
// 电源状态判断标志
#define INV_ON_FLAG          0x0001
#define IS_INV_ON            ((g_inv3pLoop.inv3pStatusFlag & INV_ON_FLAG) == INV_ON_FLAG)

extern float g_vdcFilter;
extern float g_vacRmsFilter;
extern float g_iacRmsFilter;
extern float g_vacRefEncoder;
extern float g_freqRefEncoder;

void EncoderDetect(void);
void AdcBiasCorrect(void);
void PowerOnOffSwitch(void);
void AcRmsDcFilter(void);
void SendDataToPc(void);
void LedBreath(void);
void OledFresh(void);

#endif
