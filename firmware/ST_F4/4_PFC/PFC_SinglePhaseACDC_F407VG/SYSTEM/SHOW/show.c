#include "show.h"
#include "stm32f4xx.h"
#include "system.h"
#include <math.h>
#include <stdio.h>

#define DISPLAY_SAMPLE_COUNT 5000U

extern u8 start_m;

static float s_ac_square_sum;
static volatile float s_ac_mean_square;
static volatile float s_dc_voltage;
static uint16_t s_sample_count;
static volatile uint8_t s_refresh_pending;

static float display_limit(float value)
{
	if ((value != value) || (value < 0.0f))
	{
		return 0.0f;
	}
	if (value > 999.99f)
	{
		return 999.99f;
	}
	return value;
}

void show(u8 mode)
{
	char line[17];
	const char *state;
	float ac_voltage = display_limit(A_RMS);
	float dc_voltage = display_limit(s_dc_voltage);

	if (mode == 1U)
	{
		if (Protection_GetFault() != 0U)
		{
			state = "FAULT";
		}
		else
		{
			switch (Protection_StartState())
			{
				case PROTECTION_STATE_PWM_RUN:  state = "PWM  "; break;
				case PROTECTION_STATE_RELAY_ON: state = "RELAY"; break;
				default:                        state = "STOP "; break;
			}
		}

		/* Clear GRAM in memory only, do NOT flush to OLED yet */
		{
			u8 i,n;
			for(i=0;i<8;i++) for(n=0;n<128;n++) OLED_GRAM[n][i]=0X00;
		}
		(void)snprintf(line, sizeof(line), "AC IN :%6.2fV", (double)ac_voltage);
		OLED_ShowString(0, 0, (uint8_t *)line, 16, 1);
		(void)snprintf(line, sizeof(line), "DC OUT:%6.2fV", (double)dc_voltage);
		OLED_ShowString(0, 16, (uint8_t *)line, 16, 1);
		(void)snprintf(line, sizeof(line), "STATE :%-5s", state);
		OLED_ShowString(0, 32, (uint8_t *)line, 16, 1);
		(void)snprintf(line, sizeof(line), "FAULT :0x%02X", (unsigned int)Protection_GetFault());
		OLED_ShowString(0, 48, (uint8_t *)line, 16, 1);
	}
	OLED_Refresh_Gram();
}

void show_sample_10khz(void)
{
	float ac_sample = v1;

	if (ac_sample == ac_sample)
	{
		s_ac_square_sum += ac_sample * ac_sample;
	}
	if (++s_sample_count >= DISPLAY_SAMPLE_COUNT)
	{
		s_ac_mean_square = s_ac_square_sum / (float)DISPLAY_SAMPLE_COUNT;
		s_dc_voltage = v3;
		s_ac_square_sum = 0.0f;
		s_sample_count = 0U;
		s_refresh_pending = 1U;
	}
}

void show_process(void)
{
	if (s_refresh_pending != 0U)
	{
		float mean_square;

		s_refresh_pending = 0U;
		mean_square = s_ac_mean_square;
		if ((mean_square != mean_square) || (mean_square < 0.0f))
		{
			mean_square = 0.0f;
		}
		/* Limit the final RMS voltage, not the squared value. */
		A_RMS = display_limit(sqrtf(mean_square));
		show(1U);
	}
}

