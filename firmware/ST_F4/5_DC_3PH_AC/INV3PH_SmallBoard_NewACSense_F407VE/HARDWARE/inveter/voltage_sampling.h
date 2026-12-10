#ifndef __VOLTAGE_SAMPLING_H
#define __VOLTAGE_SAMPLING_H

#include "sys.h"

#define VOLTAGE_ADC_VREF_DEFAULT       3.3000f
/* New ZMPT101B voltage sampling modules with H2 fitted.
 * Measured zero-input midpoints:
 *   PC0 = 1.4990 V, PA1 = 1.5000 V.
 * From the schematic, 10 V primary produces about 0.3 V at the ADC:
 * 10 V -> 1 mA -> 30 ohm -> 30 mV -> effective op-amp gain of 10.
 * Therefore the input-voltage conversion gain is 10 / 0.3 = 33.3333.
 * The startup values are fallbacks; both midpoints are measured again while
 * PWM is stopped to remove ADC-reference and board-to-board offset error.
 */
#define VOLTAGE_OFFSET_DEFAULT_CH1     1.4990f
#define VOLTAGE_OFFSET_DEFAULT_CH2     1.5000f
#define VOLTAGE_GAIN_DEFAULT_CH1      33.3333f
#define VOLTAGE_GAIN_DEFAULT_CH2      33.3333f

void VoltageSampling_Init(void);
void VoltageSampling_SampleISR(u16 raw_ch1, u16 raw_ch2,
                               u8 pwm_running, float output_frequency_hz);
void VoltageSampling_Process(void);
void VoltageSampling_ConvertInstant(u16 raw_ch1, u16 raw_ch2,
                                    float *uv, float *vw);

void VoltageSampling_SetGainCh1(float gain);
void VoltageSampling_SetGainCh2(float gain);
void VoltageSampling_SetAdcVref(float vref);

float VoltageSampling_GetOffsetCh1(void);
float VoltageSampling_GetOffsetCh2(void);
float VoltageSampling_GetGainCh1(void);
float VoltageSampling_GetGainCh2(void);
float VoltageSampling_GetAdcVref(void);
float VoltageSampling_GetRmsUV(void);
float VoltageSampling_GetRmsVW(void);
float VoltageSampling_GetRmsUW(void);
u32 VoltageSampling_GetSequence(void);
u8 VoltageSampling_OffsetsReady(void);
u16 VoltageSampling_GetRawMinCh1(void);
u16 VoltageSampling_GetRawMaxCh1(void);
u16 VoltageSampling_GetRawMinCh2(void);
u16 VoltageSampling_GetRawMaxCh2(void);

#endif
