#ifndef __ADC_CONVERT_H__
#define __ADC_CONVERT_H__

#include "main.h"

/*
 * ADC1 固定扫描 (始终全部采样)
 * Rank1 PA6/IN6 : 交流电流 Iac
 * Rank2 PA5/IN5 : 直流输出电压 Vdc
 * Rank3 PA4/IN4 : 单相交流输入电压 Vac
 * Rank4 PC4/IN14: 直流输出电流 Idc
 *
 * Phy = (raw*3.3/4095 - offset - bias) * gain
 */

#define ADC_DMA_CH_COUNT    4U

#define ADC_IA_Pin          GPIO_PIN_6
#define ADC_IA_GPIO_Port    GPIOA
#define ADC_VDC_Pin         GPIO_PIN_5
#define ADC_VDC_GPIO_Port   GPIOA
#define ADC_VAC_Pin         GPIO_PIN_4
#define ADC_VAC_GPIO_Port   GPIOA
#define ADC_IDC_Pin         GPIO_PIN_4
#define ADC_IDC_GPIO_Port   GPIOC

#define ADC_DMA_IDX_IA      0U   /* PA6 */
#define ADC_DMA_IDX_VDC     1U   /* PA5 */
#define ADC_DMA_IDX_VAC     2U   /* PA4 */
#define ADC_DMA_IDX_IDC     3U   /* PC4 */

#define ADC_UOUT_OFFSET_V   1.631f
#define ADC_UOUT_GAIN       -33.552f
#define ADC_IOUT_OFFSET_V   1.65f
#define ADC_IOUT_GAIN       -4.0f
#define ADC_VDC_OFFSET_V    0.09f
#define ADC_VDC_GAIN        16.9f

#define ADC_PFC_VAC_OFFSET_V    1.77088f  /* PA4 zero-input raw mean: 2197.5 */
#define ADC_PFC_VAC_GAIN        52.9433f
#define ADC_PFC_IAC_OFFSET_V       ADC_IOUT_OFFSET_V
/*
 * GL-CT226A theoretical current calibration from the sampling schematic:
 *   CT ratio        = 2000:1
 *   burden R15      = 30 ohm
 *   op-amp gain     = R14/R16 = R19/R17 = 20k/5k = 4
 *   |I/V|           = 2000/(30*4) = 16.6667 A/V
 * The negative sign preserves the verified PA6 polarity for the installed
 * CT/wiring direction; the schematic component values define magnitude only.
 */
#define ADC_PFC_IAC_CT_RATIO       2000.0f
#define ADC_PFC_IAC_BURDEN_OHM      30.0f
#define ADC_PFC_IAC_OPAMP_GAIN     (20.0f / 5.0f)
#define ADC_PFC_IAC_GAIN           (-(ADC_PFC_IAC_CT_RATIO / \
                                      (ADC_PFC_IAC_BURDEN_OHM * ADC_PFC_IAC_OPAMP_GAIN)))
/*
 * HVS025A DC-link voltage channel with eight 67 kohm / 0.25 W resistors
 * connected in parallel at the original R1/R2 positions:
 *   primary resistance = 67 kohm / 8 = 8.375 kohm
 *   burden resistance  = 220 ohm || 220 ohm = 110 ohm
 *   sensor ratio       = 25:10
 *   Vin / Vout         = (8375 / 110) * (10 / 25) = 30.454545
 *   ideal ADC slope    = 4095 / (3.3 * 30.454545) = 40.7463 counts/V
 *
 * Final empirical calibration uses 17 piecewise-linear knots.  The first
 * 13 knots at 5 V intervals were derived from 601 DM3068-referenced points
 * over 0.0...60.0 V in 0.1 V steps.  Four additional DM3068-referenced
 * points extend the measured range through 80.039 V.  This compensates the
 * measured high-end compression that cannot be represented adequately by
 * one global slope.
 * Accuracy above the final 80.039 V knot is extrapolated, not
 * hardware-validated.
 */
#define ADC_PFC_IDC_OFFSET_V     ADC_IOUT_OFFSET_V
#define ADC_PFC_IDC_GAIN         ADC_IOUT_GAIN

#define ADC_PFC_IAC_DMA_IDX     ADC_DMA_IDX_IA
#define ADC_PFC_VAC_DMA_IDX     ADC_DMA_IDX_VAC
#define ADC_PFC_VDC_DMA_IDX     ADC_DMA_IDX_VDC
#define ADC_PFC_IDC_DMA_IDX     ADC_DMA_IDX_IDC

#define PFC_READ_IAC()          read_adc_pfc_iac()
#define PFC_READ_VAC()          read_adc_pfc_vac()
#define PFC_READ_VDC()          read_adc_pfc_vdc()
#define PFC_READ_IDC()          read_adc_pfc_idc()
#define PFC_READ_IL()           PFC_READ_IAC()

float read_adc_pfc_iac(void);
float read_adc_pfc_vac(void);
float read_adc_pfc_vdc(void);
float read_adc_pfc_idc(void);

#endif /* __ADC_CONVERT_H__ */
