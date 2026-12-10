#include "pid.h"


//pid参数初始化函数
//* 可补充几个形参方便设定其他pid结构体的kp，ki与其他参数，可以根据需求设置
void pid_soginit(pid_typedef *pid, float qiankui)
{
	pid->kp = 1.005;
	pid->ki = 0.00005;
	pid->err = 0.0;
	pid->err_sum = 0.0;
	pid->last_err = 0.0;
	pid->pid_adjust = 0.0;
	pid->pid_out = qiankui;
}


//双环pid结构体初始化
//*电压环需要限幅，电流环可以不限幅
void pid_pfcinit(pid_typedef *pid)
{
	//电压环参数
	pid->kpu = 0.4;
	pid->kiu = 0.5;
	pid->err = 0.0;
	pid->err_sum = 0.0;
	pid->pid_adjust = 0.0;
	pid->pid_out = 0.0;
	
	//电流环参数
	pid->kpi = 10.0;
	pid->kii = 0.0;
	pid->err0 = 0.0;
	pid->err_sum0 = 0.0;
	pid->pid_adjust0 = 0.0;
	pid->pid_out0 = 0.0;
	
}


//pid积分限幅函数
void pid_xianfu(pid_typedef *pid, float limit)
{
	if(pid->err_sum >= limit) pid->err_sum = limit;
	if(pid->err_sum <= limit) pid->err_sum = limit;
}


//pid输出值限幅函数
void pid_xianfu2(pid_typedef *pid, float limit)
{
	if(pid->pid_out >= limit) pid->pid_out = limit;
	if(pid->pid_out <= limit) pid->pid_out = limit;
}
