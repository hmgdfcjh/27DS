#include "KEY.h"
#include "system.h"




//按键初始化函数

void KEY_Init(void)
{

	GPIO_InitTypeDef  GPIO_InitStructure;

	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE);//使能GPIOE时钟
	
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1|GPIO_Pin_0; //KEY1 对应引脚
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN;//普通输入模式
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;//100M
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP ;//上拉
	GPIO_Init(GPIOE, &GPIO_InitStructure);//初始化GPIOE10
	
//	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0; //KEY2 对应引脚
//	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN;//普通输入模式
//	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP ;//上拉
//	GPIO_Init(GPIOE, &GPIO_InitStructure);//初始化GPIOE10
	
	 
 
}
void Fan_Init(void)
{

	GPIO_InitTypeDef  GPIO_InitStructure;

	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);//使能GPIOE时钟
	
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3|GPIO_Pin_4; //KEY1 对应引脚
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_OUT;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;//100M
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_DOWN ;//上拉
	GPIO_Init(GPIOB, &GPIO_InitStructure);//初始化GPIOE10
 
}

//按键处理函数
//返回按键值
//mode:0,不支持连续按;1,支持连续按;
//0，没有任何按键按下
//1，KEY1按下
//2，KEY2按下
//注意此函数有响应优先级,KEY1>KEY2!!
u8 KEY_Scan(u8 mode)
{	 
	static u8 key_up=1;//按键按松开标志
	if(mode)key_up=1;  //支持连按		  
	if(key_up&&(KEY1==0||KEY2==0))
	{
//		delay_ms(2);//去抖动 
		key_up=0;
		if(KEY1==0)return KEY1_PRES;
		else if(KEY2==0)return KEY2_PRES;
	}else if(KEY1==1&&KEY2==1) key_up=1; 	    
 	return 0;// 无按键按下
}

			
void Keyscan()
{
	uint8_t keytemp=0,keytemp1=0;
	static uint8_t mode=0;				
			keytemp= KEY_Scan(0);
//      printf("keytemp= %d\r\n",keytemp);//调试用
			if(keytemp==2) //选择按键2
			{
				mode += 1;
				OLED_ShowNumber(48,48,mode,1,16);
				OLED_Refresh_Gram();
				if(mode==1) OLED_ShowString(64,48,(uint8_t*)"V+",16,1);
				if(mode==2) 
				{
					OLED_ShowString(64,48,(uint8_t*)"V  ",16,1);
					OLED_ShowString(64,48,(uint8_t*)"V- ",16,1);
				}
				if(mode==3) OLED_ShowString(64,48,(uint8_t*)"f+ ",16,1);
				if(mode==2) 
				{
					OLED_ShowString(64,48,(uint8_t*)"f  ",16,1);
					OLED_ShowString(64,48,(uint8_t*)"f- ",16,1);
				}
				if(mode > 4)
				{
					mode = 0;
				}
			}
			
			switch(mode)
			{
				case 0: //幅值加
					break;
//				keytemp1= KEY_Scan(1);
//				printf("keytemp1= %d\r\n",keytemp1);//调试用
				case 1: //幅值加
						if(keytemp1==1) //幅值加
						{
								TimeCount2=0;
						if(VolTemp<(Voltage/10))
									VolTemp++;
								
						}	
						break;
				case 2: //幅值减
						if(keytemp1==1) 
						{
							TimeCount2=0;
							if(VolTemp>0)
									VolTemp--; 	
								
						}	
						break;
				case 3: //频率加
						if(keytemp1==1) //频率加
						{
							TimeCount2=0;
							if(PlvTemp<200)
									PlvTemp++;
								
						}	
						break;
				case 4: ////频率减
						if(keytemp1==1) 
						{
							 TimeCount2=0;
								if(PlvTemp>2)
									PlvTemp--;  
								
						}	
						break;
					}

				if(keytemp!=0 && keytemp1!=0)
					;
//			Display();						
				
} 

//void KEY2_Init(void)//定义 按键初始化函数
//{
//	GPIO_InitTypeDef GPIO_InitStructure;//定义结构体变量，IO初始化函数中数据传入使用
//	
//	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOD,ENABLE);//PB时钟，使能
//	
//	GPIO_InitStructure.GPIO_Mode=GPIO_Mode_IN;//普通输入模式
//	GPIO_InitStructure.GPIO_PuPd=GPIO_PuPd_DOWN;//
//	GPIO_InitStructure.GPIO_Speed=GPIO_Speed_100MHz;
//	
//	GPIO_InitStructure.GPIO_Pin=GPIO_Pin_1;//WK_UP
//	GPIO_Init(GPIOD,&GPIO_InitStructure);//初始化
//}

void EXTIX_Init(void)
{
	NVIC_InitTypeDef   NVIC_InitStructure;
	EXTI_InitTypeDef   EXTI_InitStructure;

	GPIO_InitTypeDef GPIO_InitStructure;//定义结构体变量，IO初始化函数中数据传入使用
	
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB,ENABLE);//PB时钟，使能
	
	GPIO_InitStructure.GPIO_Mode=GPIO_Mode_IN;//普通输入模式
	GPIO_InitStructure.GPIO_PuPd=GPIO_PuPd_DOWN;//
	GPIO_InitStructure.GPIO_Speed=GPIO_Speed_25MHz;
	
	GPIO_InitStructure.GPIO_Pin=GPIO_Pin_3;//WK_UP
	GPIO_Init(GPIOB,&GPIO_InitStructure);//初始化
	
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_SYSCFG, ENABLE);//使能SYSCFG时钟

	SYSCFG_EXTILineConfig(EXTI_PortSourceGPIOB, EXTI_PinSource3);//PB1 连接到中断线1
	
	
	/* 配置EXTI_Line1,3 0 */
	EXTI_InitStructure.EXTI_Line = EXTI_Line3;
	EXTI_InitStructure.EXTI_Mode = EXTI_Mode_Interrupt;//中断事件
	EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising; //下降沿触发
	EXTI_InitStructure.EXTI_LineCmd = ENABLE;//中断线使能
	EXTI_Init(&EXTI_InitStructure);//配置

	
	NVIC_InitStructure.NVIC_IRQChannel = EXTI3_IRQn;//外部中断1
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x03;//抢占优先级0
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0x00;//子优先级2
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;//使能外部中断通道
	NVIC_Init(&NVIC_InitStructure);//配置
}

u8 flag=0;
extern u16 exti_time;
//外部中断1服务程序 按键1---KEY1
void EXTI3_IRQHandler(void)
{
//	delay_ms(1);	//消抖
//	
//	if(exti_time>1)
//	{
//		LED = ~LED;
//		exti_time=0;
//		PWM_Index[0] = 0;//A 相
//		PWM_Index[1] = group_length*1/3;//B 相
//		PWM_Index[2] = (group_length*2/3);//C 相
//		
//	
//	}
	EXTI_ClearITPendingBit(EXTI_Line3);//清除LINE1上的中断标志位 
//	if(flag==0)
//	{
//		flag=1;

////	}		
	
}







