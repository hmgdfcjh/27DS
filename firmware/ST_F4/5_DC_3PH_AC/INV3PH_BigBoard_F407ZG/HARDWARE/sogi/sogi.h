#ifndef __SOGI_H
#define __SOGI_H

#include "sys.h"
#include "math.h"
#include "arm_math.h"
#include "sine.h"
#include "pid.h"

typedef struct sogi
{
	float sogi_k;			   
	float sogi_uin;			   //输入电压（瞬时值）
	float sogi_alhfa;
	float sogi_beta;
	float sogi_w0;			   //设置为电网的角速度即可
	float sogi_t;			   //进行sogi计算的中断周期
	
   //以下为dq轴参数	
	float sogi_d;				
	float sogi_q;
	float sogi_theta;			//dq轴旋转角度
	float sogi_w1;				
}sogi_typedef;


void sogi_init(sogi_typedef *sogi, float samp_t);
void sogi_shift(sogi_typedef *sogi);
void sogi_dq_pid(pid_typedef *pid, sogi_typedef *sogi);

#endif
