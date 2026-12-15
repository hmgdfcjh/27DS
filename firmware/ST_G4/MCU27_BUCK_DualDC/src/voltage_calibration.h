#ifndef VOLTAGE_CALIBRATION_H
#define VOLTAGE_CALIBRATION_H

/*
 * MCU-27 (STM32G474VET6) + SMP-27AD (DC 1:50.9) + External REF2030 (VREF+ = 3.000 V)
 *
 * Differential 12-bit ADC4 with 8x hardware oversampling (OVSS=0) << 1 yields
 * a 16-bit equivalent code [0..65520] centered at 32768 for Vdiff = 0 V,
 * covering Vdiff = -3.000 V .. +3.000 V (span = 6.000 V).
 *
 * Nominal slope = 50.9 * 6.000 V / 65536 = 4659.729 uV/code.
 * Replace slope_uv_per_code / offset_uv after DM3068 bench calibration on MCU-27-01.
 */
#include <stdint.h>

#define CALIBRATION_CODE_CENTER 32768.0f

typedef struct {
    float slope_uv_per_code;
    float offset_uv;
} VoltageCalibration;

/* ADC4 (CN17, PE14+ / PE15-, ADC4_IN1/IN2) -> Input voltage Vin */
static const VoltageCalibration CAL_VIN_ADC4 = { 4659.729004f, 0.0f };

/* ADC8 (CN14, PD10+ / PD11-, ADC4_IN7/IN8) -> Output voltage Vout */
static const VoltageCalibration CAL_VOUT_ADC8 = { 4659.729004f, 0.0f };

static inline int32_t VoltageCal_microvolts(const VoltageCalibration *cal, float avg_code) {
    float uv = (avg_code - CALIBRATION_CODE_CENTER) * cal->slope_uv_per_code + cal->offset_uv;
    return (int32_t)((uv >= 0.0f) ? (uv + 0.5f) : (uv - 0.5f));
}

#endif /* VOLTAGE_CALIBRATION_H */
