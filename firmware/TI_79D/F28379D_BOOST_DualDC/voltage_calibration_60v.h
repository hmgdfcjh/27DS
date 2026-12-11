#ifndef VOLTAGE_CALIBRATION_60V_H
#define VOLTAGE_CALIBRATION_60V_H

#define CAL_03_VERIFIED_MAX_V 60
#define CAL_04_VERIFIED_MAX_V 60

/* Original 0–24 V fits for SMP-27AD-03/J21 and SMP-27AD-04/J3.
 * Verified with DM3068 at 30, 45 and 60 V on 2026-12-11.
 * See voltage_verification_2026-12-11_30-60V.csv for the reference data.
 */
static const VoltageCalibration CAL_03_J21 = {4652.098193f, -14739.734269f};
static const VoltageCalibration CAL_04_J3  = {4642.353294f,   7889.806619f};

#endif /* VOLTAGE_CALIBRATION_60V_H */
