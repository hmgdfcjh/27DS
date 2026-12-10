/****************************************************************************************
  * @file    main.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "tim.h"
#include "gpio.h"
#include "adc.h"
#include "uart.h"
#include "iwdg.h"
#include "pwm.h"
#include "nvic.h"
#include "irq.h"
#include "idle.h"
#include "oled.h"
#include "sample.h"
#include "inv3p.h"


int main(void)
{
    // GPIO初始化
    GpioInit();
    // 定时器初始化
    TimInit();
    // ADC初始化
    AdcInit();
    // PWM发波初始化
    PwmInit();
    // 串口初始化
    UartInit();
    // 延时等OLED稳定
    DelayMs(100);
    // OLED初始化
    OledInit();
    // 看门狗初始化
    IwdgInit();
    // 采样系数初始化
    SampleParamInit();
    // PI控制器参数初始化
    Inv3pLoopParamInit();
    
    // 25k快速中断初始化
    NvicIrqSet(DMA2_Stream4_IRQn, 0, ENABLE, DMA2_Stream4_IRQHandler);
    // 1k慢速中断初始化
    NvicIrqSet(TIM4_IRQn, 15, ENABLE, TIM4_IRQHandler);

    while(1) {
        // 10ms执行一次
        if ((g_systemTimeBaseMs % 10) == 0) {
            // 串口上报电源状态
            SendDataToPc();
            // 喂看门狗
            IWDG_ReloadCounter();
        }
        // 500ms执行一次
        if ((g_systemTimeBaseMs % 500) == 0) {
            // LED狗灯翻转
            LedBreath();
            // 刷新OLED的显示内容
            OledFresh();
        }
    }
}

