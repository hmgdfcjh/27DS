/****************************************************************************************
  * @file    pwm.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "pwm.h"

// 定时器初始化函数
void PwmInit(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    TIM_BDTRInitTypeDef TIM_BDTRInitStructure;

    // TIM1用于PWM互补发波
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE);                     // 开启TIM1定时器时钟
    
    TIM_TimeBaseStructure.TIM_Prescaler = 0;                                 // 84MHz
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;              // 向上计数
    TIM_TimeBaseStructure.TIM_Period = PWM_PEROID - 1;                       // 频率25k
    TIM_TimeBaseStructure.TIM_ClockDivision = 0;                             // 不分频
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;                         // 重复溢出多少次才发生中断，0代表1,N+1
    TIM_TimeBaseInit(TIM1, &TIM_TimeBaseStructure);                          // 初始化定时器

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;                        // 输出引脚配置为PWM模式1
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;            // 使能通道输出
    TIM_OCInitStructure.TIM_OutputNState = TIM_OutputNState_Enable;          // 使能通道N输出
    TIM_OCInitStructure.TIM_Pulse = 0;                                       // 产生0%占空比的PWM波
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;                // 输出正极性
    TIM_OCInitStructure.TIM_OCNPolarity = TIM_OCNPolarity_High;              // 输出正极性
    TIM_OCInitStructure.TIM_OCIdleState = TIM_OCIdleState_Reset;             // 空闲状态低电平
    TIM_OCInitStructure.TIM_OCNIdleState = TIM_OCIdleState_Reset;            // 空闲状态低电平
    TIM_OC1Init(TIM1, &TIM_OCInitStructure);
    TIM_OC2Init(TIM1, &TIM_OCInitStructure);
    TIM_OC3Init(TIM1, &TIM_OCInitStructure);

    TIM_BDTRInitStructure.TIM_OSSRState = TIM_OSSRState_Disable;
    TIM_BDTRInitStructure.TIM_OSSIState = TIM_OSSIState_Disable;
    TIM_BDTRInitStructure.TIM_LOCKLevel = TIM_LOCKLevel_1;
    TIM_BDTRInitStructure.TIM_DeadTime = (42 - 1);                           // 死区计数值，0.5us
    TIM_BDTRInitStructure.TIM_Break = TIM_Break_Disable;                     // 不使能刹车模式
    TIM_BDTRInitStructure.TIM_BreakPolarity = TIM_BreakPolarity_Low;         // 刹车模式极性为LOW
    TIM_BDTRInitStructure.TIM_AutomaticOutput = TIM_AutomaticOutput_Disable; // 不使能自动输出
    TIM_BDTRConfig(TIM1, &TIM_BDTRInitStructure);                            // 初始化死区单元

    // 使能通道1，2和3的预加载寄存器
    TIM_OC3PreloadConfig(TIM1, TIM_OCPreload_Enable);
    TIM_OC2PreloadConfig(TIM1, TIM_OCPreload_Enable);   
    TIM_OC1PreloadConfig(TIM1, TIM_OCPreload_Enable);  
    // ARR寄存器的预加载寄存器
    TIM_ARRPreloadConfig(TIM1, ENABLE);
    // 使能TIM1
    TIM_Cmd(TIM1, ENABLE);
    // 不使能TIM1的PWM输出
    TIM_CtrlPWMOutputs(TIM1, DISABLE);
}
