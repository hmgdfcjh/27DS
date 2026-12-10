#include "control.h"
#include "control_pfc.h"
#include "adc_calib.h"
#include "debug_capture.h"
#include <string.h>

static uint8_t pfc_enabled = 0U;
static uint8_t control_fault_code = CONTROL_FAULT_NONE;

/* Tier-1 sliding-window state for OCP: 1 byte per sample flag, 20 ms window. */
static uint8_t ocp_window[PFC_OCP_WINDOW_SAMPLES];
static uint16_t ocp_window_sum = 0U;
static uint16_t ocp_window_idx = 0U;
/* Tier-2 consecutive fast trip counter for OCP. */
static uint16_t ocp_hard_cnt = 0U;

/* Tier-1 sliding-window state for OVP: 1 byte per sample flag, 20 ms window. */
static uint8_t ovp_window[PFC_OVP_WINDOW_SAMPLES];
static uint16_t ovp_window_sum = 0U;
static uint16_t ovp_window_idx = 0U;
/* Tier-2 consecutive fast trip counter for OVP. */
static uint16_t ovp_hard_cnt = 0U;

static uint16_t key1_cnt = 0U;
static uint8_t key1_was_pressed = 0U;
static uint16_t key3_cnt = 0U;
static uint8_t key3_was_pressed = 0U;
static uint16_t key4_cnt = 0U;
static uint8_t key4_was_pressed = 0U;

static uint8_t key_is_pressed(GPIO_TypeDef *port, uint16_t pin)
{
    return (HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_RESET) ? 1U : 0U;
}

static void key_on_release(uint8_t pressed, uint16_t *press_cnt, uint8_t *was_pressed,
                           void (*on_trigger)(void))
{
    if (pressed) {
        if (*press_cnt < 0xFFFFU) {
            (*press_cnt)++;
        }
    } else if (*was_pressed) {
        if (*press_cnt >= KEY_DEBOUNCE_MIN_SAMPLES &&
            *press_cnt <= KEY_DEBOUNCE_MAX_SAMPLES) {
            on_trigger();
        }
        *press_cnt = 0U;
    } else {
        *press_cnt = 0U;
    }
    *was_pressed = pressed;
}

/* KEY1/PD1: toggle PFC PWM on/off; it never clears a latched fault. */
static void on_pfc_start(void)
{
    if (pfc_enabled) {
        Control_StopPfc();
        return;
    }
    (void)Control_StartPfc();
}

/* KEY3/PD4: software reset. */
static void on_software_reset(void)
{
    Control_PwmStop();
    NVIC_SystemReset();
}

void Control_Init(void)
{
    pfc_enabled = 0U;
    control_fault_code = CONTROL_FAULT_NONE;
    ocp_window_sum = 0U;
    ocp_window_idx = 0U;
    ocp_hard_cnt = 0U;
    ovp_window_sum = 0U;
    ovp_window_idx = 0U;
    ovp_hard_cnt = 0U;
    memset(ocp_window, 0, sizeof(ocp_window));
    memset(ovp_window, 0, sizeof(ovp_window));

    key1_cnt = 0U;
    key1_was_pressed = 0U;
    key3_cnt = 0U;
    key3_was_pressed = 0U;
    key4_cnt = 0U;
    key4_was_pressed = 0U;

    AdcCalib_Init();
    ControlPfc_Init();
    Control_PwmStop();
}

void Control_UpdateKeys(void)
{
    key_on_release(key_is_pressed(KEY1_GPIO_Port, KEY1_Pin),
                   &key1_cnt, &key1_was_pressed, on_pfc_start);

    /* KEY2/PD0 is intentionally not assigned an action. */

    key_on_release(key_is_pressed(KEY3_GPIO_Port, KEY3_Pin),
                   &key3_cnt, &key3_was_pressed, on_software_reset);

    key_on_release(key_is_pressed(KEY4_GPIO_Port, KEY4_Pin),
                   &key4_cnt, &key4_was_pressed, Control_ClearFault);
}

uint8_t Control_IsEnabled(void)
{
    return pfc_enabled;
}

uint8_t Control_IsPfcEnabled(void)
{
    return pfc_enabled;
}

uint8_t Control_IsFault(void)
{
    return (control_fault_code != CONTROL_FAULT_NONE) ? 1U : 0U;
}

uint8_t Control_GetFaultCode(void)
{
    return control_fault_code;
}

uint8_t Control_StartPfc(void)
{
    if (control_fault_code != CONTROL_FAULT_NONE) {
        return 0U;
    }
    if (pfc_enabled) {
        return 1U;
    }

    DebugCapture_Arm();
    pfc_enabled = 1U;
    ControlPfc_OnStart();
    return 1U;
}

void Control_StopPfc(void)
{
    DebugCapture_FreezeISR(CONTROL_FAULT_NONE);
    pfc_enabled = 0U;
    Control_PwmStop();
}

void Control_ClearFault(void)
{
    pfc_enabled = 0U;
    control_fault_code = CONTROL_FAULT_NONE;
    ocp_window_sum = 0U;
    ocp_window_idx = 0U;
    ocp_hard_cnt = 0U;
    ovp_window_sum = 0U;
    ovp_window_idx = 0U;
    ovp_hard_cnt = 0U;
    memset(ocp_window, 0, sizeof(ocp_window));
    memset(ovp_window, 0, sizeof(ovp_window));
    Control_PwmStop();
}

void Control_TripFault(uint8_t fault_code)
{
    if (fault_code == CONTROL_FAULT_NONE) {
        return;
    }
    pfc_enabled = 0U;
    control_fault_code = fault_code;
    ocp_window_sum = 0U;
    ocp_window_idx = 0U;
    ocp_hard_cnt = 0U;
    ovp_window_sum = 0U;
    ovp_window_idx = 0U;
    ovp_hard_cnt = 0U;
    memset(ocp_window, 0, sizeof(ocp_window));
    memset(ovp_window, 0, sizeof(ovp_window));
    DebugCapture_FreezeISR(fault_code);
    Control_PwmStop();
}

void Control_CheckOverCurrentAbs(float i_abs)
{
    float peak = (i_abs >= 0.0f) ? i_abs : -i_abs;
    uint8_t new_flag = (peak >= PFC_OCP_PEAK_A) ? 1U : 0U;

    /* Tier 1: sliding-window occupancy (20 ms window, trip at 50 %) */
    ocp_window_sum = (uint16_t)(ocp_window_sum - ocp_window[ocp_window_idx] + new_flag);
    ocp_window[ocp_window_idx] = new_flag;
    ocp_window_idx = (uint16_t)((ocp_window_idx + 1U) % PFC_OCP_WINDOW_SAMPLES);
    if (ocp_window_sum >= PFC_OCP_WINDOW_TRIP_COUNT) {
        Control_TripFault(CONTROL_FAULT_OCP);
        return;
    }

    /* Tier 2: consecutive fast trip at hard short-circuit threshold */
    if (peak >= PFC_OCP_HARD_A) {
        if (ocp_hard_cnt < 0xFFFFU) {
            ocp_hard_cnt++;
        }
    } else {
        ocp_hard_cnt = 0U;
    }
    if (ocp_hard_cnt >= PFC_OCP_HARD_SAMPLES) {
        Control_TripFault(CONTROL_FAULT_OCP);
    }
}

void Control_CheckOverVoltage(float vdc)
{
    uint8_t new_flag;

    if (!pfc_enabled) {
        ovp_window_sum = 0U;
        ovp_window_idx = 0U;
        ovp_hard_cnt = 0U;
        /* Lazy clear: avoid memset every 50 us when PFC is off. */
        if (ovp_window[0] != 0U) {
            memset(ovp_window, 0, sizeof(ovp_window));
        }
        return;
    }

    new_flag = (vdc >= PFC_OVP_TRIP_V) ? 1U : 0U;

    /* Tier 1: sliding-window occupancy (20 ms window, trip at 50 %) */
    ovp_window_sum = (uint16_t)(ovp_window_sum - ovp_window[ovp_window_idx] + new_flag);
    ovp_window[ovp_window_idx] = new_flag;
    ovp_window_idx = (uint16_t)((ovp_window_idx + 1U) % PFC_OVP_WINDOW_SAMPLES);
    if (ovp_window_sum >= PFC_OVP_WINDOW_TRIP_COUNT) {
        Control_TripFault(CONTROL_FAULT_OVP);
        return;
    }

    /* Tier 2: consecutive fast trip near MOSFET rating */
    if (vdc >= PFC_OVP_HARD_V) {
        if (ovp_hard_cnt < 0xFFFFU) {
            ovp_hard_cnt++;
        }
    } else {
        ovp_hard_cnt = 0U;
    }
    if (ovp_hard_cnt >= PFC_OVP_HARD_SAMPLES) {
        Control_TripFault(CONTROL_FAULT_OVP);
    }
}

void Control_PfcPwmStop(void)
{
    ControlPfc_PwmStop();
}

void Control_PwmStop(void)
{
    Control_PfcPwmStop();
}
