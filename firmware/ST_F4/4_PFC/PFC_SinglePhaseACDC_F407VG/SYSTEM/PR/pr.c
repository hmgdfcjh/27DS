#include "pr.h"
#include "system.h"


PR_TypeDef PRA;
PR_TypeDef PRB;
PR_TypeDef PRC;
//PR参数初始化
//wo谐振频率  wc截止频率
void PR_Parameter_Init(PR_TypeDef *Pamer, float kp, float kr ,float Ts, float wc,float w0)
{
	//计算分母系数
	float a0=4.0f/(Ts*Ts)+4.0f*wc/Ts+w0*w0;
	float a1=-8.0f/(Ts*Ts)+2.0f*(w0*w0);
	float a2=4.0f/(Ts*Ts)-4.0f*wc/Ts+w0*w0;
	
	//计算分子系数
	float b0=4.0f* kp/(Ts*Ts)+4.0f*wc*(kp+kr)/Ts+kp*(w0*w0);
	float b1=-8.0f*kp/(Ts*Ts)+2.0f*kp*(w0*w0);
	float b2=4.0f*kp/(Ts*Ts)-4.0f*wc*(kp+kr)/Ts+kp*(w0*w0);
	
	//归一化
	Pamer->a1=a1/a0;
	Pamer->a2=a2/a0;
	Pamer->b0=b0/a0;
	Pamer->b1=b1/a0;
	Pamer->b2=b2/a0;
	
	//初始化历史状态
	Pamer->ui2=0.0f;
	Pamer->ui1=0.0f;
	Pamer->uo2=0.0f;
	Pamer->uo1=0.0f;
}

//PR计算函数  输入当前误差，输出控制量
float PRA_pll_lock(PR_TypeDef *Pamer , float input)
{
	float output;
	//计算当前输出
	output=(Pamer->b0)*input+(Pamer->b1)*(Pamer->ui1)+(Pamer->b2)*(Pamer->ui2)-(Pamer->a1)*(Pamer->uo1)-(Pamer->a2)*(Pamer->uo2);
	
	//更新历史值
	Pamer->ui2=Pamer->ui1;
	Pamer->ui1=input;
	Pamer->uo2=Pamer->uo1;
	Pamer->uo1=output;
	
	if(output>TIM1_ARR_MAX/2)output=TIM1_ARR_MAX/2; // 限幅
	if(output<-TIM1_ARR_MAX/2)output=-TIM1_ARR_MAX/2;
	return output;
}


float PRB_pll_lock(PR_TypeDef *Pamer , float input)
{
	float output;
	//计算当前输出
	output=(Pamer->b0)*input+(Pamer->b1)*(Pamer->ui1)+(Pamer->b2)*(Pamer->ui2)-(Pamer->a1)*(Pamer->uo1)-(Pamer->a2)*(Pamer->uo2);
	
	//更新历史值
	Pamer->ui2=Pamer->ui1;
	Pamer->ui1=input;
	Pamer->uo2=Pamer->uo1;
	Pamer->uo1=output;
	
	if(output>TIM1_ARR_MAX/2)output=TIM1_ARR_MAX/2; // 限幅
	if(output<-TIM1_ARR_MAX/2)output=-TIM1_ARR_MAX/2;
	return output;
}

float PRC_pll_lock(PR_TypeDef *Pamer , float input)
{
	float output;
	//计算当前输出
	output=(Pamer->b0)*input+(Pamer->b1)*(Pamer->ui1)+(Pamer->b2)*(Pamer->ui2)-(Pamer->a1)*(Pamer->uo1)-(Pamer->a2)*(Pamer->uo2);
	
	//更新历史值
	Pamer->ui2=Pamer->ui1;
	Pamer->ui1=input;
	Pamer->uo2=Pamer->uo1;
	Pamer->uo1=output;
	
	if(output>TIM1_ARR_MAX/2)output=TIM1_ARR_MAX/2; // 限幅
	if(output<-TIM1_ARR_MAX/2)output=-TIM1_ARR_MAX/2;
	return output;
}




