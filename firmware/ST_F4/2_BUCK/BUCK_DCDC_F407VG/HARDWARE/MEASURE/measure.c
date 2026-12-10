#include "measure.h"
#include "adc.h"
#include "main.h"
#include "math.h"
/*
ADC1 CH0 PA0 采集交流电压输入
ADC1 CH1 PA1 采集交流电压输入
*/
#define SAMPLE_LEN 100    //采样的点数，经计算得知

rms_type AC_rms={0};//存放rms_type的五个变量
static u16 AC_sample_mat[SAMPLE_LEN]={0};//用来暂时保存各点采样值并最终将结果送入有效值中

void calculate_rms(void) //计算采样函数
{
	static u32 count=0;
	u32 temp=count %SAMPLE_LEN;
	count++;
	AC_sample_mat[temp]= get_acv1_in(); //PA0
	if(SAMPLE_LEN-1==temp)//如果检测到检测周期内的最后一个采样点
	{
		 count=0;
		 jisuan_status=1;
//     AC_rms.V1_rms=measure_rms(SAMPLE_LEN)/4095*3.3*AC_V1_ratio;//采集输入电压的均方根
	}
}
////采集输入多路交流电压
//float get_acv1_in(void)
//{
//	float temp=0;
//	u32 sum=0;
//	int i;
//	for(i=0;i<ROWS;i++)
//	{
//		sum+=adc_result[i*COLS +0];//采集第一个通道，也就是第一个数据
//	}
//	temp =(double)sum/ROWS/4095*3.3;//将总值变成平均值
//	return (temp-AC_V1_vref)*AC_V1_ratio;//返回直流电压大小，倍数乘以20.07倍（可测试得出)
//	
//}

//采集输入直流电压
u16 get_acv1_in(void)
{
	u16 temp=0;
	temp = ADC_ConvertedValue[0];
	if(temp>=AC_V1_vref)return (temp-AC_V1_vref);//返回直流电压大小，倍数乘以20.07倍（可测试得出)	
	else return (AC_V1_vref-temp);//返回直流电压大小，倍数乘以20.07倍（可测试得出)	
}


//float measure_rms(uint8_t i,uint8_t size)//均方根算法
//{
//	float sum=0,result;
//  int j;
//  for(j=0;j<i;j++)
//	{
//		sum+=(float)(AC_sample_mat[size][j]*AC_sample_mat[size][j]);
//	}
//	sum=(double)(sum/i);
//	result=(float)(1.0*sqrt(sum));
//	return result;
//	
//}

float measure_rms(uint8_t i)//均方根算法
{
	float sum=0,result;
  int j;
  for(j=0;j<i;j++)
	{
		sum+=(AC_sample_mat[j]*AC_sample_mat[j]);
	}
	sum=sum/i;
	result=sqrtf(sum);
	return result;
	
}









