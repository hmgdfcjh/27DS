#ifndef __CONTROL_H__
#define __CONTROL_H__

#include "main.h"
#include <math.h>

#ifndef PI
#define PI 3.141592653589793f
#endif

#define UREF_FREQ_HZ        50.0f
#define PWM_FREQ_HZ         20000.0f
#define CTRL_TS             (1.0f / PWM_FREQ_HZ)

#define KEY_DEBOUNCE_MIN_SAMPLES   40u
#define KEY_DEBOUNCE_MAX_SAMPLES   40000u

/* Instantaneous AC-current software trip — two-tier.
 * Tier 1 (soft, sliding window): |IAC| >= 5A occupies >= 50% of 20 ms window.
 * Tier 2 (hard, consecutive):    |IAC| >= 15A sustained 4 samples (200us). */
#define PFC_OCP_PEAK_A              5.0f
#define PFC_OCP_HARD_A              15.0f
#define PFC_OCP_WINDOW_SAMPLES      400u   /* 20 ms at 20 kHz */
#define PFC_OCP_WINDOW_TRIP_COUNT   200u   /* 50 % of window = 10 ms equivalent */
#define PFC_OCP_HARD_SAMPLES        4u     /* 200 us consecutive fast trip */

/* DC bus over-voltage protection — two-tier.
 * Tier 1 (soft, sliding window): VDC >= 80V occupies >= 50% of 20 ms window.
 * Tier 2 (hard, consecutive):    VDC >= 90V sustained 4 samples (200us). */
#define PFC_OVP_TRIP_V              80.0f
#define PFC_OVP_HARD_V              90.0f
#define PFC_OVP_WINDOW_SAMPLES      400u   /* 20 ms at 20 kHz */
#define PFC_OVP_WINDOW_TRIP_COUNT   200u   /* 50 % of window = 10 ms equivalent */
#define PFC_OVP_HARD_SAMPLES        4u     /* 200 us consecutive fast trip */

#define CONTROL_FAULT_NONE           0x00u
#define CONTROL_FAULT_OCP            0x01u
#define CONTROL_FAULT_PHASE_SYNC     0x02u
#define CONTROL_FAULT_OVP            0x03u

void Control_Init(void);
void Control_UpdateKeys(void);

uint8_t Control_IsEnabled(void);
uint8_t Control_IsPfcEnabled(void);
uint8_t Control_IsFault(void);
uint8_t Control_GetFaultCode(void);
uint8_t Control_StartPfc(void);
void Control_StopPfc(void);
void Control_ClearFault(void);
void Control_TripFault(uint8_t fault_code);
void Control_CheckOverCurrentAbs(float i_abs);
void Control_CheckOverVoltage(float vdc);
void Control_PwmStop(void);
void Control_PfcPwmStop(void);

#endif /* __CONTROL_H__ */
