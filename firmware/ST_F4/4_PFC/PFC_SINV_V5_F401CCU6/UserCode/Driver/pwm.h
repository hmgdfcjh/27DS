#ifndef __PWM_H__
#define __PWM_H__

#include "stm32f4xx.h"


#define PWM_PEROID   3360
#define MIN_COMPARE  168

void PwmInit(void);

#endif
