#ifndef __IRQ_H__
#define __IRQ_H__

#include "stm32f4xx.h"


extern uint32_t g_systemTimeBaseMs;

void DMA2_Stream4_IRQHandler(void);
void TIM4_IRQHandler(void);

#endif
