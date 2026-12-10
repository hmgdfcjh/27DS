#ifndef __AD_H
#define __AD_H
#include "sys.h"


#define 	size	2					//DMA只搬运PC0、PA1两路交流电压
#define 	hang	2
#define		lie		1

extern uint16_t AD_Value[hang][lie];
extern uint16_t ADC_Value[size];

void MyADC1_Init(void);
void MyTIM3_Init(uint16_t arr,uint16_t psc);
void MyDMA1_Init(void);



#endif
