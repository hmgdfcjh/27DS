#include "PID.h"
#include "stm32f4xx.h"
#include "system.h"

#define OUTPUT_MIN 0.001f//0.01


float A_TV_KP = 1.6;//0.001 
float A_TV_KI = 0.001f;//0.015 0.0001
float A_TV_KD = 0;

float B_TV_KP = 1.6;//0.001 
float B_TV_KI = 0.001f;//0.015 0.0001
float B_TV_KD = 0;

float C_TV_KP = 1.6;//0.001 
float C_TV_KI = 0.001f;//0.015 0.0001
float C_TV_KD = 0;

float a_e;
float b_e;
float c_e;//调试用


float min_pwm = 0.45;


//有效值闭环参数
double A_V_KP = 0.000005f;//0.001 
double A_V_KI = 0.000005f;//0.015 0.0001
double A_V_KD = 0.00000f;;

// A 相电压PID
float A_V_PID (double Encoder,double Target)
{ 	
	static double Bias,Pwm,Last_bias,Last_Last_bias;
	Bias=Target-Encoder;//计算偏差
	if(fabs(Bias) < 0.25)
	{
		start_fi = 1;
	}
	else
	{ 
		start_fi = 0;
	}
	double increment_val=A_V_KP*(Bias-Last_bias)+A_V_KI*Bias+A_V_KD*(Bias-2*Last_bias+Last_Last_bias);
	
	if(increment_val > 0.00005)
	{
		increment_val = 0.00005;
	}
	if(increment_val < -0.00005)
	{
		increment_val = -0.00005;
	}
	Pwm+=increment_val;
	
	if(Pwm>1)
		Pwm=1; // 限幅
	if(Pwm<0.5)
		Pwm=0.5; 
//	a_e=Pwm;
	Last_Last_bias = Last_bias;
	Last_bias=Bias; //保存上一次偏差 
	return Pwm;    
}


//有效值闭环参数
double A_Theat_fi_KP = 0.000005f;//0.001 
double A_Theat_fi_KI = 0.000005f;//0.015 0.0001
double A_Theat_fi_KD = 0.000000f;

float error1=0.00000f;

float limit = 0.2;
// A 相电压PID
float A_Theat_fi_PID (double Encoder,double Target)
{ 	
	static double Bias,Pwm,Last_bias,Last_Last_bias;
	Bias= (Target-Encoder);//计算偏差
	error1=Bias;
	double increment_val = A_Theat_fi_KP*(Bias-Last_bias)+A_Theat_fi_KI*Bias+A_Theat_fi_KD*(Bias-2*Last_bias+Last_Last_bias);
	if(increment_val > 0.0005)
	{
		increment_val = 0.0005;
	}
	if(increment_val < -0.0005)
	{
		increment_val = -0.0005;
	}
	Pwm+=increment_val;
	if(Pwm>limit)
		Pwm=limit; // 限幅
	if(Pwm<-limit)
		Pwm=-limit;
//	a_e=Pwm;
	Last_Last_bias = Last_bias;
	Last_bias=Bias; //保存上一次偏差 
	return Pwm;    
}



//A B C 微调
void getPhase(u16 A,u16 B,u16 C) 
{
	PWM_Index[0] = (0+A);//A 相
	PWM_Index[1] = (132+B);//B 相
	PWM_Index[2] = (264+C);//C 相	
}





