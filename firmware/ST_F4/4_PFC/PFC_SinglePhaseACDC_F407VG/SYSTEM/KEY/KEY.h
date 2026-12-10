#ifndef __KEY_H
#define __KEY_H	 
#include "sys.h" 
 



#define KEY1    GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_1)//读取按键1
#define KEY2    GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_0)//读取按键2 


#define ENA_Clr() GPIO_ResetBits(GPIOB,GPIO_Pin_12)//IR2104 ENA控制
#define ENA_Set() GPIO_SetBits(GPIOB,GPIO_Pin_12)
 
#define Fan_OFF1() GPIO_ResetBits(GPIOB,GPIO_Pin_3)//风扇控制
#define Fan_ON1() GPIO_SetBits(GPIOB,GPIO_Pin_3)

#define Fan_OFF2() GPIO_ResetBits(GPIOB,GPIO_Pin_4)//风扇控制
#define Fan_ON2() GPIO_SetBits(GPIOB,GPIO_Pin_4)

#define KEY1_PRES	  1	//KEY1按下
#define KEY2_PRES	  2	//KEY2按下
#define KEY0 	GPIO_ReadInputDataBit(GPIOD,GPIO_Pin_1) //PB1

void Fan_Init(void);
void KEY_Init(void);//IO初始化
void Keyscan(void);	
void KEY2_Init(void);//
void EXTIX_Init(void);
u8 KEY_Scan(u8 mode);
#endif

