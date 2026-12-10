#include "system.h" 
#include "serial_debug.h"
//对于stm32f407 168M主频，因为系统初始化SystemInit函数里初始化APB1总线时钟为4分频即42M，
//所以TIM2~TIM7、TIM12~TIM14的时钟为APB1的时钟的两倍即84M；APB2总线时钟为2分频即84M，
//TIM1、TIM8~TIM11的时钟为APB2时钟的两倍即168M。
extern u8 start_m;
extern u8 start_fi;
extern float fi;
extern float Theat_fi;
extern float Target_Theat1;
extern float Theat;
extern float error1;


float a1,a2;
float A_RMS;
extern float bi;
int main(void) 
{
	system_init();

//	Tar_Ua=68 - 0.68;//闭环输出电压(有效值)---幅值/1.414  // 最大值68V
	/* 41 Vrms input peaks at about 58.0 V; 65 V keeps about 12% boost headroom. */
	Tar_Ua=65.0f;
	m = 1;
	start_m = 0;
	SerialDebug_Init();
	while(1)
	{   

		Protection_Process();
		show_process();
		SerialDebug_Process();

//		printf("%f\n",Theat );
//		else if()
//		{
//			start_m = 1;
//		}
//		printf("%f,%f\n",v3,Tar_Ua);  float Target_Theat1
//		printf("%f,%f,%f\n",a1,bi,fi); //电压电流功率因数
//		printf("%f,%f,%f\n",Target_Theat1,Theat,error1); //电压电流功率因数
//		printf("%f,%f\n",Theat_fi,fi);
//		printf("%f,%f,%f\n",10*v2,Theat,theat_i);
//		printf("%f,%f,%f,%f\n",v1,a1,theat_u,0.0);
//////		
//		printf("%f,%f,%f\n",a1,b1,c1);
//		printf("%f,%f,%f\n",v1,qu,du);

//		printf("%f,%f,%f,%f\n",v1,A_RMS,theat_u,v2);
		
//		printf("%f,%f,%f\n",a1,b1,c1);
//		printf("%f,%f,%f\n",Ua,Ub,Uc);
//		printf("%f,%f,%f,%f\n",mb,deta_B,ma,deta_A);
//	    printf("%f,%f\n",Theat_Ua,Ua);
		
	}	 
}
			 
