#ifndef __PID_H
#define __PID_H	  

#include "sys.h"
#include "math.h"
#include "sine.h"

//pid参数结构体定义
typedef struct PID
{
	//通用
	double kp;
	double ki;
    float  kd;
    float err;
    float last_err;
    float err_differnce;
    float err_sum;
	float pid_adjust;			//调整值
	float pid_out;				//最终输出值
	
	//pfc加用
	float kpu;
	float kpi;
	float kiu;
	float kii;
    float err0;
    float last_err0;
    float err_differnce0;
    float err_sum0;
	float pid_adjust0;			//调整值
	float pid_out0;				//最终输出值
}pid_typedef;


void pid_soginit(pid_typedef *pid, float qiankui);
void pid_pfcinit(pid_typedef *pid);
void pid_xianfu(pid_typedef *pid, float limit);
void pid_xianfu2(pid_typedef *pid, float limit);

#endif

