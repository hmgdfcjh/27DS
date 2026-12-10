#ifndef __LED_H
#define	__LED_H

#include "stm32f4xx.h"	//芯片寄存器地址配置，如同reg52.h
#include "sys.h"
/* the macro definition to trigger the led on or off 
 * 1 - off
 - 0 - on
 */




#define  LED1_ON           PBout(0)=0
#define  LED2_ON           PBout(12)=0
#define  LED1_OFF          PBout(0)=1
#define  LED2_OFF          PBout(12)=1
#define  LED1              PBout(0)
#define  LED2              PBout(12)
#define  LED           	PBout(4)
////带参宏，可以像内联函数一样使用
//#define LED1(a)	if (a)	\
//					GPIO_SetBits(GPIOB,GPIO_Pin_0);\
//					else		\
//					GPIO_ResetBits(GPIOB,GPIO_Pin_0)

void LED_Init(void);
void GPIOB_Init(void);

#endif /* __LED_H */	


