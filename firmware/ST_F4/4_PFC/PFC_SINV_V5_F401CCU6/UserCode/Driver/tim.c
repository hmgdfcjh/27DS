/****************************************************************************************
  * @file    tim.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "tim.h"
#include "main.h"


void TimInit(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure; 

    // TIM9用于产生delay
    // 使能TIM9的外设时钟
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM9, ENABLE);
    // TIM9的时基初始化
    TIM_TimeBaseStructure.TIM_Prescaler = 84 - 1;                              // 定时器时钟84分频
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;                // 向上计数
    TIM_TimeBaseStructure.TIM_Period = 0xFFFF;                                 // 周期值为65535
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;                    // 不分频
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;                           // 每个定时器周期都产生更新事件
    TIM_TimeBaseInit(TIM9, &TIM_TimeBaseStructure);                            // 初始化定时器
    // 使能TIM9工作
    TIM_Cmd(TIM9, ENABLE);

    // TIM3用于触发ADC以20k频率采样
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);                       // 开启TIM3定时器时钟
    // TIM3的时基初始化
    TIM_TimeBaseStructure.TIM_Prescaler = 84 - 1;                              // 1MHz
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;                // 向上计数
    TIM_TimeBaseStructure.TIM_Period = 40 - 1;                                 // 周期值为40,溢出频率为25k
    TIM_TimeBaseStructure.TIM_ClockDivision = 0;                               // 不分频
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;                           // 重复溢出多少次才发生中断，0代表1,N+1
    TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);                            // 初始化定时器
    TIM_SelectOutputTrigger(TIM3, TIM_TRGOSource_Update);                      // 在TIM3周期时产生TRGO事件用于触发ADC采样
    TIM_Cmd(TIM3, ENABLE);                                                     // 使能TIM3

    // TIM4用于产生1ms中断
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM4, ENABLE);                       // 开启TIM4定时器时钟
    // TIM4的时基初始化
    TIM_TimeBaseStructure.TIM_Prescaler = 84 - 1;                              // 1MHz
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;                // 向上计数
    TIM_TimeBaseStructure.TIM_Period = 0x3e7;                                  // 周期值为1000,溢出频率为1k
    TIM_TimeBaseStructure.TIM_ClockDivision = 0;                               // 不分频
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;                           // 重复溢出多少次才发生中断，0代表1,N+1
    TIM_TimeBaseInit(TIM4, &TIM_TimeBaseStructure);                            // 初始化定时器
    TIM_ITConfig(TIM4, TIM_IT_Update, ENABLE);                                 // 使能TIM4周期中断
    TIM_Cmd(TIM4, ENABLE);                                                     // 使能TIM4
}

// ms延时函数
void DelayMs(uint16_t nCount)
{
    while (nCount != 0) {
        nCount--;
        DelayUs(1000);
    }
}

// us延时函数
void DelayUs(uint16_t time)
{
    TIM9->CNT = 0;            
    while((TIM9->CNT) < time);
}
