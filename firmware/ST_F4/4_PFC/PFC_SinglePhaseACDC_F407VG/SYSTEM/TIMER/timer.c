#include "timer.h"
#include "stm32f4xx.h"
#include "system.h"

extern uint16_t  VolTemp; //默认最大值 
extern uint16_t  PlvTemp;   //默认值
extern uint16_t  _voltemp; //暂存值
extern uint16_t  _plvtemp; //暂存值
extern uint16_t  TimeCount;  //用于计时
extern uint16_t  TimeCount1;  //用于显示计时
extern uint16_t  TimeCount2;  //用于更新频率和幅值 
extern uint8_t   ShortFlag; //过流标志  1过流


//通用定时器2中断初始化
//arr：自动重装值。
//psc：时钟预分频数
//这里使用的是定时器2!
void TIM2_Int_Init(u16 arr,u16 psc) 
{
  TIM_TimeBaseInitTypeDef  TIM_TimeBaseStructure;
	NVIC_InitTypeDef NVIC_InitStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE); //时钟使能

	//定时器TIM2初始化
	TIM_TimeBaseStructure.TIM_Period = arr-1; //设置在下一个更新事件装入活动的自动重装载寄存器周期的值	
	TIM_TimeBaseStructure.TIM_Prescaler =psc-1; //设置用来作为TIMx时钟频率除数的预分频值
	TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1; //设置时钟分割:TDTS = Tck_tim
	TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;  //TIM向上计数模式
	TIM_TimeBaseInit(TIM2, &TIM_TimeBaseStructure); //根据指定的参数初始化TIMx的时间基数单位
 
	TIM_ITConfig(TIM2,TIM_IT_Update,ENABLE ); //使能指定的TIM2中断,允许更新中断

	//中断优先级NVIC设置
	NVIC_InitStructure.NVIC_IRQChannel = TIM2_IRQn;  //TIM2中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0;  //先占优先级0级
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;  //从优先级3级
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE; //IRQ通道被使能
	NVIC_Init(&NVIC_InitStructure);  //初始化NVIC寄存器


	TIM_Cmd(TIM2, ENABLE);  //使能TIMx					 
}

//arr：自动重装值。
//psc：时钟预分频数
void TIM3_Int_Init(u16 arr,u16 psc) 
{
    TIM_TimeBaseInitTypeDef  TIM_TimeBaseStructure;
	NVIC_InitTypeDef NVIC_InitStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE); //时钟使能
	
	//定时器TIM3初始化
	TIM_TimeBaseStructure.TIM_Period = arr-1; //设置在下一个更新事件装入活动的自动重装载寄存器周期的值	
	TIM_TimeBaseStructure.TIM_Prescaler =psc-1; //设置用来作为TIMx时钟频率除数的预分频值
	TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1; //设置时钟分割:TDTS = Tck_tim
	TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;  //TIM向上计数模式
	TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure); //根据指定的参数初始化TIMx的时间基数单位
	TIM_ITConfig(TIM3,TIM_IT_Update,ENABLE ); //使能指定的TIM3中断,允许更新中断

	//中断优先级NVIC设置
	NVIC_InitStructure.NVIC_IRQChannel = TIM3_IRQn;  //TIM3中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 3;  //先占优先级3级
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 3;  //从优先级3级
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE; //IRQ通道被使能
	NVIC_Init(&NVIC_InitStructure);  //初始化NVIC寄存器

	TIM_Cmd(TIM3, ENABLE);  //使能TIMx					 
}

u8 start_m = 0;
u8 start_fi = 0;

float bi = 0;

float Theat_fi = 0;
float fi = 0; //功率因素
float Theat;
float Target_Theat = 0; //正负30度范围
float Target_Theat1 = 0; //正负30度范围 printf
	

float Get_Angle(float angle)  //弧度角度转换
{
	if(angle > 5.0f)
	{
		angle = 5.0f;
	}
	if(angle < -5.0f)
	{
		angle = -5.0f;
	}
	return (float)(angle*3.14159f/180.00000f);
}

//定时器2中断服务程序
void TIM2_IRQHandler(void)   //TIM3中断
{
	if (TIM_GetITStatus(TIM2, TIM_IT_Update) != RESET)  //检查TIM2更新中断发生与否
	{
		TIM_ClearITPendingBit(TIM2, TIM_IT_Update );
		Protection_FastMonitor();  //清除TIMx更新中断标志 
		show_sample_10khz();
		
		
		Theat_fi = theat_u - theat_i; //功率因数角
		 
		
		//这两可注释掉，只是调试观测使用
		fi = arm_cos_f32(Theat_fi);  //90度
		bi = arm_sin_f32(theat_i);

		
		
		if(start_m == 1 )
		{
			m = A_V_PID(Tar_Ua,v3); //单相直流输出闭环 m越大，输出电压越小，m越小，输出电压越大 PID倒过来了
			
			if(start_fi == 1)
			{
				Target_Theat = 0;
				Target_Theat1 = Get_Angle(Target_Theat);
				Theat = A_Theat_fi_PID (Theat_fi, Target_Theat1); //设置功率因素为1  正负0.5
//				Theat = Target_Theat1;
			}



//		
		}
		else
		{ 
			m = 1;
			Theat = 0;
			
		}
//		m = 1;
		Theat = 0;

		a1=arm_sin_f32(theat_u+Theat+3.14159f);  //目标电流
		
		a2=arm_sin_f32(theat_u+Theat );  //目标电流 负半周

		TIM_SetCompare1(TIM1,(u16)(m*4200.0f*a1+TIM1_ARR/2));//PWM1 定时器输入占空比类型为整型
		/* PE8 is TIM1_CH1N, generated from CH1 by TIM1 hardware. */
			 
	}
}

double m;//调制比
float Rms_Ua;//实际有效值
float Ua,Ub,Uc;//瞬时值
float Theat_Ua;//实际电角度
//float Theat_R= 0.26f;//微调角度 15
float Theat_R= 0.0f;//微调角度 15
float Tar_Ua=0.0;//闭环目标有效值
float PRA_err;
float PRB_err;
float PRC_err;
//定时器3中断服务程序
void TIM3_IRQHandler(void)   //TIM3中断
{
	static unsigned char num=0;
	if (TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET)  //检查TIM3更新中断发生与否
	{
		TIM_ClearITPendingBit(TIM3, TIM_IT_Update  );  //清除TIMx更新中断标志

	
		num++;
		if(num==100) //1s
		{
			num=0;
			TimeCount1++;
			if((VolTemp!=_voltemp)||(PlvTemp!=_plvtemp))
			TimeCount2++;
			if(ShortFlag==1)//过流
			TimeCount++;
		}
	}
}
  
//dtime 死区时间 num 通道 
void TIM1_Configuration(u16 arr,u16 psc,u16 dtime,u8 num) 
{
    //定义所有配置结构体
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    TIM_BDTRInitTypeDef TIM_BDTRInitStructure;


    //启用GPIO以及TIM时钟
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE); 
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE); 

	if(num == 1)
	{
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource9, GPIO_AF_TIM1); // CH1
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource8, GPIO_AF_TIM1); // CH1N //互补通道

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9 ;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOE, &GPIO_InitStructure);
	}
	else if (num == 2)
	{
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource11, GPIO_AF_TIM1); // CH2
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource10, GPIO_AF_TIM1); // CH2N //互补通道

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_11 | GPIO_Pin_10 ;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOE, &GPIO_InitStructure);
	}
	else if (num == 3)
	{
	
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource13, GPIO_AF_TIM1); // CH3
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource12, GPIO_AF_TIM1); // CH3N //互补通道

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_13 | GPIO_Pin_12 ;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOE, &GPIO_InitStructure);
	}
	else if (num == 12)
	{

		
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource9, GPIO_AF_TIM1); // CH1
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource8, GPIO_AF_TIM1); // CH1N //互补通道
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource11, GPIO_AF_TIM1); // CH2
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource10, GPIO_AF_TIM1); // CH2N //互补通道

		
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9 |GPIO_Pin_11 | GPIO_Pin_10 ;

		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOE, &GPIO_InitStructure);
	}
	else if (num == 4)
	{

		
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource9, GPIO_AF_TIM1); // CH1
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource8, GPIO_AF_TIM1); // CH1N //互补通道
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource11, GPIO_AF_TIM1); // CH2
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource10, GPIO_AF_TIM1); // CH2N //互补通道
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource13, GPIO_AF_TIM1); // CH3
		GPIO_PinAFConfig(GPIOE, GPIO_PinSource12, GPIO_AF_TIM1); // CH3N //互补通道
		
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9 |GPIO_Pin_11 | GPIO_Pin_10 |GPIO_Pin_13 | GPIO_Pin_12;

		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOE, &GPIO_InitStructure);
	}
	else
	{
		//初始化错误
	}
    TIM_TimeBaseStructure.TIM_Period = arr - 1;//自动重装载值，范围0~65535,
    TIM_TimeBaseStructure.TIM_Prescaler = psc - 1;//分频系数，不为1时，定时器频率挂载总线的两倍（看时钟树得出），所以42000000/42000 	
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;// 不分频 	
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_CenterAligned1;//向上下计数
    TIM_TimeBaseInit(TIM1, &TIM_TimeBaseStructure);	

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;	
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;	
    TIM_OCInitStructure.TIM_OutputNState = TIM_OutputNState_Enable;	
    TIM_OCInitStructure.TIM_Pulse = 1-1; // 
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;//表示当输出比较匹配时，对应的输出引脚将输出高电平
    TIM_OCInitStructure.TIM_OCNPolarity = TIM_OCNPolarity_High;	
    TIM_OCInitStructure.TIM_OCIdleState = TIM_OCIdleState_Reset;	
    TIM_OCInitStructure.TIM_OCNIdleState = TIM_OCNIdleState_Reset;

    TIM_OC1Init(TIM1, &TIM_OCInitStructure);	
    TIM_OC1PreloadConfig(TIM1, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_Pulse = 1-1; 
    TIM_OC2Init(TIM1, &TIM_OCInitStructure);	
    TIM_OC2PreloadConfig(TIM1, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_Pulse = 1-1; 
    TIM_OC3Init(TIM1, &TIM_OCInitStructure);	
    TIM_OC3PreloadConfig(TIM1, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_Timing;
    TIM_OC4Init(TIM1, &TIM_OCInitStructure);	
    TIM_OC4PreloadConfig(TIM1, TIM_OCPreload_Disable);	

    TIM_BDTRInitStructure.TIM_OSSRState = TIM_OSSRState_Enable; //开启影子寄存器
    TIM_BDTRInitStructure.TIM_OSSIState = TIM_OSSRState_Enable;	
    TIM_BDTRInitStructure.TIM_LOCKLevel = TIM_LOCKLevel_1;	
    TIM_BDTRInitStructure.TIM_DeadTime =  dtime;	 //死区时间为 12/SYSTEMCLK (ns)
    TIM_BDTRInitStructure.TIM_Break = TIM_Break_Disable;	//关闭外部break功能
    TIM_BDTRInitStructure.TIM_BreakPolarity = TIM_BreakPolarity_Low;	
    TIM_BDTRInitStructure.TIM_AutomaticOutput = TIM_AutomaticOutput_Disable;
    TIM_BDTRConfig(TIM1, &TIM_BDTRInitStructure);	

    TIM_ARRPreloadConfig(TIM1, ENABLE);	
    TIM_Cmd(TIM1, ENABLE);	
    TIM_CtrlPWMOutputs(TIM1, ENABLE);	
}
//dtime 死区时间 num 通道 
void TIM8_Configuration(u16 arr,u16 psc,u16 dtime,u8 num) 
{
    //定义所有配置结构体
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    TIM_BDTRInitTypeDef TIM_BDTRInitStructure;


    //启用GPIO以及TIM时钟
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA | RCC_AHB1Periph_GPIOB | RCC_AHB1Periph_GPIOC, ENABLE); 
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM8, ENABLE); 

	if(num == 1)
	{
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource6, GPIO_AF_TIM8); // CH1
		GPIO_PinAFConfig(GPIOA, GPIO_PinSource7, GPIO_AF_TIM8); // CH1N
			
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOA, &GPIO_InitStructure);
	    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6;
		GPIO_Init(GPIOC, &GPIO_InitStructure);
	}
	else if(num == 2)
	{
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource7, GPIO_AF_TIM8); // CH2
		GPIO_PinAFConfig(GPIOB, GPIO_PinSource0, GPIO_AF_TIM8); // CH2N
		
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOC, &GPIO_InitStructure);
	    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;
		GPIO_Init(GPIOB, &GPIO_InitStructure);
	}
	else if(num == 3)
	{
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource8, GPIO_AF_TIM8); // CH3
		GPIO_PinAFConfig(GPIOB, GPIO_PinSource1, GPIO_AF_TIM8); // CH3N
		
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOC, &GPIO_InitStructure);
	    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1;
		GPIO_Init(GPIOB, &GPIO_InitStructure);
	}
	else if(num == 4)
	{
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource6, GPIO_AF_TIM8); // CH1
		GPIO_PinAFConfig(GPIOA, GPIO_PinSource7, GPIO_AF_TIM8); // CH1N
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource7, GPIO_AF_TIM8); // CH2
		GPIO_PinAFConfig(GPIOB, GPIO_PinSource0, GPIO_AF_TIM8); // CH2N
		GPIO_PinAFConfig(GPIOC, GPIO_PinSource8, GPIO_AF_TIM8); // CH3
		GPIO_PinAFConfig(GPIOB, GPIO_PinSource1, GPIO_AF_TIM8); // CH3N
		
		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
		GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
		GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
		GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
		GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
		GPIO_Init(GPIOA, &GPIO_InitStructure);

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;
		GPIO_Init(GPIOB, &GPIO_InitStructure);

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1;
		GPIO_Init(GPIOB, &GPIO_InitStructure);

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6;
		GPIO_Init(GPIOC, &GPIO_InitStructure);

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
		GPIO_Init(GPIOC, &GPIO_InitStructure);

		GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;
		GPIO_Init(GPIOC, &GPIO_InitStructure);
	}
	else
	{
		//初始化错误
	}


//    GPIO_PinAFConfig(GPIOA, GPIO_PinSource6, GPIO_AF_TIM8); // BIKN



    TIM_TimeBaseStructure.TIM_Period = arr - 1;					//自动重装载值，范围0~65535,
    TIM_TimeBaseStructure.TIM_Prescaler = psc - 1;					//分频系数，不为1时，定时器频率挂载总线的两倍（看时钟树得出），所以42000000/42000 	
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;	
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_CenterAligned1;
    TIM_TimeBaseInit(TIM8, &TIM_TimeBaseStructure);	

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;	
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;	
    TIM_OCInitStructure.TIM_OutputNState = TIM_OutputNState_Enable;	
    TIM_OCInitStructure.TIM_Pulse = 1 - 1; // 0.5% 占空比
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;	
    TIM_OCInitStructure.TIM_OCNPolarity = TIM_OCNPolarity_High;	
    TIM_OCInitStructure.TIM_OCIdleState = TIM_OCIdleState_Reset;	//高电平有效配置
    TIM_OCInitStructure.TIM_OCNIdleState = TIM_OCNIdleState_Reset; //低电平有效配置

    TIM_OC1Init(TIM8, &TIM_OCInitStructure);	
    TIM_OC1PreloadConfig(TIM8, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_Pulse =  1 - 1; // 0.5% 占空比
    TIM_OC2Init(TIM8, &TIM_OCInitStructure);	
    TIM_OC2PreloadConfig(TIM8, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_Pulse =  1 - 1; // 0.5% 占空比
    TIM_OC3Init(TIM8, &TIM_OCInitStructure);	
    TIM_OC3PreloadConfig(TIM8, TIM_OCPreload_Enable);	

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_Timing;
    TIM_OC4Init(TIM8, &TIM_OCInitStructure);	
    TIM_OC4PreloadConfig(TIM8, TIM_OCPreload_Disable);	

    TIM_BDTRInitStructure.TIM_OSSRState = TIM_OSSRState_Disable;	
    TIM_BDTRInitStructure.TIM_OSSIState = TIM_OSSIState_Disable;	
    TIM_BDTRInitStructure.TIM_LOCKLevel = TIM_LOCKLevel_1;	
    TIM_BDTRInitStructure.TIM_DeadTime = dtime;	
    TIM_BDTRInitStructure.TIM_Break = TIM_Break_Disable;	
    TIM_BDTRInitStructure.TIM_BreakPolarity = TIM_BreakPolarity_Low;	
    TIM_BDTRInitStructure.TIM_AutomaticOutput = TIM_AutomaticOutput_Disable;
    TIM_BDTRConfig(TIM8, &TIM_BDTRInitStructure);	

    TIM_ARRPreloadConfig(TIM8, ENABLE);	
    TIM_Cmd(TIM8, ENABLE);	
    TIM_CtrlPWMOutputs(TIM8, ENABLE);
}




void TIM1_UP_TIM10_IRQHandler(void)
{

	if(TIM_GetITStatus(TIM1,TIM_IT_Update)!= RESET) //溢出中断
	{

    }
	  TIM_ClearITPendingBit(TIM1,TIM_IT_Update);  //清除中断标志位	
}

void TIM8_UP_TIM13_IRQHandler(void)
{

	if(TIM_GetITStatus(TIM8,TIM_IT_Update)!= RESET) //溢出中断
	{
	

    }
	  TIM_ClearITPendingBit(TIM8,TIM_IT_Update);  //清除中断标志位
}


void TIM4_Int_Init(u16 arr,u16 psc)
{
	TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
	NVIC_InitTypeDef NVIC_InitStructure;
	
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM4,ENABLE);  ///使能TIM3时钟
	
    TIM_TimeBaseInitStructure.TIM_Period = arr-1; 	//自动重装载值
	TIM_TimeBaseInitStructure.TIM_Prescaler=psc-1;  //定时器分频
	TIM_TimeBaseInitStructure.TIM_CounterMode=TIM_CounterMode_Up; //向上计数模式
	TIM_TimeBaseInitStructure.TIM_ClockDivision=TIM_CKD_DIV1; 
	
	TIM_TimeBaseInit(TIM4,&TIM_TimeBaseInitStructure);//初始化TIM3
	
	TIM_ITConfig(TIM4,TIM_IT_Update,ENABLE); //允许定时器4更新中断
	TIM_Cmd(TIM4,ENABLE); //使能定时器3
	
	NVIC_InitStructure.NVIC_IRQChannel=TIM4_IRQn; //定时器3中断
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority=0x00; //抢占优先级1
	NVIC_InitStructure.NVIC_IRQChannelSubPriority=0x00; //子优先级3
	NVIC_InitStructure.NVIC_IRQChannelCmd=ENABLE;
	NVIC_Init(&NVIC_InitStructure);
}





