#include "show.h"
#include "sys.h"
#include "delay.h"
#include "oled.h"
#include "main.h"
#include "usart2.h"
void qidong_view()//启动界面，按下choice按键
{
	OLED_Clear();
	OLED_ShowString(12,0,"press--choice",16);
  OLED_ShowString(40,4,"start!!",16);
}
void canshu_view()//启动界面，按下choice按键
{
	OLED_Clear();
	//交流电压
//	OLED_ShowCHinese(0,0,0);OLED_ShowCHinese(16,0,1);OLED_ShowCHinese(32,0,4);OLED_ShowCHinese(48,0,5);
	OLED_ShowString(0,0,"A C     : 00.00V",16);
	//目标电压
	OLED_ShowCHinese(0,2,2);OLED_ShowCHinese(16,2,3);OLED_ShowCHinese(32,2,4);OLED_ShowCHinese(48,2,5);
	OLED_ShowString(64,2,": 15.00V",16);
	//开关状态
	OLED_ShowCHinese(0,4,6);OLED_ShowCHinese(16,4,7);OLED_ShowCHinese(32,4,8);OLED_ShowCHinese(48,4,9);
	OLED_ShowString(64,4,":       ",16);
	//工作频率
	OLED_ShowCHinese(0,6,10);OLED_ShowCHinese(16,6,11);OLED_ShowCHinese(32,6,12);OLED_ShowCHinese(48,6,13);
	OLED_ShowString(64,6,": 60.0Hz",16);
}


