/****************************************************************************************
  * @file    protect.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "protect.h"
#include "inv3p.h"
#include "tim.h"
#include "gpio.h"
#include "sample.h"
#include "idle.h"

 
uint16_t g_dcOvpCnt = 0;
uint16_t g_acOvpCnt = 0;
uint16_t g_acOcpCnt = 0;

// 故障标志位与计时变量的清零
void Inv3pProtectClear(void)
{
    g_inv3pLoop.inv3pFaultFlag = 0;
     
    g_dcOvpCnt = 0;
    g_acOvpCnt = 0;
    g_acOcpCnt = 0;
}

// 故障处理函数，需要在25k中断内挂起
void ProtectPoll(void)
{
    static uint16_t resetCmd = 0;
    static uint16_t resetCmdDly = 0;

    // 只有开机开关拨动后才进行保护处理逻辑
    if (ONOFF_STATUS == POWER_ON) {
        FastProtectDetect(&INV3P_VDC, DC_FAST_OVP_THRESHOLD, INV3P_FAST_VDC_OVP);
        SlowProtectDetect(&g_vdcFilter, DC_SLOW_OVP_THRESHOLD, CNT_100MS_80US, INV3P_SLOW_VDC_OVP, &g_dcOvpCnt);
        FastProtectDetect(&INV3P_VA, AC_FAST_OVP_THRESHOLD, INV3P_FAST_AC_OVP);
        FastProtectDetect(&INV3P_VB, AC_FAST_OVP_THRESHOLD, INV3P_FAST_AC_OVP);
        FastProtectDetect(&INV3P_VC, AC_FAST_OVP_THRESHOLD, INV3P_FAST_AC_OVP);
        SlowProtectDetect(&g_vacRmsFilter, AC_SLOW_OVP_THRESHOLD, CNT_100MS_80US, INV3P_SLOW_AC_OVP, &g_acOvpCnt);
        FastProtectDetect(&INV3P_IA, AC_FAST_OCP_THRESHOLD, INV3P_FAST_AC_OCP);
        FastProtectDetect(&INV3P_IB, AC_FAST_OCP_THRESHOLD, INV3P_FAST_AC_OCP);
        FastProtectDetect(&INV3P_IC, AC_FAST_OCP_THRESHOLD, INV3P_FAST_AC_OCP);
        SlowProtectDetect(&g_iacRmsFilter, AC_SLOW_OCP_THRESHOLD, CNT_100MS_80US, INV3P_SLOW_AC_OCP, &g_acOcpCnt);
    }
    // 发生故障后立即关闭PWM发波，故障红灯亮起
    if (g_inv3pLoop.inv3pFaultFlag != 0) {
        Inv3pPwmOff();
        LED_RED_ON;
    } else {
        LED_RED_OFF;
    }

    // 关机状态下检测到按键的下降沿后进行故障清零
    resetCmdDly = resetCmd;
    resetCmd = KEY_STATUS;
    if ((resetCmdDly == 0) && (resetCmd == 1) && (ONOFF_STATUS == POWER_OFF)) {
        Inv3pProtectClear();
    }
}

// 快保护逻辑，超过阈值1次后立即将保护标志置位
void FastProtectDetect(float * protectParamValue, float protectValue, uint16_t protectBit)
{
    if ((*protectParamValue) > protectValue) {
        g_inv3pLoop.inv3pFaultFlag |= protectBit;
    }
}

// 慢保护逻辑，超过保护阈值达到一定时长后将保护标志置位
void SlowProtectDetect(float * protectParamValue, float protectValue, uint16_t overTime, uint16_t protectBit, uint16_t * overTimeCnt)
{
    if ((*protectParamValue) > protectValue) {
        (*overTimeCnt)++;
    } else if ((*overTimeCnt) > 0) {
        (*overTimeCnt)--;
    }
    if ((*overTimeCnt) > overTime) {
        g_inv3pLoop.inv3pFaultFlag |= protectBit;
    }
}
