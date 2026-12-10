#ifndef __SINE_H
#define __SINE_H
#include "sys.h"

#define  pi 			3.1415926f
#define  PointMax 		400  

extern float sinData[PointMax];				//sine波形采样结果数组

void get_sin_tab1( u16 point, float maxnum );

#endif
