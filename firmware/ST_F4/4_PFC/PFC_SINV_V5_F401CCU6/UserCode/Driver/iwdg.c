/****************************************************************************************
  * @file    iwdg.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "iwdg.h"

// 看门狗初始化函数
void IwdgInit(void)
{
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable); // 取消寄存器写保护
    IWDG_SetPrescaler(IWDG_Prescaler_256);        // 设置预分频系数
    IWDG_SetReload(312);                          // 设置重装载值
    IWDG_ReloadCounter();                         // 喂狗
    IWDG_Enable();                                // 使能独立看门狗
}
