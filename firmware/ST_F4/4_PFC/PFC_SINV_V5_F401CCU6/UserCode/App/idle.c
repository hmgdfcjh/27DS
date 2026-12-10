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
#include "sinv.h"
#include "sample.h"
#include "protect.h"
#include "math.h"
#include "tim.h"


// 滤波的变量
float g_vdcFilter = (0.0f);
float g_vacRmsFilter = (0.0f);
float g_iacRmsFilter = (0.0f);
float g_freqFilter = PLL_FREQ_RATED;
// 交流分量的直流偏置变量
float g_dcBiasOfAcVolt = (0.0f);
float g_dcBiasOfAcCurr = (0.0f);
// 编码器调节的指令值变量
float g_vdcRefEncoder = (0.0f);
float g_iacInactiveRefEncoder = (0.0f);
// 编码器模式：1表示调节DC电压幅值  0表示调节整流无功电流
uint16_t g_encodeMode = 1;


// 编码器的旋转检测函数
void EncoderDetect(void)
{
    static float vdcRefMin;
    static uint16_t encoder1StatusDly;
    static uint16_t encoder3StatusDly;

    // 判断编码器调节量，在DC电压指令和AC无功电流指令之间切换
    if ((!ENCODE3_STATUS) && encoder3StatusDly) {
        if (g_encodeMode == 1) {
            g_encodeMode = 0;
        } else {
            g_encodeMode = 1;
        }
    }

    // 直流整流电压指令值不得低于AC线电压峰值+5V
    vdcRefMin = MAX((g_vacRmsFilter * (1.414f) + (5.0f)), ENCODER_VDC_MIN);
    CLAMP(vdcRefMin, ENCODER_VDC_MAX, ENCODER_VDC_MIN);

    if (g_encodeMode == 1) {
        // 整流输出DC指令调节
        if ((!ENCODE1_STATUS) && encoder1StatusDly) {
            if (ENCODE2_STATUS == 1) { // 若为逆时针旋转，DC电压指令增大
                if ((g_vdcRefEncoder + ENCODER_VDC_STEP) <= ENCODER_VDC_MAX) {
                    g_vdcRefEncoder += ENCODER_VDC_STEP;
                } else {
                    g_vdcRefEncoder = ENCODER_VDC_MAX;
                }
            } else { // 若为顺时针旋转，DC电压指令减小
                if ((g_vdcRefEncoder - ENCODER_VDC_STEP) >= vdcRefMin) {
                    g_vdcRefEncoder -= ENCODER_VDC_STEP;
                } else {
                    g_vdcRefEncoder = vdcRefMin;
                }
            }
        }
    } else {
        // 整流无功电流指令调节
        if ((!ENCODE1_STATUS) && encoder1StatusDly) {
            if (ENCODE2_STATUS == 1) { // 若为逆时针旋转，无功电流指令增大
                if ((g_iacInactiveRefEncoder + ENCODER_INACT_STEP) <= ENCODER_INACT_MAX) {
                    g_iacInactiveRefEncoder += ENCODER_INACT_STEP;
                } else {
                    g_iacInactiveRefEncoder = ENCODER_INACT_MAX;
                }
            } else { // 若为顺时针旋转，无功电流指令减小
                if ((g_iacInactiveRefEncoder - ENCODER_INACT_STEP) >= ENCODER_INACT_MIN) {
                    g_iacInactiveRefEncoder -= ENCODER_INACT_STEP;
                } else {
                    g_iacInactiveRefEncoder = ENCODER_INACT_MIN;
                }
            }
        }
    }

    encoder1StatusDly = ENCODE1_STATUS;
    encoder3StatusDly = ENCODE3_STATUS;
}

// 长按按键KEY超过1s进行采样零偏校准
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
            g_adcCorrectZero.vcRealZero += VC_ADC_RAW;
            g_adcCorrectZero.iacRealZero += IA_ADC_RAW;
            DelayUs(100);
        }
        g_adcCorrectZero.vaRealZero = g_adcCorrectZero.vaRealZero >> 4;
        g_adcCorrectZero.vcRealZero = g_adcCorrectZero.vcRealZero >> 4;
        g_adcCorrectZero.iacRealZero = g_adcCorrectZero.iacRealZero >> 4;
        // 计算校准零偏值
        g_sinvVacA.b = g_adcCorrectZero.vaRealZero * g_sinvVacA.k * (-1.0f);
        g_sinvVacC.b = g_adcCorrectZero.vcRealZero * g_sinvVacC.k * (-1.0f);
        g_sinvIac.b = g_adcCorrectZero.iacRealZero * g_sinvIac.k * (-1.0f);
        // 计算完零偏值后原始值清零
        g_adcCorrectZero.vaRealZero = 0;
        g_adcCorrectZero.vcRealZero = 0;
        g_adcCorrectZero.iacRealZero = 0;
        // 若校准后的零偏置误差太大超过15%，则舍弃
        if ((g_sinvIac.b > (25.0f)) || (g_sinvIac.b < (21.0f))) {
            g_sinvIac.b = (23.052f);
        }
        if ((g_sinvVacA.b < (-103.0f)) || (g_sinvVacA.b > (-83.0f))) {
            g_sinvVacA.b = (-92.93f);
        }
        if ((g_sinvVacC.b < (-103.0f)) || (g_sinvVacC.b > (-83.0f))) {
            g_sinvVacC.b = (-92.93f);
        }
    }
}

// 主功率的开关机处理函数
void PowerOnOffSwitch(void)
{
    static uint16_t acVoltReadyCnt = 0;
    static uint16_t acVoltReadyFlag = 0;
    static uint16_t freqReadyCnt = 0;
    static uint16_t freqReadyFlag = 0;

    // 交流电压有效值大于5V才能开启整流输出
    if (g_vacRmsFilter > (5.0f)) {
        acVoltReadyCnt++;
        if (acVoltReadyCnt > CNT_1S_1MS) {
            acVoltReadyCnt = CNT_1S_1MS;
            acVoltReadyFlag = 1;
        }
    } else {
        acVoltReadyCnt = 0;
        acVoltReadyFlag = 0;
    }

    // AC频率在20~100Hz内才能开启并网输出
    if ((g_freqFilter > (19.0f)) && \
        (g_freqFilter < (101.0f))) {
        freqReadyCnt++;
        if (freqReadyCnt > CNT_1S_1MS) {
            freqReadyCnt = CNT_1S_1MS;
            freqReadyFlag = 1;
        }
    } else {
        freqReadyCnt = 0;
        freqReadyFlag = 0;
    }

    // 如果开关机开关打开/无故障发生/输出电压<3V，则执行开机逻辑
    if ((ONOFF_STATUS == POWER_ON) && (g_sinvLoop.sinvFaultFlag == 0) && (acVoltReadyFlag == 1) && (freqReadyFlag == 1)) {
        if (IS_INV_ON == FALSE) {                                             // 如果开机标志位复位
            SinvPwmOn();                                                      // 开启PWM输出
            LED_YELLOW_ON;                                                    // 点亮黄色电源运行状态指示灯
            g_sinvLoop.sinvStatusFlag |= INV_ON_FLAG;                         // 电源开机标志位置位
        }
    } else { // 如果收到关机指令或故障发生，则执行关机逻辑
        SinvPwmOff();                                                         // 关闭PWM输出
        LED_YELLOW_OFF;                                                       // 熄灭电源运行指示灯
        g_sinvLoop.sinvStatusFlag &= (~INV_ON_FLAG);                          // 电源开机标志位复位
        SinvLoopClear();                                                      // 闭环PI控制器复位
        // 关机后指令值复位
        g_vdcRefEncoder = g_vacRmsFilter * (1.414f) + (5.0f);
        g_iacInactiveRefEncoder = (0.0f);
        g_encodeMode = 1;
    }
}

// 交流RMS计算与直流滤波
void AcRmsDcFilter(void)
{
    float absOfVac;
    float absOfIac;
    static float iacClibe = (0.0f);


    // 计算直流电压的平均值
    LowPassFilter(&g_vdcFilter, &SINV_VDC, (0.99f));

    // 计算交流输出电压的RMS值 1.1为正弦波平均值到RMS值的比例系数
    iacClibe = SINV_IAC - g_dcBiasOfAcCurr;
    absOfVac = ABS(SINV_VAC) * (1.1f);
    LowPassFilter(&g_vacRmsFilter, &absOfVac, (0.995f));

    // 计算交流输出电流的RMS值 1.1为正弦波平均值到RMS值的比例系数
    absOfIac = ABS(iacClibe) * (1.1f);
    if (IS_INV_ON == FALSE) {
        g_iacRmsFilter = (0.0f);
    } else {
        LowPassFilter(&g_iacRmsFilter, &absOfIac, (0.995f));
    }
    // 计算AC电压的频率的平均值
    LowPassFilter(&g_freqFilter, &g_pllLoop.freq, (0.99f));
    // 交流分量直流偏置的提取
    LowPassFilter(&g_dcBiasOfAcVolt, &SINV_VAC, (0.999f));
    LowPassFilter(&g_dcBiasOfAcCurr, &SINV_IAC, (0.999f));
}

// 电源参数串口上报函数
void SendDataToPc(void)
{
    // 变量乘以100后填充到发送结构体
    g_sendToPC.readVdcRefX100 = (uint16_t) (g_vdcRefEncoder * (100.0f));
    g_sendToPC.readFreqRealX100 = (uint16_t) (g_freqFilter * (100.0f));
    g_sendToPC.vdcX100 = (uint16_t) (g_vdcFilter * (100.0f));
    g_sendToPC.vacRmsX100 = (uint16_t) (g_vacRmsFilter * (100.0f));
    g_sendToPC.iacRmsX100 = (uint16_t) (g_iacRmsFilter * (100.0f));
    g_sendToPC.invFaultFlag = g_sinvLoop.sinvFaultFlag;
    // 发送完整数据帧
    SendDataFrame();
}

// 绿色LED狗灯翻转
void LedBreath(void)
{
    GpioOutputToggle(GPIOC, GPIO_Pin_15);
}

// 半字节转十六进制字符
static uint8_t HexToChar(uint16_t nibble)
{
    nibble &= 0x0F;
    if (nibble < 10) {
        return ('0' + nibble);
    }
    return ('A' + nibble - 10);
}

// OLED显示刷新函数
// OLED屏实时显示逆变器的直流输入电压和电流，以及交流输出电压的有效值
void OledFresh(void)
{
    uint16_t vdcInteger, vdcFraction;
    uint16_t vacInteger, vacFraction;
    uint16_t iacInteger, iacFraction;

    // 计算需要在OLED显示的电压/电流变量的整数位和两位小数位
    vdcInteger = (uint16_t) g_vdcFilter;
    vdcFraction = (uint16_t) ((g_vdcFilter - (uint16_t) (g_vdcFilter)) * (100.0f));
    vacInteger = (uint16_t) g_vacRmsFilter;
    vacFraction = (uint16_t) ((g_vacRmsFilter - (uint16_t) (g_vacRmsFilter)) * (100.0f));
    iacInteger = (uint16_t) g_iacRmsFilter;
    iacFraction = (uint16_t) ((g_iacRmsFilter - (uint16_t) (g_iacRmsFilter)) * (100.0f));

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
    // 交流电压有效值的显示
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
    // 故障状态代码的显示
    OledShowString(0, 6, "Fault:", 16);
    OledShowString(56, 6, "0x", 16);
    OledShowChar(72, 6, HexToChar(g_sinvLoop.sinvFaultFlag >> 12), 16);
    OledShowChar(80, 6, HexToChar(g_sinvLoop.sinvFaultFlag >> 8), 16);
    OledShowChar(88, 6, HexToChar(g_sinvLoop.sinvFaultFlag >> 4), 16);
    OledShowChar(96, 6, HexToChar(g_sinvLoop.sinvFaultFlag), 16);
}
