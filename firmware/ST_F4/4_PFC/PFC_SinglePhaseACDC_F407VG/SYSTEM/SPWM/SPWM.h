#ifndef __SPWM_H
#define __SPWM_H	 
#include "sys.h" 
#include "stm32f4xx.h"

void inverter_spwm(TIM_TypeDef* TIMx,u8 ch);

#endif
