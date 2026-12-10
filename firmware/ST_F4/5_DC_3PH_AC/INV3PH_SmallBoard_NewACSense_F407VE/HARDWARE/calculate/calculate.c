#include "calculate.h"
#include "key.h"

//pid调整pi值函数
void pid_change(pid_typedef *pid, uint16_t x)
{
	uint16_t cal;
	cal = KEY_Scan1(0);
	if(x)
	{
		switch(cal)
		{
			case 1:	pid->kpu += 0.1f;break;
			case 2: pid->kpu -= 0.1f;break;
			case 3: pid->kiu += 0.1f;break;
			case 4: pid->kiu -= 0.1f;break;
		}
	}
	else
	{
		switch(cal)
		{
			case 1:	pid->kpi += 0.5f;break;
			case 2: pid->kpi -= 0.5f;break;
			case 3: pid->kii += 0.5f;break;
			case 4: pid->kii -= 0.5f;break;
		}
	}
	
}


//调整pfc功率因数角函数
void pfc_change(pfc_typedef *pfc)
{
	uint16_t cal;
	static float jiaodu;
	cal = KEY_Scan1(0);
	switch(cal)
	{
		case 1:	jiaodu += 10.0f;break;
		case 2: jiaodu -= 10.0f;break;
	}
	pfc->theta_adj = jiaodu * 0.01745f;
}
