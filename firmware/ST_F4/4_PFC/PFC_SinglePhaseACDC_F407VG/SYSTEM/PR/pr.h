#ifndef __PR_H
#define	__PR_H

#include "system.h" 


typedef struct
{
	float a1,a2;
	float b0,b1,b2;
	float ui1,ui2;  //历史输入 u[k-1],u[k-2]
	float uo1,uo2;  //历史输出 y[k-1],y[k-2]
} PR_TypeDef;

extern PR_TypeDef PRA;
extern PR_TypeDef PRB;
extern PR_TypeDef PRC;

void PR_Parameter_Init(PR_TypeDef *Pamer, float kp, float kr ,float Ts, float wc,float w0);
float PRA_pll_lock(PR_TypeDef *Pamer , float input);
float PRB_pll_lock(PR_TypeDef *Pamer , float input);
float PRC_pll_lock(PR_TypeDef *Pamer , float input);
#endif


