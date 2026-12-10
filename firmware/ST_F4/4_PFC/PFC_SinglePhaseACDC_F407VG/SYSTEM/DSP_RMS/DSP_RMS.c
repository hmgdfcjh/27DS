#include "system.h"


float V_RMS_BUFFER[CNT] = {0};
u16 RMS_BUFFER_CNT = 0;
u8 V_RMS_BUFFER_flag = 0; //存满标志
u8 SOGI_flag = 0; //锁相标志

float Flow_RMS(void)
{
	float result;//计算结果变量指针

	arm_rms_f32(V_RMS_BUFFER, CNT, &result);//对采集的数据进行RMS计算
	
	V_RMS_BUFFER_flag=0;
	SOGI_flag=0;
	RMS_BUFFER_CNT=0;
	
	return result;
}

