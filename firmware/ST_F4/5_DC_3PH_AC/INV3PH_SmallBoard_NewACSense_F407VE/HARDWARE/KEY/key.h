#ifndef __KEY_H
#define __KEY_H	 

#include "sys.h" 
#include "show.h"
#include "delay.h" 
#include "oled.h"
#include "inveter.h"

extern pfc_typedef  pfc_data;
extern inveter_typedef invt;

/*下面的方式是通过直接操作库函数方式读取IO*/
#define KEY1 			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_1) 		//PE6
#define KEY2 			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_2)		//PC14
#define KEY3 			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_3)		//PC15
#define KEY4 			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_4)		//PC13
#define KEY5 			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_5)			//PE5
#define KEY6			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_6) 		//PE3
#define KEY7			GPIO_ReadInputDataBit(GPIOE,GPIO_Pin_1)			//PE1

#define KEY_KP_UP 		1	
#define KEY_KP_DOWM  	2	
#define KEY_KI_UP 	    3	
#define KEY_KI_DOWM  	4	
//#define KEY_MODE1   	5	
//#define KEY_MODE2		6	

extern pfc_typedef pfc;	



void KEY_Init(void);							//IO初始化函数
void KEY_Calculate(u8 mode);				  
void KEY_Inject(u8 key);
u8   KEY_Scan1(u8 mode);						//功能扫描函数
u8 KEY_Scan3(u8 mode,int switch_);

#endif

