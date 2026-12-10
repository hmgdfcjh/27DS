#ifndef VOLTAGE_CALIBRATION_H
#define VOLTAGE_CALIBRATION_H

#define CALIBRATION_CODE_CENTER 32768.0f

typedef struct
{
    float slope_uv_per_code;
    float offset_uv;
} VoltageCalibration;

/* 2026-12-10, KA6003P source / DM3068 reference, 8 points from 0 to 24 V.
 * V[uV] = slope_uv_per_code * (mean ADC code - 32768) + offset_uv.
 * These coefficients are specific to each board and LaunchPad input pair.
 */
static const VoltageCalibration CAL_03_J21 = {4652.098193f, -14739.734269f};
static const VoltageCalibration CAL_04_J3  = {4642.353294f,   7889.806619f};

#endif /* VOLTAGE_CALIBRATION_H */
