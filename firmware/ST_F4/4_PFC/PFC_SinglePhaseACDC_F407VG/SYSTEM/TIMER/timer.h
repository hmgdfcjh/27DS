#ifndef __TIMER_H
#define	__TIMER_H

#include "system.h"

#define Pi 3.1416

void TIM2_Int_Init(u16 arr,u16 psc);
void TIM3_Int_Init(u16 arr,u16 psc);
void TIM4_Int_Init(u16 arr,u16 psc);
void TIM1_Configuration(u16 arr,u16 psc,u16 dtime,u8 num) ;
void TIM8_Configuration(u16 arr,u16 psc,u16 dtime,u8 num) ;
void TIM1_8_Configuration(TIM_TypeDef * TIMx,u8 ch);
void set_pwm(TIM_TypeDef* TIMx,u8 chx,u16 prec,u16 up);

extern double m;
extern float Rms_Ua;
extern float Tar_Ua;
extern float Theat_R;//微调角度 16
extern float Ua;//瞬时值
extern float Ub;//瞬时值
extern float Uc;//瞬时值
extern float Theat_Ua;//实际电角度

extern float ma;
extern float mb;
extern float mc;
extern float deta_A;
extern float deta_B;
extern float deta_C;
extern float PRA_err;
extern float PRB_err;
extern float PRC_err;
#endif 				
