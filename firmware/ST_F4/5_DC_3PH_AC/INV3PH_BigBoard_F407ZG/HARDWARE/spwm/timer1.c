#include "timer1.h"



////* 高级定时器互补pwm波配置环节 *////


/**
  * TIM1
  * GPIOA_Pin_8-11  对应 TIM1的CH1-CH4
  * GPIOB_Pin_13-15 对应 TIM1的CH1N-CH3N
  * GPIOB_Pin_12    对应 TIM1的BKIN
  *
  * TIM8
  * GPIOC_Pin_6-8   对应 TIM8的CH1-CH3
  * GPIOA_Pin_7 GPIOB_Pin_0     对应 TIM8的CH1N-CH2N
  * GPIOA_Pin_6     对应 TIM8的BKIN
*/

//PWM互补输出
void TIM8_PWM_CHN_Init(u16 arr, u16 psc)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_BDTRInitTypeDef TIM_BDTRInitStructure;

      RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM8, ENABLE); 
      RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC | RCC_AHB1Periph_GPIOB | RCC_AHB1Periph_GPIOA, ENABLE);  //复用时钟

	GPIO_PinAFConfig(GPIOC,GPIO_PinSource6,GPIO_AF_TIM8);    		 //a桥臂上管
	GPIO_PinAFConfig(GPIOA,GPIO_PinSource7,GPIO_AF_TIM8);    		 //a桥臂下管
	GPIO_PinAFConfig(GPIOC,GPIO_PinSource7,GPIO_AF_TIM8);    		 //b桥臂上管
	GPIO_PinAFConfig(GPIOB,GPIO_PinSource0,GPIO_AF_TIM8);    		 //b桥臂下管
	GPIO_PinAFConfig(GPIOC,GPIO_PinSource8,GPIO_AF_TIM8);    		 //c桥臂上管
	GPIO_PinAFConfig(GPIOB,GPIO_PinSource1,GPIO_AF_TIM8);    		 //c桥臂下管
	
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7 | GPIO_Pin_8;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_NOPULL;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
	
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
	
    //时基单元设置
    TIM_TimeBaseInitStructure.TIM_Period = arr;
    TIM_TimeBaseInitStructure.TIM_Prescaler = psc;
    TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;				//只有高级定时器需要设置，其他定时器可以不设置。
    TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_CenterAligned1;
    TIM_TimeBaseInit(TIM8, &TIM_TimeBaseInitStructure);

    //死区设置   不设置的话 互补波形完全对称 死区时间为0
    TIM_BDTRInitStructure.TIM_OSSRState = TIM_OSSRState_Enable;
    TIM_BDTRInitStructure.TIM_OSSIState = TIM_OSSIState_Enable;
    TIM_BDTRInitStructure.TIM_LOCKLevel = TIM_LOCKLevel_1;
    TIM_BDTRInitStructure.TIM_DeadTime = 0x2F;
    TIM_BDTRInitStructure.TIM_Break = TIM_Break_Disable;
    TIM_BDTRInitStructure.TIM_BreakPolarity = TIM_BreakPolarity_Low;
    TIM_BDTRInitStructure.TIM_AutomaticOutput = TIM_AutomaticOutput_Enable;
    TIM_BDTRConfig(TIM8, &TIM_BDTRInitStructure);
    //输出模式设置
    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_OutputNState = TIM_OutputNState_Enable;
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;
    TIM_OCInitStructure.TIM_OCNPolarity = TIM_OCNPolarity_High;
 	TIM_OCInitStructure.TIM_OCIdleState = TIM_OCIdleState_Set;
    TIM_OCInitStructure.TIM_OCNIdleState = TIM_OCNIdleState_Reset;
//    TIM_OCInitStructure.TIM_Pulse = 400; 							    //设置比较寄存器值 调节占空比 此程序在主函数中直接用 TIM_SetCompare（）方法设置
	
    TIM_OC1Init(TIM8, &TIM_OCInitStructure);							//TIM1_OC1   PA8
    TIM_OC2Init(TIM8, &TIM_OCInitStructure);							//TIM1_OC2   PA9
		TIM_OC3Init(TIM8, &TIM_OCInitStructure);							//TIM1_OC3   PA10
//  TIM_OC4Init(TIM1, &TIM_OCInitStructure);							//TIM1_OC4   PA11

	//使能自动重装载  直到产生更新事件才能更改设置
    TIM_OC1PreloadConfig(TIM8, TIM_OCPreload_Enable);
    TIM_OC2PreloadConfig(TIM8, TIM_OCPreload_Enable);
		TIM_OC3PreloadConfig(TIM8, TIM_OCPreload_Enable);
//  TIM_OC4PreloadConfig(TIM1, TIM_OCPreload_Enable);
    
    TIM_ARRPreloadConfig(TIM8, DISABLE);
    TIM_Cmd(TIM8, DISABLE);
    TIM_CtrlPWMOutputs(TIM8, DISABLE);									//高级定时器才有  必须打开
}


void TIM1_PWM_CHN_Init(u16 arr, u16 psc)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseInitStructure;
    TIM_OCInitTypeDef TIM_OCInitStructure;
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_BDTRInitTypeDef TIM_BDTRInitStructure;

      RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE); 
      RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE);  //复用时钟

	GPIO_PinAFConfig(GPIOE,GPIO_PinSource9,GPIO_AF_TIM1);    		 //a相上管
	GPIO_PinAFConfig(GPIOE,GPIO_PinSource8,GPIO_AF_TIM1);    		 //a相下管
	
	GPIO_PinAFConfig(GPIOE,GPIO_PinSource11,GPIO_AF_TIM1);    		 //b相上管	
	GPIO_PinAFConfig(GPIOE,GPIO_PinSource10,GPIO_AF_TIM1);    		 //b相下管
	
	GPIO_PinAFConfig(GPIOE,GPIO_PinSource13,GPIO_AF_TIM1);    		 //c相上管
	GPIO_PinAFConfig(GPIOE,GPIO_PinSource12,GPIO_AF_TIM1);    		 //c相下管
	
	
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9 | GPIO_Pin_10 | GPIO_Pin_11 | GPIO_Pin_12 | GPIO_Pin_13;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_NOPULL;
    GPIO_Init(GPIOE, &GPIO_InitStructure);
	
    //时基单元设置
    TIM_TimeBaseInitStructure.TIM_Period = arr;
    TIM_TimeBaseInitStructure.TIM_Prescaler = psc;
    TIM_TimeBaseInitStructure.TIM_RepetitionCounter = 0;				//只有高级定时器需要设置，其他定时器可以不设置。
    TIM_TimeBaseInitStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseInitStructure.TIM_CounterMode = TIM_CounterMode_CenterAligned1;
    TIM_TimeBaseInit(TIM1, &TIM_TimeBaseInitStructure);

    //死区设置   不设置的话 互补波形完全对称 死区时间为0
    TIM_BDTRInitStructure.TIM_OSSRState = TIM_OSSRState_Enable;
    TIM_BDTRInitStructure.TIM_OSSIState = TIM_OSSIState_Enable;
    TIM_BDTRInitStructure.TIM_LOCKLevel = TIM_LOCKLevel_1;
    TIM_BDTRInitStructure.TIM_DeadTime = 0x4F;
    TIM_BDTRInitStructure.TIM_Break = TIM_Break_Disable;
    TIM_BDTRInitStructure.TIM_BreakPolarity = TIM_BreakPolarity_Low;
    TIM_BDTRInitStructure.TIM_AutomaticOutput = TIM_AutomaticOutput_Enable;
    TIM_BDTRConfig(TIM1, &TIM_BDTRInitStructure);
    //输出模式设置
    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_OutputNState = TIM_OutputNState_Enable;
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;
    TIM_OCInitStructure.TIM_OCNPolarity = TIM_OCNPolarity_High;
 	TIM_OCInitStructure.TIM_OCIdleState = TIM_OCIdleState_Set;
    TIM_OCInitStructure.TIM_OCNIdleState = TIM_OCNIdleState_Reset;
//    TIM_OCInitStructure.TIM_Pulse = 400; 							    //设置比较寄存器值 调节占空比 此程序在主函数中直接用 TIM_SetCompare（）方法设置
	
    TIM_OC1Init(TIM1, &TIM_OCInitStructure);							//TIM1_OC1   PA8
    TIM_OC2Init(TIM1, &TIM_OCInitStructure);							//TIM1_OC2   PA9
		TIM_OC3Init(TIM1, &TIM_OCInitStructure);							//TIM1_OC3   PA10
//  TIM_OC4Init(TIM1, &TIM_OCInitStructure);							//TIM1_OC4   PA11

	//使能自动重装载  直到产生更新事件才能更改设置
    TIM_OC1PreloadConfig(TIM1, TIM_OCPreload_Enable);
    TIM_OC2PreloadConfig(TIM1, TIM_OCPreload_Enable);
		TIM_OC3PreloadConfig(TIM1, TIM_OCPreload_Enable);
//  TIM_OC4PreloadConfig(TIM1, TIM_OCPreload_Enable);
    
    TIM_ARRPreloadConfig(TIM1, DISABLE);
    TIM_Cmd(TIM1, DISABLE);
    TIM_CtrlPWMOutputs(TIM1, DISABLE);									//高级定时器才有  必须打开
}


