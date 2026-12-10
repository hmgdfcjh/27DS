#ifndef __PROTECT_H__
#define __PROTECT_H__

#include "stm32f4xx.h"


// 慢保护计数值
#define    CNT_100MS_80US         1250
// 故障保护标志位
#define    SINV_FAST_VDC_OVP      0x0001
#define    SINV_SLOW_VDC_OVP      0x0002
#define    SINV_FAST_AC_OVP       0x0004
#define    SINV_SLOW_AC_OVP       0x0008
#define    SINV_FAST_AC_OCP       0x0010
#define    SINV_SLOW_AC_OCP       0x0020
// 故障保护阈值
#define    DC_FAST_OVP_THRESHOLD   (78.0f)
#define    DC_SLOW_OVP_THRESHOLD   (73.0f)
#define    AC_FAST_OVP_THRESHOLD   (80.0f)
#define    AC_SLOW_OVP_THRESHOLD   (42.0f)
#define    AC_FAST_OCP_THRESHOLD   (90.0f)
#define    AC_SLOW_OCP_THRESHOLD   (20.0f)

void ProtectPoll(void);
void SinvProtectClear(void);
void FastProtectDetect(float * protectParamValue, float protectValue, uint16_t protectBit);
void SlowProtectDetect(float * protectParamValue, float protectValue, uint16_t overTime, uint16_t protectBit, uint16_t * overTimeCnt);

#endif

