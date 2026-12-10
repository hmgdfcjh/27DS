#include "sys.h"
#include "delay.h"
#include "usart.h"
#include "led.h"
#include "vofa.h"
#include "AD.h"
#include "OLED.h"
#include "key.h"
#include "timer1.h"
#include "inveter.h"
#include "uart3.h"
#include "serial_debug.h"
#include "voltage_control.h"
#include "voltage_sampling.h"
#include "relay.h"
#include "gate_driver.h"

uint32_t switch_ = 0,flag = 0,flag2 = 0,i=0;
uint8_t data[4]; 			//定义一组大小为4的8位数组，用于串口发送浮点型给vofa
float udc[10],x;
volatile float output_phase_index = 0.0f;

//pid结构体
						
pfc_typedef pfc;		
inveter_typedef invt;


int main(void)
{ 	//
	u8 serial_run;
	u8 serial_key;
	invt_init(&invt);
	get_sin_tab1(PointMax, 1.0f);
	pfc_init(&pfc, 0.00005f);
	VoltageControl_Init();
	VoltageSampling_Init();
	GateDriver_Init();		//PC5 high disables all UCC21520 outputs
	TIM8_PWM_CHN_Init(2100-1,2 - 1);
	TIM1_PWM_CHN_Init(2100-1,2 - 1);
	KEY_Init();
	LED_Init();
	Relay_Init();			//PD15 active-high relay, default disconnected
	delay_init(168);		//延时初始化 
	OLED_Init();
	UART3_Init(UART3_DEBUG_BAUDRATE);
	SerialDebug_Init();
	
	MyTIM3_Init(50,84);		//20KHz
	MyADC1_Init();
	MyDMA1_Init();
	TIM_Cmd(TIM3,ENABLE);	//使能定时器 开始触发ADC采样

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);//设置系统中断优先级分组2
	//
	while(1)
	{
		
		switch_ = KEY_Scan3(0, switch_);
		
		/* The fast PR loop always uses voltage feedback. Keep every driver
		   disabled until the voltage module midpoints are calibrated. */
		if(switch_ == 1 && flag == 1 &&
		   VoltageSampling_OffsetsReady() != 0U)	//*>开启pwm波
		{	
			flag = 0;
			flag2 = 1;
			GateDriver_SetDisabled(1U);
			VoltageControl_SetRunning(1U);
			/* Start from the neutral 50% duty point before enabling the bridge. */
			TIM8->CCR1 = 1050U;
			TIM8->CCR2 = 1050U;
			TIM8->CCR3 = 1050U;
			TIM1->CCR1 = 1050U;
			TIM1->CCR2 = 1050U;
			TIM1->CCR3 = 1050U;
			TIM_ARRPreloadConfig(TIM8, ENABLE);
			TIM_Cmd(TIM8, ENABLE);
			TIM_CtrlPWMOutputs(TIM8, ENABLE);		
			TIM_ARRPreloadConfig(TIM1, ENABLE);
			TIM_Cmd(TIM1, ENABLE);
			TIM_CtrlPWMOutputs(TIM1, ENABLE);
			/* PWM peripherals are stable before the isolated drivers are enabled. */
			GateDriver_SetDisabled(0U);
		}											//·<
		
		if(switch_ == 0 && flag == 0)				//*>关闭pwm
		{
			flag = 1;
			flag2 = 0;
			/* Disable every UCC21520 before changing or stopping PWM outputs. */
			GateDriver_SetDisabled(1U);
			VoltageControl_SetRunning(0U);
			invt_init(&invt);
			TIM_Cmd(TIM3,ENABLE);
			TIM_ARRPreloadConfig(TIM8, DISABLE);
			TIM_Cmd(TIM8, DISABLE);
			TIM_CtrlPWMOutputs(TIM8, DISABLE);									
			TIM8->CCR1 = 0;
			TIM8->CCR2 = 0;
			TIM8->CCR3 = 0;
			TIM_ARRPreloadConfig(TIM1, DISABLE);
			TIM_Cmd(TIM1, DISABLE);
			TIM_CtrlPWMOutputs(TIM1, DISABLE);
			TIM1->CCR1 = 0;
			TIM1->CCR2 = 0;
			TIM1->CCR3 = 0;
			i=0;
			output_phase_index = 0.0f;
		}											//·<

		KEY_Calculate(0);
		VoltageSampling_Process();
		VoltageControl_Process();
		SerialDebug_Process((u8)(flag2 != 0U));
		if (SerialDebug_TakeRunRequest(&serial_run) != 0U)
		{
			switch_ = (uint32_t)serial_run;
		}
		if (SerialDebug_TakeKeyRequest(&serial_key) != 0U)
		{
			if (serial_key == 4U) switch_ = (switch_ == 0U) ? 1U : 0U;
			else KEY_Inject(serial_key);
		}
	}
}


void DMA2_Stream0_IRQHandler(void)
{
   if(DMA_GetITStatus(DMA2_Stream0, DMA_IT_TCIF0)!=RESET)
	{
		static uint32_t  n=0, flag3=0, k=0;
		int j;
		static float max=0,min=0,a=0;
		float duty1 = 0,duty2 = 0;
		float soft_start;
		float modulation_u;
		float modulation_v;
		float modulation_w;
		float vofa_f[5];		//vofa传送数据数组（大小为数据曲线个数）						

		GPIO_SetBits(GPIOB,GPIO_Pin_1);//设置为高电平
		
		VoltageSampling_SampleISR(ADC_Value[0], ADC_Value[1],
							  (u8)(flag2 != 0U), serial_output_frequency_hz);
		VoltageSampling_ConvertInstant(ADC_Value[0], ADC_Value[1],
								 &invt.eab, &invt.ebc);
		invt.ea = (2.0f*invt.eab + invt.ebc)*0.333333f;
		invt.ec = (2.0f*invt.ebc + invt.eab)*-0.333333f;
		/* PC2/PC3 current sampling is temporarily disabled. Keep the current
		   terms at zero so no stale ADC data enters the control loop. */
		invt.ia = 0.0f;
		invt.ic = 0.0f;
		SerialDebug_SampleISR(invt.eab, invt.ebc);

		
		
		
		//
		if(flag2)									   		//*>
		{	
			i = (uint32_t)output_phase_index;
			k=i+133;
			if(k>=400)	k-=400;
			j=i-133;
			if(j<0)	j+=400;
			soft_start = VoltageControl_SoftStartStepISR();
			invt.vref = serial_phase_peak_reference_v * soft_start *
						VoltageControl_GetReferenceScale();
			invt.ea_ref = invt.vref * sinData[i];
			invt.ec_ref = invt.vref * sinData[k];
			invt_loop(&invt);
//			TIM8->CCR1 = (1 + sinData[i]) * 1050;
//			TIM8->CCR2 = (1 + sinData[j]) * 1050;	
//			TIM1->CCR3 = (1 + sinData[k]) * 1050;		
			
			//*spwm
			modulation_u = VoltageControl_ApplyPhase(invt.vm_a, 0U);
			modulation_v = VoltageControl_ApplyPhase(invt.vm_b, 1U);
			modulation_w = VoltageControl_ApplyPhase(invt.vm_c, 2U);
			TIM8->CCR1 = (u32)((1.0f + modulation_u) * 1050.0f);
			TIM8->CCR2 = (u32)((1.0f + modulation_v) * 1050.0f);	
			TIM1->CCR3 = (u32)((1.0f + modulation_w) * 1050.0f);	
			VoltageControl_RecordCCR((u16)TIM8->CCR1, (u16)TIM8->CCR2,
								 (u16)TIM1->CCR3);
			
			//*svpwm
//			TIM8->CCR1 = invt.svm_a * 2100;
//			TIM8->CCR2 = invt.svm_b * 2100;	
//			TIM1->CCR3 = invt.svm_c * 2100;	
			output_phase_index += serial_output_frequency_hz * 0.02f;
			while (output_phase_index >= 400.0f) output_phase_index -= 400.0f;
		}											   		//
		
		
		
		
	  //*测试
//		vofa_f[0] = invt.eab;							//
//		vofa_f[1] = invt.ebc;
//		vofa_f[2] = sinData[k];
//		vofa_f[3] = pfc.beta;					
				
//		send_to_vofa2(vofa_f, data, 2);					 
		
		GPIO_ResetBits(GPIOB,GPIO_Pin_1);//设置为低电平
		DMA_ClearITPendingBit(DMA2_Stream0, DMA_IT_TCIF0);
		
	}
}

