/****************************************************************************************
  * @file    inv3p.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "inv3p.h"
#include "math.h"
#include "main.h"
#include "idle.h"
#include "pwm.h"
#include "sample.h"


// 三相电压源逆变器环路控制变量
Inv3pLoopConfig g_inv3pLoop = {0};
// 输入电压前馈滤波量
float g_vdcLightFilter = (0.0f);

// inv3p电压环PI控制器参数初始化函数
void Inv3pLoopParamInit(void)
{
    g_inv3pLoop.acVoltLoop.kp = (0.0f);
    g_inv3pLoop.acVoltLoop.ki = (0.8f) * CONTROL_PEROID;
}

// inv3p闭环控制器复位函数
void Inv3pLoopClear(void)
{
    // 电压环的PI控制器初始化
    g_inv3pLoop.acVoltLoop.preError = (0.0f);
    g_inv3pLoop.acVoltLoop.preOutput = (0.0f);
    g_inv3pLoop.acVoltLoop.output = (0.0f);
    // 频率与占空比初始化
    g_inv3pLoop.frequency = RATED_FREQ;
    g_inv3pLoop.theta = (0.0f);
}

// 开启PWM驱动输出
void Inv3pPwmOn(void)
{
    TIM_CtrlPWMOutputs(TIM1, ENABLE);
}

// 关闭PWM驱动输出
void Inv3pPwmOff(void)
{
    TIM_CtrlPWMOutputs(TIM1, DISABLE);
    TIM_SetCompare3(TIM1, 0);
    TIM_SetCompare2(TIM1, 0);
    TIM_SetCompare1(TIM1, 0);
}

// AC输出电压频率积分计算相位函数，theta对2*pi标幺
void Inv3pThetaGenreation(void)
{
	
    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        return;
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_12) == Bit_RESET) {
        g_freqRefEncoder =(30.0f);
    }

    else if(GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_6) == Bit_RESET) {
        g_freqRefEncoder =(60.0f);
    }

    g_inv3pLoop.frequency = g_freqRefEncoder;
    g_inv3pLoop.theta += g_inv3pLoop.frequency * CONTROL_PEROID;

    while (g_inv3pLoop.theta >= 1.0f) {
        g_inv3pLoop.theta -= 1.0f;
    }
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

// 逆变器交流输出的闭环控制
void Inv3pLoopControl(void)
{
    // 输入电压前馈滤波
    LowPassFilter(&g_vdcLightFilter, &INV3P_VDC, (0.9f));

    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        return;
    }

    // 设置闭环指令值，增加了负载调整率补偿
    g_inv3pLoop.vacRef = g_vacRefEncoder + (32.0f) * g_iacRmsFilter;
    // 设置闭环反馈值
    g_inv3pLoop.vacReal = g_vacRmsFilter;
    // 计算闭环的误差值
    g_inv3pLoop.acVoltLoop.error = (g_inv3pLoop.vacRef - g_inv3pLoop.vacReal);
    // 执行PI控制器
    PIController(&g_inv3pLoop.acVoltLoop, (0.95f), (0.0f));
    // 输入电压前馈
    g_inv3pLoop.acVoltLoop.output = g_inv3pLoop.acVoltLoop.output * g_vdcFilter / g_vdcLightFilter;
    // 调制比嵌位
    CLAMP(g_inv3pLoop.acVoltLoop.output, (0.95f), (0.0f));
}

// Inv3p调节PWM发波占空比函数
void OutputOfInv3pPwm(void)
{
    float dutyMax;
    float dutyMin;
    float thirdHarmonyInjection;

    // 如果电源未开机，则返回不执行
    if (IS_INV_ON == FALSE) {
        return;
    }

    // 计算ABC三相的调制比
    g_inv3pLoop.dutyCycleA = g_inv3pLoop.acVoltLoop.output * Sin(g_inv3pLoop.theta);
    g_inv3pLoop.dutyCycleB = g_inv3pLoop.acVoltLoop.output * Sin(g_inv3pLoop.theta - (0.333f));
    g_inv3pLoop.dutyCycleC = g_inv3pLoop.acVoltLoop.output * Sin(g_inv3pLoop.theta + (0.333f));
    // 三次谐波注入，将SPWM等效为SVPWM以提高调制比
    dutyMax = MAX(g_inv3pLoop.dutyCycleA, g_inv3pLoop.dutyCycleB);
    dutyMax = MAX(dutyMax, g_inv3pLoop.dutyCycleC);
    dutyMin = MIN(g_inv3pLoop.dutyCycleA, g_inv3pLoop.dutyCycleB);
    dutyMin = MIN(dutyMin, g_inv3pLoop.dutyCycleC);
    thirdHarmonyInjection = (dutyMax + dutyMin) * (0.5f);
    g_inv3pLoop.dutyCycleA -= thirdHarmonyInjection;
    g_inv3pLoop.dutyCycleB -= thirdHarmonyInjection;
    g_inv3pLoop.dutyCycleC -= thirdHarmonyInjection;
    // 将三个桥臂的占空比标幺至(0~1)
    g_inv3pLoop.dutyCycleA = g_inv3pLoop.dutyCycleA * (0.5f) + (0.5f);
    g_inv3pLoop.dutyCycleB = g_inv3pLoop.dutyCycleB * (0.5f) + (0.5f);
    g_inv3pLoop.dutyCycleC = g_inv3pLoop.dutyCycleC * (0.5f) + (0.5f);
    // 将占空比折算到TIM1的比较器值
    g_inv3pLoop.compareCntA = (uint32_t) (g_inv3pLoop.dutyCycleA * PWM_PEROID);
    g_inv3pLoop.compareCntB = (uint32_t) (g_inv3pLoop.dutyCycleB * PWM_PEROID);
    g_inv3pLoop.compareCntC = (uint32_t) (g_inv3pLoop.dutyCycleC * PWM_PEROID);
    // 对计算得到的TIM1比较值做最大和最小限幅
    CLAMP(g_inv3pLoop.compareCntA, PWM_PEROID, MIN_COMPARE);
    CLAMP(g_inv3pLoop.compareCntB, PWM_PEROID, MIN_COMPARE);
    CLAMP(g_inv3pLoop.compareCntC, PWM_PEROID, MIN_COMPARE);
    // 更新HRTIMER比较器值
    TIM_SetCompare3(TIM1, g_inv3pLoop.compareCntA);
    TIM_SetCompare2(TIM1, g_inv3pLoop.compareCntB);
    TIM_SetCompare1(TIM1, g_inv3pLoop.compareCntC);
}

