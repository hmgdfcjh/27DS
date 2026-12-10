#include "sogi.h"
#include "math.h"
#include "arm_math.h"

//sogi结构体初始化函数
void sogi_init(sogi_typedef *sogi, float samp_t)
{
	sogi->sogi_k = 1.414f;				
	sogi->sogi_alhfa = 0.0;
	sogi->sogi_beta = 0.0;
	sogi->sogi_w0 = (float)100.0f*pi;
	sogi->sogi_t = samp_t;				
	
	sogi->sogi_d = 0.0;
	sogi->sogi_q = 0.0;
	sogi->sogi_theta = 0.0;				
	sogi->sogi_w1 = 100.0f*pi;
}


/**
  * sogi生成alhfa，beta轴函数
  * &sogi:  需要转换的结构体
  * 计算公式即为sogi广义二阶积分器的离散化计算
  */
void sogi_shift(sogi_typedef *sogi)
{
	float x;
	x = (sogi->sogi_uin - sogi->sogi_alhfa) * sogi->sogi_k;
	sogi->sogi_alhfa = sogi->sogi_alhfa + (x-sogi->sogi_beta) * sogi->sogi_w0 * sogi->sogi_t;
	sogi->sogi_beta = sogi->sogi_beta + sogi->sogi_alhfa * sogi->sogi_w0 * sogi->sogi_t;
}


//sogi dq轴角速度限幅函数
void sogi_xianfu(pid_typedef *pid)
{
	if(pid->pid_out >= 120*PI) pid->pid_out =120*PI;
	if(pid->pid_out <= 80*PI) pid->pid_out = 80*PI;
}


/**
  * dq旋转坐标系锁相函数
  * &pid:   需要参与计算的pid结构体
  * &sogi:  需要参与计算的sogi结构体
  */
void sogi_dq_pid(pid_typedef *pid, sogi_typedef *sogi)
{
	//生成正交波形
	float x;
	x = (sogi->sogi_uin - sogi->sogi_alhfa) * sogi->sogi_k;
	sogi->sogi_alhfa = sogi->sogi_alhfa + (x-sogi->sogi_beta) * sogi->sogi_w0 * sogi->sogi_t;
	sogi->sogi_beta = sogi->sogi_beta + sogi->sogi_alhfa * sogi->sogi_w0 * sogi->sogi_t;
	
	//dq轴锁相
	sogi->sogi_d = arm_cos_f32(sogi->sogi_theta) * sogi->sogi_alhfa + arm_sin_f32(sogi->sogi_theta) * sogi->sogi_beta;
	sogi->sogi_q = arm_cos_f32(sogi->sogi_theta) * sogi->sogi_beta - arm_sin_f32(sogi->sogi_theta) * sogi->sogi_alhfa;
	pid->err = 0 - sogi->sogi_q;
	pid->pid_adjust = pid->kp * pid->err + pid->ki * pid->err_sum;
	pid->err_sum += pid->err;
//	pid_xianfu(pid);
	pid->pid_out -= pid->pid_adjust;
	sogi_xianfu(pid);
	sogi->sogi_w1 = pid->pid_out;
	sogi->sogi_theta += sogi->sogi_w1 * sogi->sogi_t;	//积分得到dq旋转角度
	if(sogi->sogi_theta >= 2*PI) sogi->sogi_theta -= 2*PI;
	if(sogi->sogi_theta < 0) sogi->sogi_theta += 2*PI;
}
