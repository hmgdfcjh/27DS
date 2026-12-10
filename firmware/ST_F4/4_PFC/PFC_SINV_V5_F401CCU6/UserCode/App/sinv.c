/****************************************************************************************
  * @file    sinv.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "sinv.h"
#include "math.h"
#include "main.h"
#include "idle.h"
#include "pwm.h"
#include "sample.h"


// PLL环路计算变量
PllLoopConfig g_pllLoop = {0};
// 单相电压源逆变器环路控制变量
SinvLoopConfig g_sinvLoop = {0};
// 输入电压前馈滤波量
float g_vdcLightFilter = (0.0f);

// 单相PLL的PI控制器参数初始化函数
void PllLoopParamInit(void)
{
    g_pllLoop.pllLoop.kp = (6.0f);
    g_pllLoop.pllLoop.ki = (300.0f) * CONTROL_PEROID;

    g_pllLoop.freq = PLL_FREQ_RATED;
}

// sinv电压环PI控制器参数初始化函数
void SinvLoopParamInit(void)
{
    // 直流整流电压环PI控制器参数初始化
    g_sinvLoop.dcVoltLoop.kp = (0.075f) * (0.2f);
    g_sinvLoop.dcVoltLoop.ki = (1.25f) * CONTROL_PEROID * (0.2f);
    // 电流环PR控制器参数初始化
    g_sinvLoop.acCurrLoop.kp = (0.0001875f);
    g_sinvLoop.acCurrLoop.kr = (2.25f);
    g_sinvLoop.acCurrLoop.ts = CONTROL_PEROID;
    g_sinvLoop.acCurrLoop.squareOfw0 = PLL_FREQ_RATED * PLL_FREQ_RATED * PI * PI * (4.0f);
    // 谐波电流环PR控制器参数初始化
    g_sinvLoop.acHarm3CurrLoop.kr = (0.1f);
    g_sinvLoop.acHarm3CurrLoop.ts = CONTROL_PEROID;
    g_sinvLoop.acHarm3CurrLoop.squreOfw0 = PLL_FREQ_RATED * PLL_FREQ_RATED * PI * PI * (4.0f) * (9.0f);
    g_sinvLoop.acHarm5CurrLoop.kr = (0.05f);
    g_sinvLoop.acHarm5CurrLoop.ts = CONTROL_PEROID;
    g_sinvLoop.acHarm5CurrLoop.squreOfw0 = PLL_FREQ_RATED * PLL_FREQ_RATED * PI * PI * (4.0f) * (25.0f);
    g_sinvLoop.acHarm7CurrLoop.kr = (0.025f);
    g_sinvLoop.acHarm7CurrLoop.ts = CONTROL_PEROID;
    g_sinvLoop.acHarm7CurrLoop.squreOfw0 = PLL_FREQ_RATED * PLL_FREQ_RATED * PI * PI * (4.0f) * (49.0f);
}

// PLL闭环控制器复位函数
void PllLoopClear(void)
{
    g_pllLoop.pllLoop.error = (0.0f);
    g_pllLoop.pllLoop.preError = (0.0f);
    g_pllLoop.pllLoop.output = (0.0f);
    g_pllLoop.pllLoop.preOutput = (0.0f);

    g_pllLoop.freq = PLL_FREQ_RATED;
    g_pllLoop.theta = (0.0f);
    g_pllLoop.sinTheta = (0.0f);
    g_pllLoop.cosTheta = (0.0f);

    g_pllLoop.phaseDecet.paramFeedback = (0.0f);
    g_pllLoop.phaseDecet.paramIntegrate = (0.0f);
    g_pllLoop.phaseDecet.paramForward = (0.0f);
}

// sinv闭环控制器复位函数
void SinvLoopClear(void)
{
    // 电压环的PI控制器复位
    g_sinvLoop.dcVoltLoop.preError = (0.0f);
    g_sinvLoop.dcVoltLoop.preOutput = (0.0f);
    g_sinvLoop.dcVoltLoop.output = (0.0f);
    // 电流环的PR控制器初始化
    g_sinvLoop.acCurrLoop.delay1 = (0.0f);
    g_sinvLoop.acCurrLoop.delay2 = (0.0f);
    g_sinvLoop.acCurrLoop.krOutput = (0.0f);
    g_sinvLoop.acCurrLoop.output = (0.0f);
    // 谐波电流环的PR控制器初始化
    g_sinvLoop.acHarm3CurrLoop.delay1 = (0.0f);
    g_sinvLoop.acHarm3CurrLoop.delay2 = (0.0f);
    g_sinvLoop.acHarm3CurrLoop.krOutput = (0.0f);
    g_sinvLoop.acHarm5CurrLoop.delay1 = (0.0f);
    g_sinvLoop.acHarm5CurrLoop.delay2 = (0.0f);
    g_sinvLoop.acHarm5CurrLoop.krOutput = (0.0f);
    g_sinvLoop.acHarm7CurrLoop.delay1 = (0.0f);
    g_sinvLoop.acHarm7CurrLoop.delay2 = (0.0f);
    g_sinvLoop.acHarm7CurrLoop.krOutput = (0.0f);
}

// 开启PWM驱动输出
void SinvPwmOn(void)
{
    TIM_CtrlPWMOutputs(TIM1, ENABLE);
}

// 关闭PWM驱动输出
void SinvPwmOff(void)
{
    TIM_CtrlPWMOutputs(TIM1, DISABLE);
    TIM_SetCompare3(TIM1, 0);
    TIM_SetCompare1(TIM1, 0);
}

// PI控制器运算函数，具有积分抗饱和功能
void PIController(PIControllerDef *controllerOfPI, float outputMax, float outputMin)
{
    // PI控制器计算
    controllerOfPI->output = controllerOfPI->preOutput + controllerOfPI->kp * \
                            (controllerOfPI->error - controllerOfPI->preError)\
                            + controllerOfPI->ki * controllerOfPI->error;
    // PI控制器输出限幅，防止积分饱和
    if (controllerOfPI->output > outputMax) {
        controllerOfPI->output = outputMax;
    } else if (controllerOfPI->output < outputMin) {
        controllerOfPI->output = outputMin;
    }
    controllerOfPI->preError = controllerOfPI->error;
    controllerOfPI->preOutput = controllerOfPI->output;
}

// PR控制器运算函数
void PRController(PRControllerDef * controllerOfPR)
{
    float sumTemp;
    controllerOfPR->squareOfw0 = g_sinvLoop.frequency * g_sinvLoop.frequency * PI * PI * (4.0f);
    sumTemp = controllerOfPR->squareOfw0 * controllerOfPR->delay1 * controllerOfPR->ts + controllerOfPR->delay2;
    controllerOfPR->delay1 += (controllerOfPR->error * PI_2 * controllerOfPR->kr - (controllerOfPR->delay1 * PI_2 + sumTemp)) * controllerOfPR->ts;
    controllerOfPR->delay2 = sumTemp;
    controllerOfPR->krOutput = controllerOfPR->delay1;
    controllerOfPR->output = controllerOfPR->krOutput + controllerOfPR->kp * controllerOfPR->error;
}

// 谐波PR控制器运算函数
void HarmonyPRController(HarmonryPRControllerDef * controllerOfPR)
{
    float sumTemp;
    sumTemp = controllerOfPR->squreOfw0 * controllerOfPR->delay1 * controllerOfPR->ts + controllerOfPR->delay2;
    controllerOfPR->delay1 += (controllerOfPR->error * PI_2 * controllerOfPR->kr - (controllerOfPR->delay1 * PI_2 + sumTemp)) * controllerOfPR->ts;
    controllerOfPR->delay2 = sumTemp;
    controllerOfPR->krOutput = controllerOfPR->delay1;
}

// 频率到角度的积分计算，θ=wt
void PllThetaGenreation(void)
{
    // 对频率的积分即为角度
    g_pllLoop.theta += g_pllLoop.freq * CONTROL_PEROID;
    // 当积分得到的角度值达到2pi后进行复位 (角度值为弧度对2pi标幺)
    if (g_pllLoop.theta >= (1.0f)) {
        g_pllLoop.theta -= (1.0f);
    }
}

// 单相锁相环鉴相器
void PhaseDetectCalcu(SinglePhaseDetectDef * phaseDetectParam)
{
    phaseDetectParam->paramIntegrate += phaseDetectParam->paramForward * g_pllLoop.cosTheta;
    phaseDetectParam->paramFeedback = phaseDetectParam->paramIntegrate * g_pllLoop.cosTheta * CONTROL_PEROID * (600.0f);
    phaseDetectParam->paramForward = phaseDetectParam->paramInput - phaseDetectParam->paramFeedback;
    phaseDetectParam->paramOutput = phaseDetectParam->paramForward * g_pllLoop.sinTheta;
}

// PLL锁相的闭环控制
void PllLoopControl(void)
{
    // 如果AC电压低于3V，则返回不执行
    if (g_vacRmsFilter < (3.0f)) {
        PllLoopClear();
        return;
    }

    // 鉴相器提取单相锁相环的相位误差
    g_pllLoop.phaseDecet.paramInput = (SINV_VAC - g_dcBiasOfAcVolt);
    PhaseDetectCalcu(&g_pllLoop.phaseDecet);
    g_pllLoop.pllLoop.error = ((0.0f) - g_pllLoop.phaseDecet.paramOutput);
    // 锁相环的闭环PI控制
    PIController(&g_pllLoop.pllLoop, PLL_MAX_BIAS_FREQ, ((0.0f) - PLL_MAX_BIAS_FREQ));
    g_pllLoop.freq = g_pllLoop.pllLoop.output + PLL_FREQ_RATED;
    CLAMP(g_pllLoop.freq, PLL_MAX_FREQ, PLL_MIN_FREQ);
    // 频率积分得到锁相环输出的相位
    PllThetaGenreation();
    g_pllLoop.sinTheta = Sin(g_pllLoop.theta);
    g_pllLoop.cosTheta = Cos(g_pllLoop.theta);
}

// Sinv电压外环计算函数
void SinvVoltLoop(void)
{
    static uint16_t fastUnloadFlag = 0;
    static uint16_t fastUnloadFlagDly = 0;

    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        fastUnloadFlag = 0;
        fastUnloadFlagDly = 0;
        return;
    }

    // DC外环指令值赋值
    g_sinvLoop.vdcRef = g_vdcRefEncoder;
    // 电压外环误差值计算
    g_sinvLoop.dcVoltLoop.error = (g_sinvLoop.vdcRef - SINV_VDC) * (-1.0f);
    // 电压外环PI控制器计算，输出限幅到AC电流指令的最大值
    PIController(&g_sinvLoop.dcVoltLoop, (5.0f), (-5.0f));
    // 电压外环抛载非线性
    fastUnloadFlagDly = fastUnloadFlag;
    if (g_vdcLightFilter > (g_sinvLoop.vdcRef + (10.0f))) {
        fastUnloadFlag = 1;
    } else if (g_vdcLightFilter < (g_sinvLoop.vdcRef + (3.0f))) {
        fastUnloadFlag = 0;
    }
    if ((fastUnloadFlag == 1) && (fastUnloadFlagDly == 0)) {
        g_sinvLoop.dcVoltLoop.preError = (0.0f);
        g_sinvLoop.dcVoltLoop.preOutput = (0.0f);
        g_sinvLoop.dcVoltLoop.output = (0.0f);
    }
}

// 逆变器交流输出的闭环控制
void SinvCurrLoop(void)
{
    // 输入电压前馈滤波
    LowPassFilter(&g_vdcLightFilter, &SINV_VDC, (0.9f));

    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        return;
    }

    g_sinvLoop.iacRef = (g_sinvLoop.dcVoltLoop.output * g_pllLoop.cosTheta - \
                         g_iacInactiveRefEncoder * g_pllLoop.sinTheta) * (1.414f);
    // 计算闭环的误差值
    g_sinvLoop.acCurrLoop.error = (g_sinvLoop.iacRef - (SINV_IAC - g_dcBiasOfAcCurr)) * VDC_RATED / g_vdcLightFilter;
    g_sinvLoop.acHarm3CurrLoop.error = g_sinvLoop.acCurrLoop.error;
    g_sinvLoop.acHarm5CurrLoop.error = g_sinvLoop.acCurrLoop.error;
    g_sinvLoop.acHarm7CurrLoop.error = g_sinvLoop.acCurrLoop.error;
    // 执行PR控制器
	g_sinvLoop.frequency = g_freqFilter;
    PRController(&g_sinvLoop.acCurrLoop);
    // 计算的调制比，加入输出电压前馈
    g_sinvLoop.dutyCycle = g_sinvLoop.acCurrLoop.output + g_sinvLoop.acHarm3CurrLoop.krOutput + \
                           g_sinvLoop.acHarm5CurrLoop.krOutput + g_sinvLoop.acHarm7CurrLoop.krOutput + (SINV_VAC - g_dcBiasOfAcVolt) / g_vdcLightFilter * (0.95f);
}

// sinv调节PWM发波占空比函数
void OutputOfSinvPwm(void)
{
    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        return;
    }

    // 将占空比标幺至(0~1)
    g_sinvLoop.dutyCycle = g_sinvLoop.dutyCycle * (0.5f) + (0.5f);
    // 将占空比折算到TIM1的比较器值
    g_sinvLoop.compareCnt = (uint32_t) (g_sinvLoop.dutyCycle * PWM_PEROID);
    // 对计算得到的TIM1比较值做最大和最小限幅
    CLAMP(g_sinvLoop.compareCnt, PWM_PEROID, MIN_COMPARE);
    // 更新HRTIMER比较器值
    TIM_SetCompare3(TIM1, g_sinvLoop.compareCnt);
    TIM_SetCompare1(TIM1, (PWM_PEROID - g_sinvLoop.compareCnt));
}

