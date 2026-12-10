#include  "sine.h"
#include  "math.h"




////* sine波形采样模块 *////

float sinData[PointMax] = {0};

 
/**
  * sine波形采样函数
  * point:  采样点数
  * maxnum: 采样峰值
  * hd:     采样精度 
  */
void get_sin_tab1( u16 point, float maxnum )		
{
    u16 i = 0;
    float hd = 0.0;        	//弧度
    hd = 2 * pi / point;        	
    for( i = 0; i < point; i++ )
    {
         sinData[i] = (float)(maxnum * sin( hd * i));
    }
}

