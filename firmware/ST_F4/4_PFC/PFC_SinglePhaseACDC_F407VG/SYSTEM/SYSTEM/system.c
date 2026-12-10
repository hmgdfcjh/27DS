#include "system.h" 


void system_init(void)
{
	SystemInit();//系统时钟初始化
	SystemCoreClockUpdate();//系统时钟更新，此处会把时钟频率存放在SystemCoreClock
	delay_init(168);
//	uart_init(230400);//1152000
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);//设置系统中断优先级分组2
//    uart4_init(115200);
	uart1_init(115200);
//	uart2_init(115200);
	OLED_Init();
	OLED_Clear(); 
	if(SystemCoreClock!=168000000)  // 时钟是否为168MHz
	{
		//主频不为168MHz
		OLED_Clear(); 
		while(1)
		{
			OLED_ShowString(0,0,(uint8_t*)"error!",16,1);
			OLED_Refresh_Gram();	//=====OLED刷新显示
		}
	}
//	Fan_Init();
//	Fan_ON1();

//定时器时钟84M，分频系数8400，所以84M/8400=10Khz的计数频率，计数1次为100us  
	/* TIM2 is started after GPIO, PWM, protection and ADC are ready. */
//	getSinPlv(PlvTemp);	//更新频率 默认50Hz
	getSinPlv(50);	
	getPhase(0,0,0);
//	EXTIX_Init();
	TIM3_Int_Init(8400,1);//10Khz频率---0.1ms 
	//单相
	SOGI_Parameter_Init(&SOGI_U, 1.414f, TS, 314.15926f);//电压SOGI初始化 500hz--0.002s
	SOGI_Parameter_Init(&SOGI_I, 1.414f, TS, 314.15926f);//电压SOGI初始化 500hz--0.002s
	SOGI_pll_lock_U_init();//电压锁相环初始化函数
	SOGI_pll_lock_I_init();//电流锁相环初始化函数

	TIM4_Int_Init(8400,1);//84,200

//	本项目要驱动IR2104晶闸管，死区时间设置为520ns，此处TIM_DeadTime =25；
//  系统时钟周期：T_DTS=1/(时钟频率)=1/168M=5.9524ns；deathtime = 520/T_DTS = 88
	//设置频率为168M/1;，对应PWM频率为168M/8400=20Khz  TIM1_ARR == 8400
	Protection_Init();
	Relay_Init();
	TIM1_Configuration(TIM1_ARR,1,88,1); //PE9=TIM1_CH1, PE8=TIM1_CH1N
	Protection_ForceStop();

	show(1);
	LED_Init();
	KEY_Init();
	ADC_Config();
	TIM2_Int_Init(84,100);//10 kHz control/protection/display sampling
//	Adc_Init();
	
//	Fan_OFF1();  //风扇1关闭
//	
}
