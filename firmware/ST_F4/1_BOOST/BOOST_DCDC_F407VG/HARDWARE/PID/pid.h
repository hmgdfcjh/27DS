#ifndef __PID_H
#define __PID_H
#include "sys.h"

typedef struct
{
	float target;//期望值
	float reaval;//实际值
	float Ek_1;//上一次的误差
	float Ek_2;//上上次的误差
	float Ek;//当前误差
	float T;//采样周期
	float Ti;//积分周期
	float Td;//微分周期
	float Kp_P;//比例系数
	float Kp_I;//积分系数
	float Kp_D;//微分系数
	float OUT_Single;//输出信号增量
	float Pout;//比例环节输出
	float Iout;//积分环节输出 
	float Dout;//微分环节输出
}PID_Struct;
float PID_X(float now,float target,float kp,float add_limit,float out_limit);
void init_PID(void);
#endif

