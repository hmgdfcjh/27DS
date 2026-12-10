#ifndef __MEASURE_H
#define __MEASURE_H
#include "stm32f10x.h"

typedef struct _AC_RMS  //定义有效值结构体
{
	float V1_rms;   //输入交流电压有效值  
}rms_type;

extern rms_type AC_rms;
void calculate_rms(void); 
u16 get_acv1_in(void);   
float measure_rms(uint8_t i);//均方根算法,i代表我们采样的点数，size代表我们要采样的数据行


#endif
