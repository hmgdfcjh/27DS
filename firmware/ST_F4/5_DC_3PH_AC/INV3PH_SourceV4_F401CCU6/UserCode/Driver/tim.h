#ifndef __tim_H
#define __tim_H

#include "stm32f4xx.h"

void TimInit (void);
void DelayUs(uint16_t time);
void DelayMs(uint16_t nCount);

#endif
