#ifndef __NVIC_H__
#define __NVIC_H__

#include "stm32f4xx.h"


typedef void (* FunctionPointer)(void);

void NvicIrqSet(uint8_t channel, uint8_t priority, FunctionalState status, FunctionPointer IRQHandle);

#endif
