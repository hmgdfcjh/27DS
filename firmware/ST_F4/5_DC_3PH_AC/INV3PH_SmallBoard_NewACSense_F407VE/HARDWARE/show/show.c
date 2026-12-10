#include "show.h"


/**
  * 主界面
  * 
  */
void show_memu(void)
{
	OLED_ShowString(1, 0, "1:U_ki");
	OLED_ShowString(1, 1, "2:I_ki");
	OLED_ShowString(1, 2, "3:AD_Sampling");
	OLED_ShowString(1, 3, "4:pfc");
}



/**
  * 模拟值转换界面
  * 函数的形参可根据需要改变，可在oled函数里显示
 * 当前只启用两块新的交流电压采样模块。
  */
void show_AD(void)
{
	OLED_ShowString(0,0,"VOLTAGE ADC     ");
	OLED_ShowString(0,1,"PC0 BASE:1.4990");
	OLED_ShowString(0,2,"PA1 BASE:1.5000");
	OLED_ShowString(0,3,"CURRENT:OFF    ");
}

void show_udc(pfc_typedef *pfc)
{
		OLED_Float(6,0,pfc->vdc,6);
		OLED_Float(6,1,pfc->il,6);
		OLED_Float(6,2,(float)pfc->pf*0.01f,6);
		OLED_Float(6,3,pfc->vac0,6);
}

void pf_adjust(pfc_typedef *pfc)
{
	uint16_t cal;
	cal = KEY_Scan1(0);
	switch(cal)
	{
		case 1:	pfc->pf += 1;break;
		case 2: pfc->pf -= 1;break;
	}
}

void show2(inveter_typedef *invt)
{
//		OLED_Float(6,0,pfc->vdc,6);
//		OLED_Float(6,1,pfc->il,6);
//		OLED_Float(6,2,(float)pfc->pf*0.01f,6);
		OLED_Float(6,0,invt->vref*0.7071068f,6);
}
void vref_adjust(inveter_typedef *invt)
{
	uint16_t cal;
	cal = KEY_Scan1(0);
	switch(cal)
	{
		case 1:	invt->vref += 1.0f;break;
		case 2: invt->vref -= 1.0f;break;
	}
}

void show_frequency(float frequency_hz, u8 locked, u8 selected_digit)
{
	u32 frequency_integer = (u32)(frequency_hz + 0.5f);

	OLED_ShowString(0, 0, "FREQ:");
	OLED_ShowNum(0, 5, frequency_integer, 3);
	OLED_ShowString(8, 0, "Hz   ");

	/* Lock state is displayed directly below the frequency. */
	OLED_ShowString(0, 1, "LOCK:");
	OLED_ShowChar(5, 1, (locked != 0U) ? '1' : '0');
	OLED_ShowString(6, 1, "         ");

	OLED_ShowString(0, 2, "DIGIT:");
	OLED_ShowString(7, 2, "   ");
	if (selected_digit > 2U) selected_digit = 2U;
	OLED_ShowChar((u8)(7U + selected_digit), 2, '^');

	OLED_ShowString(0, 3,
		(locked != 0U) ? "K3:UNLOCK      " : "K3:LOCK K1+ K2-");
}
