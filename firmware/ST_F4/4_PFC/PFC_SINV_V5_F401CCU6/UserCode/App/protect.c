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
#include "sinv.h"
#include "tim.h"
#include "gpio.h"
#include "sample.h"
#include "idle.h"

 
uint16_t g_dcOvpCnt = 0;
uint16_t g_acOvpCnt = 0;
uint16_t g_acOcpCnt = 0;

// 故障标志位与计时变量的清零
void SinvProtectClear(void)
{
    g_sinvLoop.sinvFaultFlag = 0;
     
    g_dcOvpCnt = 0;
    g_acOvpCnt = 0;
    g_acOcpCnt = 0;
}

// 故障处理函数，需要在10k中断内挂起
void ProtectPoll(void)
{
    static uint16_t resetCmd = 0;
    static uint16_t resetCmdDly = 0;
    static float iacClibe = (0.0f);
    
    iacClibe = SINV_IAC - g_dcBiasOfAcCurr;

    // 只有开机开关拨动后才进行保护处理逻辑
    if (ONOFF_STATUS == POWER_ON) {
        FastProtectDetect(&SINV_VDC, DC_FAST_OVP_THRESHOLD, SINV_FAST_VDC_OVP);
        SlowProtectDetect(&g_vdcFilter, DC_SLOW_OVP_THRESHOLD, CNT_100MS_80US, SINV_SLOW_VDC_OVP, &g_dcOvpCnt);
        FastProtectDetect(&SINV_VAC, AC_FAST_OVP_THRESHOLD, SINV_FAST_AC_OVP);
        SlowProtectDetect(&g_vacRmsFilter, AC_SLOW_OVP_THRESHOLD, CNT_100MS_80US, SINV_SLOW_AC_OVP, &g_acOvpCnt);
        FastProtectDetect(&iacClibe, AC_FAST_OCP_THRESHOLD, SINV_FAST_AC_OCP);
        SlowProtectDetect(&g_iacRmsFilter, AC_SLOW_OCP_THRESHOLD, CNT_100MS_80US, SINV_SLOW_AC_OCP, &g_acOcpCnt);
    }
    // 发生故障后立即关闭PWM发波，故障红灯亮起
    if (g_sinvLoop.sinvFaultFlag != 0) {
        SinvPwmOff();
        LED_RED_ON;
    } else {
        LED_RED_OFF;
    }

    // 关机状态下检测到按键的下降沿后进行故障清零
    resetCmdDly = resetCmd;
    resetCmd = KEY_STATUS;
    if ((resetCmdDly == 0) && (resetCmd == 1) && (ONOFF_STATUS == POWER_OFF)) {
        SinvProtectClear();
    }
}

// 快保护逻辑，超过阈值1次后立即将保护标志置位
void FastProtectDetect(float * protectParamValue, float protectValue, uint16_t protectBit)
{
    if ((*protectParamValue) > protectValue) {
        g_sinvLoop.sinvFaultFlag |= protectBit;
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
        g_sinvLoop.sinvFaultFlag |= protectBit;
    }
}
