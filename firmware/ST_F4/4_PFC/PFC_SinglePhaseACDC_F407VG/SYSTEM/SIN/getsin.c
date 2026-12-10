#include "getsin.h"
#include "system.h"


int  T_SinTable[500]={0};
int  PWM_Index[3]={0}; //SPWM查表索引

uint16_t  Current=0; 
int  Voltage=0;
int _voltage=0; //暂存值
uint16_t  Para=0;  //幅值系数
uint16_t VolTemp=0; //默认最大值 
uint16_t PlvTemp=50;   //默认值
uint16_t _voltemp=0; //暂存值
uint16_t _plvtemp=0; //暂存值
uint16_t TimeCount=0;  //用于计时
uint16_t TimeCount1=0;  //用于显示计时
uint16_t TimeCount2=0;  //用于更新频率和幅值 
uint8_t  ShortFlag=0; //过流标志  1过流

uint8_t zf=0; //半个周期切换标识
uint8_t Value=0; //正弦波幅值
uint8_t Freq=4;// 频率 默认50hz 


//timeinit 为定时器定时时间 单位us	
 void getSinPlv(uint16_t plv)
 {
	 float cycle;//
	 unsigned  int timeinit;
	 cycle=2500/plv;//100000/400/plv
	 timeinit=cycle; //得到的数据四舍五入
     TIM2_Int_Init(timeinit,84);//50hz---0.05ms  
 }
 
 
//获取不同点数的正弦波数据
//point: 一周期内的取样点数
//maxnum: 一周期内对应PWM输出最大值
//占空比设置注意：输出PWM频率=20K，周期=50us，计数范围0-8400，
//则计一个数时间为50/8400≈5.93ns。考虑到死区时间为
//520ns， 520/5.93≈88. 即死区所需计数为88. 则占空比最大值不能大于（8400-88）即8312.TIM1_ARR_MAX = 8300 

void getSinTab(u16 point,u16 maxnum)
{
	u16 i=0; 
	float x=0.000,y=0.000;   //弧度
	float jiao=0.000;//角度 分度角
	jiao=360.000/point; 
	maxnum=maxnum*Para; //1v系数 *输出峰值电压= 峰值pwm
	if(maxnum>TIM1_ARR_MAX)
	   maxnum=TIM1_ARR_MAX;

 if(maxnum>0)
   {
	for(i=0;i<point;i++)
	{
		y=jiao*i;    //得到角度值
		x=y*0.01745f; //角度转弧度  弧度=角度*（π/180）

		T_SinTable[i]=(int)(maxnum/2*sin(x)); 
	}
	if(ShortFlag==0)
	{		 
		TIM_CtrlPWMOutputs(TIM1, ENABLE);                  //使能PWM模块
	//			ENA_Clr();   //开启Ir2104输出
	}	
   }
  else // 
  {
//		ENA_Set();   //关闭Ir2104,即关闭了H桥
		TIM_CtrlPWMOutputs(TIM1, DISABLE);;                  //关闭PWM模块
  }  	
} 


