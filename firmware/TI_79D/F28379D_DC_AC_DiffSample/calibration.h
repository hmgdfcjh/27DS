/*
 * calibration.h
 * LAUNCHXL-F28379D (10 MHz XTAL -> 200 MHz SYSCLK)
 * 27电赛 交直流双采样板 (DC: ADCD 16-bit Diff, AC: ADCA+ADCB 16-bit Diff) 校准参数
 *
 * 原理图参数 (采样V1.0):
 *   - 电压隔离芯片: U3 = AMC1311DWVR (Gain = 1.0, Vcm = 1.44 V, 单极性 0~+2.0V 线性, 负向约 -429mV 削顶)
 *     - 直流分压比: (49.9k + 49.9k + 2k) / 2k = 50.9 : 1  (量程 0~101.8 V)
 *     - 交流分压比: (140k + 140k + 2k) / 2k   = 141.0 : 1 (采用正半周有效值算法, 免疫负削顶, 线性至 200 Vrms)
 *   - 电流隔离芯片: U5 = AMC1301DWVR (Gain = 8.2, Vcm = 1.44 V, 采样电阻 R10 = 25 mOhm)
 *     - 电流灵敏度: 8.2 * 0.025 = 0.205 V_diff / A (DC 0~10A, AC 0~5A)
 *   - 输出滤波: 1kOhm + 1kOhm + 10nF
 */

#ifndef CALIBRATION_H_
#define CALIBRATION_H_

#define CAL_DC_IS_CALIBRATED    1U
#define CAL_AC_IS_CALIBRATED    1U

/* LAUNCHXL-F28379D 板载基准 REF5030 = 3.000V (16-bit 差分满量程 +-3.000V) */
#define ADC_VREFHI_V            3.0000f
#define ADC_DIFF_LSB_V          ((2.0f * ADC_VREFHI_V) / 65536.0f) /* 91.552734375 uV/LSB */

/* ---------------- 采样板 1: 直流通道 (ADCD, J21 Pin1/3 & Pin5/7) ---------------- */
/* DC 电压: KA6003P 0~48V 18点最小二乘拟合 (R^2 = 0.99999988, 实测分压比 50.8978, RMSE = 5.31 mV) */
#define CAL_DC_V_ZERO_CODE      32776.7700f
#define CAL_DC_V_SLOPE          4.65983567e-3f       /* V / LSB */
#define CAL_DC_V_OFFSET         0.007634f            /* V */

/* DC 电流: 已完成 0A 零点标定, 斜率按原理图理论值 (AMC1301 G=8.2 * 25mOhm = 0.205 V/A) */
#define CAL_DC_I_ZERO_CODE      32777.1633f
#define CAL_DC_I_SLOPE          (ADC_DIFF_LSB_V / 0.205f) /* 4.465987e-4 A/LSB */
#define CAL_DC_I_OFFSET         0.0000f

/* ---------------- 采样板 2: 交流通道 (ADCA J3 Pin9/6, ADCB J3 Pin8/5) ---------------- */
/* AC 电压: 0~60 Vrms 10点最小二乘拟合 (正半周有效值模式, R^2 = 0.999874, RMSE = 0.21 V)
 *   - 实测 0V 零点偏移 = +0.810 mV -> 零点码值 32776.85
 *   - 有效拟合分压比 = 138.7575 V_rms / V_pos_rms (相对理论 141.0 的修正系数 0.984096)
 */
#define CAL_AC_V_DIV_RATIO      141.0000f            /* 原理图理论分压比 */
#define CAL_AC_V_SLOPE          (ADC_DIFF_LSB_V * CAL_AC_V_DIV_RATIO) /* V / LSB */
#define CAL_AC_V_GAIN_CORR      0.984096f            /* 10点最小二乘增益修正系数 (138.7575 / 141.0) */
#define CAL_AC_V_ZERO_CODE      32776.8500f          /* 0V 实测零点码值 (+0.810 mV 偏移已扣除) */
#define CAL_AC_V_OFFSET         (-0.0300f)           /* 扣除零点后残余截距修正 (V) */
#define CAL_AC_V_HALF_WAVE_MODE 1U                   /* 1=正半周RMS(免疫 AMC1311 -429mV 负削顶, 线性至 200Vrms) */

/* AC 电流: 按原理图理论值 (AMC1301 G=8.2 * 25mOhm = 0.205 V/A) */
#define CAL_AC_I_SLOPE          (ADC_DIFF_LSB_V / 0.205f) /* A / LSB */
#define CAL_AC_I_GAIN_CORR      1.000000f
#define CAL_AC_I_ZERO_CODE      32768.0000f

#endif /* CALIBRATION_H_ */
