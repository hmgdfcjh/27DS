#ifndef VOLTAGE_CALIBRATION_H
#define VOLTAGE_CALIBRATION_H

/*
 * MCU-27 (STM32G474VET6) + SMP-27AD (DC 1:50.9 V, 25 mOhm x 8.2 = 0.205 V/A I)
 * + External REF2030 (VREF+ = 3.000 V)
 *
 * Differential 12-bit ADC4 with 4x hardware oversampling (OVSS=0) << 2 yields
 * a 16-bit equivalent code [0..65520] centered at 32768 for Vdiff = 0 V,
 * covering Vdiff = -3.000 V .. +3.000 V (span = 6.000 V).
 *
 * Nominal voltage slope = 50.9 * 6.000 V / 65536 = 4659.729 uV/code.
 * Nominal current slope = (6.000 V / 65536) / 0.205 V/A = 446.5987 uA/code.
 * Replace slope / offset after bench calibration on MCU-27-01.
 */
#include <stdint.h>

#define CALIBRATION_CODE_CENTER 32768.0f

typedef struct {
    float slope_uv_per_code;
    float offset_uv;
} VoltageCalibration;

typedef struct {
    float slope_ua_per_code;
    float offset_ua;
} CurrentCalibration;

/*
 * 2026-12-15 21:21 deterministic zero-point bench calibration on MCU-27-01
 * (locked ADC4->CALFACT_D = 0x3F to eliminate +/-1..2 LSB boot-to-boot ADCAL drift;
 *  15,000 samples @ 0 V / 0 A):
 *   ADC4  (Vin)  : mean = 32745.781 -> offset_uv = +103534.5 uV
 *   ADC10 (Iin)  : mean = 32733.435 -> offset_ua =  +15436.7 uA
 *   ADC8  (Vout) : mean = 32745.490 -> offset_uv = +104890.5 uV
 *   ADC9  (Iout) : mean = 32735.252 -> offset_ua =  +14625.2 uA
 */
#define CAL_ADC4_CALFACT_D 0x3FUL

/* ADC4 (CN17, PE14+ / PE15-, ADC4_IN1/IN2) -> Input voltage Vin */
static const VoltageCalibration CAL_VIN_ADC4 = { 4659.729004f, 103534.5f };

/* ADC8 (CN14, PD10+ / PD11-, ADC4_IN7/IN8) -> Output voltage Vout */
static const VoltageCalibration CAL_VOUT_ADC8 = { 4659.729004f, 104890.5f };

/* ADC10 (CN22, PD14+ / PD8-, ADC4_IN11/IN12) -> Input current Iin */
static const CurrentCalibration CAL_IIN_ADC10 = { 446.598709f, 15436.7f };

/* ADC9 (CN18, PD12+ / PD13-, ADC4_IN9/IN10) -> Output current Iout */
static const CurrentCalibration CAL_IOUT_ADC9 = { 446.598709f, 14625.2f };

#define CAL_IOUT_ZERO_CODE 32735L

static inline int32_t VoltageCal_microvolts(const VoltageCalibration *cal, float avg_code) {
    float uv = (avg_code - CALIBRATION_CODE_CENTER) * cal->slope_uv_per_code + cal->offset_uv;
    return (int32_t)((uv >= 0.0f) ? (uv + 0.5f) : (uv - 0.5f));
}

static inline int32_t CurrentCal_microamps(const CurrentCalibration *cal, float avg_code) {
    float ua = (avg_code - CALIBRATION_CODE_CENTER) * cal->slope_ua_per_code + cal->offset_ua;
    return (int32_t)((ua >= 0.0f) ? (ua + 0.5f) : (ua - 0.5f));
}

#endif /* VOLTAGE_CALIBRATION_H */
