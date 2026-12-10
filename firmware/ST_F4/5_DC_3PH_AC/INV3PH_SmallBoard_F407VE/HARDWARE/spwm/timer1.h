#ifndef __TIMER1_H
#define __TIMER1_H
#include "sys.h"

void TIM8_PWM_CHN_Init(u16 arr, u16 psc);			//互补pwm功能初始化函数
void TIM1_PWM_CHN_Init(u16 arr, u16 psc);
#endif



