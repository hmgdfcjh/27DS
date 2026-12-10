#ifndef __ADC_H
#define __ADC_H	
#include "system.h"

#define ADC_NUM 4

#define ADC_FULL_SCALE_COUNTS          4095U
#define ADC_REFERENCE_VOLTAGE          3.3f
#define ADC_RAW_12BIT(value)           ((uint16_t)((value) & 0x0FFFU))

/*
 * PA0 / AC_U calibration for the external AC voltage sampling board:
 *   AC input = (AC_U - zero voltage) * ((R7 || R8) / (4 * R9))
 * With R7 = R8 = 39 kohm and R9 = 150 ohm, the ideal scale is 32.5 V/V.
 * The measured zero-input output voltage is 1.550 V.
 * Gain calibration: 36.63 Vrms indicated at 36.15 Vrms reference input
 * after correcting the RMS squared-value clamp.
 */
#define AC_VOLTAGE_ZERO_VOLTS          1.550f
#define AC_VOLTAGE_SCALE_V_PER_V       35.243f

/*
 * PA2 / DC_U calibration for the external DC voltage sampling board.
 *
 * Calibration source: KA6003P, 0..60 V in 1 V steps, 2026-07-26.
 * The sensor response is monotonic but measurably nonlinear, so a single
 * offset/gain conversion is insufficient.  Normalize the 12-bit ADC count as
 *
 *     z = (raw - 1600) / 1600
 *
 * and evaluate V = C0 + C1*z + ... + C6*z^6.
 * The final fit combines the 61-point sweep and two independent 7-point
 * verification sweeps.  Across all 75 points its maximum residual was
 * 0.180 V and its RMS residual was 0.052 V.  The sixth-order polynomial
 * remains strictly monotonic over the complete 12-bit ADC input range.
 */
#define DC_VOLTAGE_ADC_CENTER_COUNTS    1600.0f
#define DC_VOLTAGE_ADC_SCALE_COUNTS     1600.0f
#define DC_VOLTAGE_POLY_C0              24.1616825f
#define DC_VOLTAGE_POLY_C1              24.6667878f
#define DC_VOLTAGE_POLY_C2              1.7047616f
#define DC_VOLTAGE_POLY_C3              2.9087331f
#define DC_VOLTAGE_POLY_C4              3.6971543f
#define DC_VOLTAGE_POLY_C5              3.8658548f
#define DC_VOLTAGE_POLY_C6              1.7327207f

 							  



extern uint16_t ADCValue[ADC_NUM];
extern float v1,v2,v3,v4;


static void ADC_DMA_Config(void);
void ADC_Config(void);
	

#endif 
