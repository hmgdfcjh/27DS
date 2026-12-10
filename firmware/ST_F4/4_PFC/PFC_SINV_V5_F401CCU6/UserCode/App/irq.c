/****************************************************************************************
  * @file    irq.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "irq.h"
#include "idle.h"
#include "gpio.h"
#include "sinv.h"
#include "sample.h"
#include "protect.h"


// 全局ms时间戳
uint32_t g_systemTimeBaseMs = 0;

// ADC触发DMA的40us周期中断函数
// 主中断二分频。控制周期80us
void DMA2_Stream4_IRQHandler(void)
{
    static uint16_t divCnt2 = 0;

    // 清除中断标志位
    DMA_ClearITPendingBit(DMA2_Stream4, DMA_FLAG_TCIF4);
    // 主中断核心功能二分频处理
    if (++divCnt2 >= 2) {
        divCnt2 = 0;
        // 电压电流采样计算
        SinvSampleCalculate();
        // 主功率保护
        ProtectPoll();
        // 锁相环闭环控制
        PllLoopControl();
        // DC电压闭环
        SinvVoltLoop();
        // 5、7次谐波电流环
        HarmonyPRController(&g_sinvLoop.acHarm5CurrLoop);
        HarmonyPRController(&g_sinvLoop.acHarm7CurrLoop);
    } else {
        // 双采样暂存
        SinvSampleRaw();
        // 变量滤波
        AcRmsDcFilter();
        // AC电流闭环控制
        SinvCurrLoop();
        // 3次谐波电流环
        HarmonyPRController(&g_sinvLoop.acHarm3CurrLoop);
        // 计算发波占空比
        OutputOfSinvPwm();
    }
}


// TIM4的1ms周期中断函数
void TIM4_IRQHandler(void)
{
    // 清除中断标志位
    TIM_ClearITPendingBit(TIM4, TIM_IT_Update);

    // 全局ms时间戳计数
    g_systemTimeBaseMs++;
    // 长按按键KEY进行采样零偏校准
    AdcBiasCorrect();
    // 主功率的开关机处理
    PowerOnOffSwitch();
    // 编码器调节指令
    EncoderDetect();
}
