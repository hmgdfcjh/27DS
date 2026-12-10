#ifndef __CONTROL_PFC_H__
#define __CONTROL_PFC_H__

#include "control.h"
#include "adc_convert.h"
#include "pwm_bridge.h"

/*
 * 单相 PFC: Vdc外环PI + 电流PR + 电网过零同步正弦查表
 * 采样: PFC_READ_IAC/VAC/VDC (Droop 换算)
 * 发波: TIM8 双极性
 *
 * 环路分调 (改 PFC_LOOP_MODE):
 *   PFC_LOOP_DUAL     0  电压+电流双环 (正常)
 *   PFC_LOOP_CURRENT  1  只调电流环: 固定 Iamp, 跑 PR
 *   PFC_LOOP_VOLTAGE  2  只调电压环: VPI→Iamp, 开环调制 m∝Iamp·sin
 *   PFC_LOOP_OPEN     3  开环: m = OPEN_M · sinφ (验相位/发波)
 */

#define PFC_LOOP_DUAL               0
#define PFC_LOOP_CURRENT            1
#define PFC_LOOP_VOLTAGE            2
#define PFC_LOOP_OPEN               3

#ifndef PFC_LOOP_MODE
#define PFC_LOOP_MODE               PFC_LOOP_DUAL
#endif

#define PFC_VDC_REF_DEFAULT         68.0f
#define PFC_VDC_REF_MIN             64.0f
#define PFC_VDC_REF_MAX             72.0f
#define PFC_VDC_KEY_STEP            1.0f

/* No-load burst regulation: stop residual power flow above target. */
#define PFC_VDC_IDLE_ENTER_MARGIN_V 0.3f
#define PFC_VDC_IDLE_EXIT_MARGIN_V  1.0f
#define PFC_VDC_IDLE_MAX_IAMP_A     0.02f
#define PFC_VDC_CTRL_FILTER_ALPHA   0.0015f  /* about 4.8 Hz at 20 kHz */

#define PFC_VDC_KP                  0.05f
#define PFC_VDC_KI                  0.0005f
#define PFC_IAMP_MAX_A              20.0f

/* 电流环单调: 固定电流幅值给定 */
#define PFC_DBG_IAMP_FIXED_A        6.0f
#define PFC_DBG_IAMP_MIN_A          0.2f
#define PFC_DBG_IAMP_MAX_A          PFC_IAMP_MAX_A
#define PFC_DBG_IAMP_KEY_STEP_A     0.2f

/* 开环 / 电压环开环发波调制深度 */
#define PFC_DBG_OPEN_M              0.50f

#define PFC_PR_KP                   5.0f
#define PFC_PR_KR                   8.0f
#define PFC_PR_WI                   (PI)
#define PFC_PR_WM                   (2.0f * PI * UREF_FREQ_HZ)
#define PFC_PR_OUT_MAX_V            100.0f

#define PFC_MODULATION_LIMIT        0.95f
#define PFC_VAC_RMS_FLOOR_V         1.0f

/* Dead-time feedforward compensation ratio.
 * TIM8 DTG=84 → Tdead≈0.62µs at 168 MHz.
 * Ratio = 2 × Tdead × Fpwm = 2 × 0.62µs × 20kHz = 0.0248.
 * At 68 V bus: compensation ≈ 1.69 V per current sign reversal.
 * Cancels dead-time voltage error that creates 3rd/5th/7th harmonics. */
#define PFC_DEAD_TIME_COMP_RATIO    0.025f

/*
 * 极性 (只改 ±1, 勿同时乱改多项)
 *   PFC_PWM_SIGN : 调制→桥臂。PA4 正端接桥臂1、负端接桥臂2时使用 +1。
 *   PFC_IAC_SIGN : 电流采样。Kp 加大后发散/电流反相 → 改成 -1
 *   PFC_VAC_SIGN : 电压采样。一般保持 +1; 与 PWM 同时反等效于硬件反接
 * 判据 (VOFA): Vac 与 mod 应同相; 正常整流时 Iac 与 Vac 大致同相
 */
#ifndef PFC_PWM_SIGN
#define PFC_PWM_SIGN                (1)    /* PA4: bridge leg 1 minus bridge leg 2 */
#endif
#ifndef PFC_IAC_SIGN
#define PFC_IAC_SIGN                (-1)   /* 12 VAC zero-current test: closes the PR feedback sign */
#endif
#ifndef PFC_VAC_SIGN
#define PFC_VAC_SIGN                (1)    /* 一般不动; 与 PWM_SIGN 勿同时改 */
#endif

#ifndef PFC_VDC_SOFT_ENABLE
#define PFC_VDC_SOFT_ENABLE         1
#endif
#define PFC_VDC_SOFT_TIME_S         1.0f
#define PFC_VDC_SOFT_STEP_V         (PFC_VDC_REF_DEFAULT / (PWM_FREQ_HZ * PFC_VDC_SOFT_TIME_S))

#ifndef PFC_IAMP_SOFT_ENABLE
#define PFC_IAMP_SOFT_ENABLE        1
#endif
#define PFC_IAMP_SOFT_TIME_S        0.5f
#define PFC_IAMP_SOFT_STEP          (1.0f / (PWM_FREQ_HZ * PFC_IAMP_SOFT_TIME_S))

#ifndef PFC_PRECHARGE_ENABLE
#define PFC_PRECHARGE_ENABLE        0
#endif
#define PFC_PRECHARGE_WAIT_S        0.1f
#define PFC_PRECHARGE_TICKS         ((uint32_t)(PWM_FREQ_HZ * PFC_PRECHARGE_WAIT_S))
#define PFC_PRECHARGE_MIN_VAC_RMS_V 5.0f
#define PFC_PRECHARGE_MIN_PEAK_RATIO 0.80f

#define PFC_RMS_COUNT               400U

extern float pfc_vac;
extern float pfc_vbus;
extern float pfc_il;
extern float pfc_iac_rms;
extern float pfc_input_power_w;
extern float pfc_idc;
extern float pfc_vac_rms;
extern float pfc_phase;     /* PA4过零/估频同步的纯正弦查表输出 */
extern float pfc_iref;
extern float pfc_iamp;
extern float pfc_mod;       /* 最终调制波 m */
extern float pfc_vdc_ref;
extern float pfc_soft;
extern float pfc_u_pr;

void ControlPfc_Init(void);
void ControlPfc_OnStart(void);
void ControlPfc_Reset(void);
void ControlPfc_PwmStop(void);
void ControlPfc_OnVdcUp(void);
void ControlPfc_OnVdcDown(void);
void ControlPfc_OnIampUp(void);
void ControlPfc_OnIampDown(void);
void ControlPfc_SetVdcRef(float vdc_ref);
float ControlPfc_GetVdcRef(void);
uint8_t ControlPfc_IsPwmArmed(void);
uint8_t ControlPfc_IsVoltageIdle(void);
void ControlPfc_Execute(float vac, float il, float vdc);
void ControlPfc_UpdateMeasurement(float vac, float il, float vdc);
void ControlPfc_UpdateDcCurrent(float idc);
#endif /* __CONTROL_PFC_H__ */
