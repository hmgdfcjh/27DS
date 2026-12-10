/****************************************************************************************
  * @file    nvic.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "nvic.h"
#include "main.h"


// 中断优先级配置函数
void NvicIrqSet(uint8_t channel, uint8_t priority, FunctionalState status, FunctionPointer IRQHandle)
{
    NVIC_InitTypeDef NVIC_InitStructure;

    // 如果中断服务函数为空，则直接返回
    if (IRQHandle == NULL) {
        return;
    }

    // 设置中断优先级类型为16级抢占优先级
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    NVIC_InitStructure.NVIC_IRQChannel = channel;                    // 设置中断通道
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;               // 无子优先级
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = priority; // 设置抢占优先级
    NVIC_InitStructure.NVIC_IRQChannelCmd = status;                  // 是否使能中断
    NVIC_Init(&NVIC_InitStructure);
}
