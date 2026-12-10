/****************************************************************************************
  * @file    idle.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "idle.h"
#include "irq.h"
#include "oled.h"
#include "gpio.h"
#include "uart.h"
#include "adc.h"
#include "inv3p.h"
#include "sample.h"
#include "protect.h"
#include "math.h"
#include "tim.h"


// 滤波的变量
float g_vdcFilter = (0.0f);
float g_vacRmsFilter = (0.0f);
float g_iacRmsFilter = (0.0f);
// 编码器调节的指令值变量
float g_vacRefEncoder = (0.0f);
float g_freqRefEncoder = RATED_FREQ;
// 编码器模式：1表示调节AC电压幅值  0表示调节频率
uint16_t g_encodeMode = 1;


// 编码器的旋转检测函数
void EncoderDetect(void)
{
    static float maxVacRef;
    static uint16_t encoder1StatusDly;
    static uint16_t encoder3StatusDly;

    // 根据直流电压Vdc计算交流RMS电压指令的最大最小限幅值
    // 交流RMS线电压指令最大限幅为38V与(Vdc*0.62)取小
    // 交流线电压峰值不得超过直流电压，因此RMS的极限值为Vdc/sqrt(2)
    maxVacRef = MIN((g_vdcFilter * (0.62f)), ENCODER_VAC_MAX);
    CLAMP(g_vacRefEncoder, maxVacRef, (0.0f));
    // 判断编码器调节量，在电压幅值和频率之间切换
    if ((!ENCODE3_STATUS) && encoder3StatusDly) {
        if (g_encodeMode == 1) {
            g_encodeMode = 0;
        } else {
            g_encodeMode = 1;
        }
    }

    if (g_encodeMode == 1) {
        // 交流RMS电压指令调节
        if ((!ENCODE1_STATUS) && encoder1StatusDly) {
            if (ENCODE2_STATUS == 1) { // 若为逆时针旋转，交流RMS电压指令增大
                if ((g_vacRefEncoder + ENCODER_VAC_STEP) <= maxVacRef) {
                    g_vacRefEncoder += ENCODER_VAC_STEP;
                } else {
                    g_vacRefEncoder = maxVacRef;
                }
            } else { // 若为顺时针旋转，交流RMS电压指令减小
                if ((g_vacRefEncoder - ENCODER_VAC_STEP) >= ENCODER_VAC_MIN) {
                    g_vacRefEncoder -= ENCODER_VAC_STEP;
                } else {
                    g_vacRefEncoder = ENCODER_VAC_MIN;
                }
            }
        }
    } else {
        // 交流频率指令调节
        if ((!ENCODE1_STATUS) && encoder1StatusDly) {
            if (ENCODE2_STATUS == 1) { // 若为逆时针旋转，频率指令增大
                if ((g_freqRefEncoder + ENCODER_FREQ_STEP) <= ENCODER_FREQ_MAX) {
                    g_freqRefEncoder += ENCODER_FREQ_STEP;
                } else {
                    g_freqRefEncoder = ENCODER_FREQ_MAX;
                }
            } else { // 若为顺时针旋转，频率指令减小
                if ((g_freqRefEncoder - ENCODER_FREQ_STEP) >= ENCODER_FREQ_MIN) {
                    g_freqRefEncoder -= ENCODER_FREQ_STEP;
                } else {
                    g_freqRefEncoder = ENCODER_FREQ_MIN;
                }
            }
        }
    }

    encoder1StatusDly = ENCODE1_STATUS;
    encoder3StatusDly = ENCODE3_STATUS;
}

// 长按按键CLR超过1s进行采样零偏校准
void AdcBiasCorrect(void)
{
    uint8_t i;
    static uint16_t keyStatusCnt = 0;
    static uint16_t keyLongPress = 0;

    // 按键按下后开始计时
    if (KEY_STATUS == 0) {
        keyStatusCnt++;
        if (keyStatusCnt > CNT_1S_1MS) {
            keyStatusCnt = CNT_1S_1MS;
            keyLongPress = 1;
        }
    } else {
        keyStatusCnt = 0;
    }
    
    // 按下超过1s；关机状态；输入输出电容残余电压都泄放完成后就开始校准
    if ((IS_INV_ON == FALSE) && (keyLongPress == 1) && (keyStatusCnt == 0) && (g_vacRmsFilter < (5.0f))) {
        keyLongPress = 0;
        // 取8次的零偏值求平均
        for (i = 0; i < 16; i++) {
            g_adcCorrectZero.vaRealZero += VA_ADC_RAW;
            g_adcCorrectZero.vbRealZero += VB_ADC_RAW;
            g_adcCorrectZero.vcRealZero += VC_ADC_RAW;
            g_adcCorrectZero.iaRealZero += IA_ADC_RAW;
            g_adcCorrectZero.ibRealZero += IB_ADC_RAW;
            g_adcCorrectZero.icRealZero += IC_ADC_RAW;
            DelayUs(100);
        }
        g_adcCorrectZero.vaRealZero = g_adcCorrectZero.vaRealZero >> 4;
        g_adcCorrectZero.vbRealZero = g_adcCorrectZero.vbRealZero >> 4;
        g_adcCorrectZero.vcRealZero = g_adcCorrectZero.vcRealZero >> 4;
        g_adcCorrectZero.iaRealZero = g_adcCorrectZero.iaRealZero >> 4;
        g_adcCorrectZero.ibRealZero = g_adcCorrectZero.ibRealZero >> 4;
        g_adcCorrectZero.icRealZero = g_adcCorrectZero.icRealZero >> 4;
        // 计算校准零偏值
        g_inv3pVacA.b = g_adcCorrectZero.vaRealZero * g_inv3pVacA.k * (-1.0f);
        g_inv3pVacB.b = g_adcCorrectZero.vbRealZero * g_inv3pVacB.k * (-1.0f);
        g_inv3pVacC.b = g_adcCorrectZero.vcRealZero * g_inv3pVacC.k * (-1.0f);
        g_inv3pIacA.b = g_adcCorrectZero.iaRealZero * g_inv3pIacA.k * (-1.0f);
        g_inv3pIacB.b = g_adcCorrectZero.ibRealZero * g_inv3pIacB.k * (-1.0f);
        g_inv3pIacC.b = g_adcCorrectZero.icRealZero * g_inv3pIacC.k * (-1.0f);
        // 计算完零偏值后原始值清零
        g_adcCorrectZero.vaRealZero = 0;
        g_adcCorrectZero.vbRealZero = 0;
        g_adcCorrectZero.vcRealZero = 0;
        g_adcCorrectZero.iaRealZero = 0;
        g_adcCorrectZero.ibRealZero = 0;
        g_adcCorrectZero.icRealZero = 0;
        // 若校准后的零偏置误差太大超过15%，则舍弃
        if ((g_inv3pIacA.b > (25.0f)) || (g_inv3pIacA.b < (21.0f))) {
            g_inv3pIacA.b = (23.052f);
        }
        if ((g_inv3pIacB.b > (25.0f)) || (g_inv3pIacB.b < (21.0f))) {
            g_inv3pIacB.b = (23.052f);
        }
        if ((g_inv3pIacC.b > (25.0f)) || (g_inv3pIacC.b < (21.0f))) {
            g_inv3pIacC.b = (23.052f);
        }
        if ((g_inv3pVacA.b < (-103.0f)) || (g_inv3pVacA.b > (-83.0f))) {
            g_inv3pVacA.b = (-92.93f);
        }
        if ((g_inv3pVacB.b < (-103.0f)) || (g_inv3pVacB.b > (-83.0f))) {
            g_inv3pVacB.b = (-92.93f);
        }
        if ((g_inv3pVacC.b < (-103.0f)) || (g_inv3pVacC.b > (-83.0f))) {
            g_inv3pVacC.b = (-92.93f);
        }
    }
}

// 主功率的开关机处理函数
void PowerOnOffSwitch(void)
{
    static uint16_t outputRecoverStatus = 0;

    // 如果开关机开关打开/无故障发生/输出电压<3V，则执行开机逻辑
    if ((ONOFF_STATUS == POWER_ON) && (g_inv3pLoop.inv3pFaultFlag == 0) && (outputRecoverStatus == 1)) {
        if (IS_INV_ON == FALSE) {                                              // 如果开机标志位复位
            Inv3pPwmOn();                                                      // 开启PWM输出
            LED_YELLOW_ON;                                                     // 点亮黄色电源运行状态指示灯
            g_inv3pLoop.inv3pStatusFlag |= INV_ON_FLAG;                        // 电源开机标志位置位
        }
    } else { // 如果收到关机指令或故障发生，则执行关机逻辑
        Inv3pPwmOff();                                                         // 关闭PWM输出
        LED_YELLOW_OFF;                                                        // 熄灭电源运行指示灯
        g_inv3pLoop.inv3pStatusFlag &= (~INV_ON_FLAG);                         // 电源开机标志位复位
        Inv3pLoopClear();                                                      // 闭环PI控制器复位
        // 输出电压不超过3V时才能开机，确保电容残压泄放完
        if (g_vacRmsFilter < (3.0f)) {
            outputRecoverStatus = 1;
        } else {
            outputRecoverStatus = 0;
        }
        // 关机后指令值复位
        g_vacRefEncoder = (0.0f);
        g_freqRefEncoder = RATED_FREQ;
        g_encodeMode = 1;
    }
}

// 交流RMS计算与直流滤波
void AcRmsDcFilter(void)
{
    float avgOfVacLine;
    float avgOfIac;

    // 计算直流电压的平均值
    LowPassFilter(&g_vdcFilter, &INV3P_VDC, (0.99f));

    // 计算三相交流输出线电压的RMS平均值
    // 对三相交流线电压绝对值求平均 0.6351=0.333*1.1*1.732
    // 0.333为三相平均;1.1为正弦波平均值到RMS值的比例系数;1.732为相到线电压比例系数
    avgOfVacLine = (ABS(INV3P_VA) + ABS(INV3P_VB) + ABS(INV3P_VC)) * (0.6351f);
    LowPassFilter(&g_vacRmsFilter, &avgOfVacLine, (0.995f));

    // 计算三相交流输出相电流的RMS平均值
    // 对三相交流相电流绝对值求平均 0.3666=0.333*1.1
    // 0.333为三相平均/1.1为正弦波平均值到RMS值的比例系数/1.732为相到线电压比例系数
    avgOfIac = (ABS(INV3P_IA) + ABS(INV3P_IB) + ABS(INV3P_IC)) * (0.3666f);
    if (IS_INV_ON == FALSE) {
        g_iacRmsFilter = (0.0f);
    } else {
        LowPassFilter(&g_iacRmsFilter, &avgOfIac, (0.995f));
    }
}

// 电源参数串口上报函数
void SendDataToPc(void)
{
    // 变量乘以100后通过串口上报
    g_sendToPC.readVoRefX100 = (uint16_t) (g_vacRefEncoder * (100.0f));
    g_sendToPC.readFreqRefX100 = (uint16_t) (g_freqRefEncoder * (100.0f));
    g_sendToPC.vdcX100 = (uint16_t) (g_vdcFilter * (100.0f));
    g_sendToPC.vacRmsX100 = (uint16_t) (g_vacRmsFilter * (100.0f));
    g_sendToPC.iacRmsX100 = (uint16_t) (g_iacRmsFilter * (100.0f));
    g_sendToPC.invFaultFlag = g_inv3pLoop.inv3pFaultFlag;
    // 开始DMA传输
    SendBytesToPc(sizeof(g_sendToPC));
}

// 绿色LED狗灯翻转
void LedBreath(void)
{
    GpioOutputToggle(GPIOC, GPIO_Pin_15);
}

// OLED显示刷新函数
// OLED屏实时显示逆变器的直流输入电压和电流，以及交流输出电压的有效值
void OledFresh(void)
{
    uint16_t vdcInteger, vdcFraction;
    uint16_t vacInteger, vacFraction;
    uint16_t iacInteger, iacFraction;
    uint16_t freqInteger, freqFraction;

    // 计算需要在OLED显示的电压/电流变量的整数位和两位小数位
    vdcInteger = (uint16_t) g_vdcFilter;
    vdcFraction = (uint16_t) ((g_vdcFilter - (uint16_t) (g_vdcFilter)) * (100.0f));
    vacInteger = (uint16_t) g_vacRmsFilter;
    vacFraction = (uint16_t) ((g_vacRmsFilter - (uint16_t) (g_vacRmsFilter)) * (100.0f));
    iacInteger = (uint16_t) g_iacRmsFilter;
    iacFraction = (uint16_t) ((g_iacRmsFilter - (uint16_t) (g_iacRmsFilter)) * (100.0f));
    freqInteger = (uint16_t) g_freqRefEncoder;
    freqFraction = (uint16_t) ((g_freqRefEncoder - (uint16_t) (g_freqRefEncoder)) * (100.0f));

    // 直流电压的显示
    OledShowString(0, 0, "Vdc:", 16);
    if (g_vdcFilter < 0) {
        OledShowString(40, 0, "-", 16);
    } else {
        OledShowString(40, 0, " ", 16);
    }
    OledShowNum(48, 0, vdcInteger, 3, 16);
    OledShowString(72, 0, ".", 16);
    if (vdcFraction < 10) {
        OledShowNum(80, 0, 0, 1, 16);
        OledShowNum(88, 0, vdcFraction, 1, 16);
    } else {
        OledShowNum(80, 0, vdcFraction, 2, 16);
    }
    OledShowString(96, 0, "V", 16);
    // 交流线电压有效值的显示
    OledShowString(0, 2, "Vac:", 16);
    if (g_vacRmsFilter < 0) {
        OledShowString(40, 2, "-", 16);
    } else {
        OledShowString(40, 2, " ", 16);
    }
    OledShowNum(48, 2, vacInteger, 3, 16);
    OledShowString(72, 2, ".", 16);
    if (vacFraction < 10) {
        OledShowNum(80, 2, 0, 1, 16);
        OledShowNum(88, 2, vacFraction, 1, 16);
    } else {
        OledShowNum(80, 2, vacFraction, 2, 16);
    }
    OledShowString(96, 2, "V", 16);
    // 交流相电流有效值的显示
    OledShowString(0, 4, "Iac:", 16);
    if (g_iacRmsFilter < 0) {
        OledShowString(40, 4, "-", 16);
    } else {
        OledShowString(40, 4, " ", 16);
    }
    OledShowNum(48, 4, iacInteger, 3, 16);
    OledShowString(72, 4, ".", 16);
    if (iacFraction < 10) {
        OledShowNum(80, 4, 0, 1, 16);
        OledShowNum(88, 4, iacFraction, 1, 16);
    } else {
        OledShowNum(80, 4, iacFraction, 2, 16);
    }
    OledShowString(96, 4, "A", 16);
    // 交流输出频率的显示
    OledShowString(0, 6, "Freq:", 16);
    if (g_freqRefEncoder < 0) {
        OledShowString(40, 6, "-", 16);
    } else {
        OledShowString(40, 6, " ", 16);
    }
    OledShowNum(48, 6, freqInteger, 3, 16);
    OledShowString(72, 6, ".", 16);
    if (freqFraction < 10) {
        OledShowNum(80, 6, 0, 1, 16);
        OledShowNum(88, 6, freqFraction, 1, 16);
    } else {
        OledShowNum(80, 6, freqFraction, 2, 16);
    }
    OledShowString(96, 6, "Hz", 16);
}
