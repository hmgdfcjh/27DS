#include "key.h"
#include "serial_debug.h"

static volatile u8 key_injected = 0U;

void KEY_Inject(u8 key)
{
	if ((key >= 1U) && (key <= 6U))
	{
		key_injected = key;
	}
}


////* 按键调节模块 *////

void KEY_Init(void)
{

	GPIO_InitTypeDef  GPIO_InitStructure;

	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC|RCC_AHB1Periph_GPIOE, ENABLE);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_4;;         
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN;							  //普通输入模式
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;						  //100M
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP ;							  //上拉
	GPIO_Init(GPIOE, &GPIO_InitStructure);									 
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_13;        
	GPIO_Init(GPIOC, &GPIO_InitStructure);
} 


u8 KEY_Scan3(u8 mode,int switch_)
{
	static u8 key_up=1; 
	if(mode)key_up=1;  	     //支持连按		
	if(key_up && KEY4==0)
	{
//		delay_ms(10);		 //去抖动 
		key_up=0;
		return !switch_;	
	}
	else if(KEY4==1)key_up=1;
	return switch_;
}


//读取参数调节按钮键值
u8 KEY_Scan1(u8 mode)		
{ 	 
	static u8 key_up=1; 
	if ((key_injected >= 1U) && (key_injected <= 4U))
	{
		u8 key = key_injected;
		key_injected = 0U;
		return key;
	}
	if(mode)key_up=1;  	 	   //支持连按		  
	if(key_up&&(KEY1==0||KEY2==0||KEY3==0||KEY4==0))
	{
//		delay_ms(10);		  //去抖动 
		key_up=0;
		if(KEY1==0)		return KEY_KP_UP;
		else if(KEY2==0)return KEY_KP_DOWM;
		else if(KEY3==0)return KEY_KI_UP;
		else if(KEY4==0)return KEY_KI_DOWM;
		
	}
	else if(KEY1==1&&KEY2==1&&KEY3==1&&KEY4==1)key_up=1; 	   //按键按松开标志 
 	return 0;												   // 无按键按下
}


/**
  * 按键模块函数
  * i: 		oled显示屏行读取
  * clx: 	oled清屏操作使能标志位（x范围0~4）
  * flag:   主子界面操作切换标志位
  */
void KEY_Calculate(u8 mode)					  
{ 	 
#if 0
	static int   key_up = 1,
					  i = 0,
		              flag = 1,
					  cl0 = 1,
					  cl1 = 1,
					  cl2 = 1,
					  cl3 = 1,
					  cl4 = 1;
	
	if(mode)key_up=1;  	 	   //支持连按
	
	if(flag == 1)
	{
		OLED_ShowString(0, i, ">");
		OLED_ShowString(1, 0, "1:data");
		OLED_ShowString(1, 1, "2:");
		OLED_ShowString(1, 2, "3:");
		OLED_ShowString(1, 3, "4:");
	}
	
	//
	if((key_up == 1&&(KEY1 == 0||KEY2 == 0)&&flag == 1) ||
	   ((key_injected == 1U || key_injected == 2U) && flag == 1))
	{
		u8 menu_key = key_injected;
		if (menu_key != 0U) key_injected = 0U;
		else key_up = 0;
//		delay_ms(10);		  //去抖动 
		if((menu_key == 1U) || ((menu_key == 0U) && (KEY1 == 0)))
		{
			i++;
			if(i ==4)
			{
				i = 0;
				OLED_ShowString(0, 3, " ");
				OLED_ShowString(0, i, ">");
			}
			else
			{
				OLED_ShowString(0, i-1, " ");
				OLED_ShowString(0, i, ">");
			}
		}
		if((menu_key == 2U) || ((menu_key == 0U) && (KEY2 == 0)))
		{
			i--;
			if(!(i+1))
			{
				i = 3;
				OLED_ShowString(0, 0, " ");
				OLED_ShowString(0, i, ">");
			}
			else
			{
				OLED_ShowString(0, i+1, " ");
				OLED_ShowString(0, i, ">");
			}
		}
	}
	
	//
	if(flag == 0)
	{
		switch(i)
		{
			case 0:	if(cl0 == 1)
					{
						OLED_Clear();
						cl0 = 0;
						cl1 = 1;
						cl2 = 1;
						cl3 = 1;
						cl4 = 1;
					}
					 show2(&invt);
					 vref_adjust(&invt);
					 break;
							
			case 1:	if(cl1 == 1)
					{
						OLED_Clear();
						cl0 = 1;
						cl1 = 0;
						cl2 = 1;
						cl3 = 1;
						cl4 = 1;
					}
					 break;
							
			case 2:	if(cl2 == 1)
					{
						OLED_Clear();
						cl0 = 1;
						cl1 = 1;
						cl2 = 0;
						cl3 = 1;
						cl4 = 1;
					}
					 show_AD();
					 break;
		
			case 3:	if(cl3 == 1)
					{
						OLED_Clear();
						cl0 = 1;
						cl1 = 1;
						cl2 = 1;
						cl3 = 0;
						cl4 = 1;
					}
					 break;	
					
			default: break;
		}
	}
		
	//进入子界面
	if((key_up == 1&&KEY5 == 0) || (key_injected == 5U))
	{
		if (key_injected == 5U) key_injected = 0U;
		else key_up = 0;
//		delay_ms(10);		   //去抖动 
		flag = 0;			   
			
	}
	
	//回主界面
	if((key_up ==1&&KEY6 == 0) || (key_injected == 6U))
	{
		if (key_injected == 6U) key_injected = 0U;
		else key_up = 0;
//		delay_ms(10);			  //去抖动 
		flag = 1;
		if(cl4 == 1)
		{
			OLED_Clear();
			cl0 = 1;
			cl1 = 1;
			cl2 = 1;
			cl3 = 1;
			cl4 = 0;
		}
	}
			
		
	
	else if(KEY1==1&&KEY2==1&&KEY3==1&&KEY4==1&&KEY5==1&&KEY6==1)key_up=1; 	   //按键按松开标志 

	/* Injected keys are one-shot, including keys unused on the current page. */
	if (key_injected != 0U) key_injected = 0U;
#endif
	static u8 key_ready = 1U;
	static u8 page = 0U;
	static u8 in_subpage = 0U;
	static u8 frequency_locked = 1U;
	static u8 selected_digit = 2U;
	static u8 redraw = 1U;
	static float displayed_frequency = -1.0f;
	u8 key_event = 0U;

	if (mode != 0U) key_ready = 1U;

	/* Serial key injection and physical keys share one event path. KEY4 is
	 * deliberately excluded: KEY_Scan3 owns PWM start/stop independently. */
	if (key_injected != 0U)
	{
		key_event = key_injected;
		key_injected = 0U;
	}
	else if ((key_ready != 0U) &&
			 ((KEY1 == 0) || (KEY2 == 0) || (KEY3 == 0) ||
			  (KEY5 == 0) || (KEY6 == 0)))
	{
		key_ready = 0U;
		if (KEY1 == 0) key_event = 1U;
		else if (KEY2 == 0) key_event = 2U;
		else if (KEY3 == 0) key_event = 3U;
		else if (KEY5 == 0) key_event = 5U;
		else if (KEY6 == 0) key_event = 6U;
	}
	else if ((KEY1 == 1) && (KEY2 == 1) && (KEY3 == 1) &&
			 (KEY5 == 1) && (KEY6 == 1))
	{
		key_ready = 1U;
	}

	if (in_subpage == 0U)
	{
		if (key_event == 1U)
		{
			page = (u8)((page + 1U) & 0x03U);
			redraw = 1U;
		}
		else if (key_event == 2U)
		{
			page = (page == 0U) ? 3U : (u8)(page - 1U);
			redraw = 1U;
		}
		else if (key_event == 5U)
		{
			in_subpage = 1U;
			frequency_locked = 1U;
			selected_digit = 2U;
			displayed_frequency = -1.0f;
			OLED_Clear();
			redraw = 1U;
		}

		if (redraw != 0U)
		{
			OLED_Clear();
			OLED_ShowString(1, 0, "1:FREQ");
			OLED_ShowString(1, 1, "2:");
			OLED_ShowString(1, 2, "3:ADC");
			OLED_ShowString(1, 3, "4:");
			OLED_ShowString(0, page, ">");
			redraw = 0U;
		}
		return;
	}

	if (key_event == 6U)
	{
		in_subpage = 0U;
		OLED_Clear();
		redraw = 1U;
		return;
	}

	if (page == 0U)
	{
		if (key_event == 3U)
		{
			frequency_locked = (frequency_locked == 0U) ? 1U : 0U;
			redraw = 1U;
		}
		else if (frequency_locked != 0U)
		{
			/* Locked: KEY1/KEY2 only move the selected frequency digit. */
			if (key_event == 1U)
			{
				selected_digit = (u8)((selected_digit + 1U) % 3U);
				redraw = 1U;
			}
			else if (key_event == 2U)
			{
				selected_digit = (selected_digit == 0U) ? 2U :
								 (u8)(selected_digit - 1U);
				redraw = 1U;
			}
		}
		else if ((key_event == 1U) || (key_event == 2U))
		{
			float step = (selected_digit == 0U) ? 100.0f :
						 (selected_digit == 1U) ? 10.0f : 1.0f;
			float new_frequency = serial_output_frequency_hz;

			if (key_event == 1U) new_frequency += step;
			else new_frequency -= step;
			if (new_frequency > SERIAL_DEBUG_MAX_FREQ_HZ)
				new_frequency = SERIAL_DEBUG_MAX_FREQ_HZ;
			if (new_frequency < SERIAL_DEBUG_MIN_FREQ_HZ)
				new_frequency = SERIAL_DEBUG_MIN_FREQ_HZ;

			/* The 20 kHz ISR reads this value every cycle, even while PWM runs. */
			serial_output_frequency_hz = new_frequency;
			redraw = 1U;
		}

		if ((redraw != 0U) ||
			(displayed_frequency != serial_output_frequency_hz))
		{
			show_frequency(serial_output_frequency_hz,
						   frequency_locked, selected_digit);
			displayed_frequency = serial_output_frequency_hz;
			redraw = 0U;
		}
	}
	else if (page == 2U)
	{
		if (redraw != 0U)
		{
			OLED_Clear();
			show_AD();
			redraw = 0U;
		}
	}
	else if (redraw != 0U)
	{
		OLED_Clear();
		OLED_ShowString(0, 0, "EMPTY PAGE");
		redraw = 0U;
	}
}


