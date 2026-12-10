#ifndef __AD_H
#define __AD_H
#include "sys.h"


#define 	size	4					//dma搬运数据个数（一个循环）
#define 	hang	4
#define		lie		1

extern uint16_t AD_Value[hang][lie];
extern uint16_t ADC_Value[size];

void MyADC1_Init(void);
void MyTIM3_Init(uint16_t arr,uint16_t psc);
void MyDMA1_Init(void);



#endif
