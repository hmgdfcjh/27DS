#include "control_pfc.h"
#include "dq_pid.h"
#include "pfc_phase_lut.h"
#include <math.h>
#include <string.h>

float pfc_vac = 0.0f;
float pfc_vbus = 0.0f;
float pfc_il = 0.0f;
float pfc_iac_rms = 0.0f;
float pfc_input_power_w = 0.0f;
float pfc_idc = 0.0f;
float pfc_vac_rms = 0.0f;
float pfc_phase = 0.0f;
float pfc_iref = 0.0f;
float pfc_iamp = 0.0f;
float pfc_mod = 0.0f;
float pfc_vdc_ref = PFC_VDC_REF_DEFAULT;
float pfc_soft = 0.0f;
float pfc_u_pr = 0.0f;

typedef struct {
    float kp;
    float kr;
    float wi;
    float wm;
    float x[3];
    float y[3];
    float k1;
    float k2;
    float k3;
    float k4;
    float umax;
    float umin;
    float out;
} PfcPR;

typedef struct {
    float buf[PFC_RMS_COUNT];
    float square_sum;
    float rms;
    uint16_t index;
    uint16_t count;
} PfcRms;

typedef struct {
    float buf[PFC_RMS_COUNT];
    float sum;
    uint16_t index;
    uint16_t count;
} PfcPower;

static DqPIControl s_vdc_pi;
static PfcPR s_ipr;
static PfcRms s_vac_rms;
static PfcRms s_iac_rms;
static PfcPower s_input_power;

static float s_vdc_ref_target = PFC_VDC_REF_DEFAULT;
static float s_vdc_ref_cmd = 0.0f;
static float s_iamp_fixed = PFC_DBG_IAMP_FIXED_A;
static float s_iamp_soft = 0.0f;
static uint32_t s_precharge_cnt = 0U;
static uint8_t s_pwm_armed = 0U;
static uint8_t s_vdc_idle = 0U;
static float s_vdc_control = 0.0f;
static uint8_t s_vdc_control_ready = 0U;

static float clampf(float x, float lo, float hi)
{
    if (x > hi) {
        return hi;
    }
    if (x < lo) {
        return lo;
    }
    return x;
}

static void pr_init(PfcPR *pr, float kp, float kr, float wi, float wm, float umax)
{
    float ts = CTRL_TS;
    float den;

    pr->kp = kp;
    pr->kr = kr;
    pr->wi = wi;
    pr->wm = wm;
    pr->umax = umax;
    pr->umin = -umax;
    pr->out = 0.0f;
    memset(pr->x, 0, sizeof(pr->x));
    memset(pr->y, 0, sizeof(pr->y));

    den = 4.0f + 4.0f * wi * ts + wm * wm * ts * ts;
    pr->k1 = (4.0f * wi * ts) / den;
    pr->k2 = -pr->k1;
    pr->k3 = (2.0f * wm * wm * ts * ts - 8.0f) / den;
    pr->k4 = (4.0f - 4.0f * wi * ts + wm * wm * ts * ts) / den;
}

static void pr_clear(PfcPR *pr)
{
    pr->out = 0.0f;
    memset(pr->x, 0, sizeof(pr->x));
    memset(pr->y, 0, sizeof(pr->y));
}

static float pr_run(PfcPR *pr, float ref, float fbk)
{
    float err = ref - fbk;
    float kp_part = pr->kp * err;

    pr->x[0] = pr->kr * err;
    pr->y[0] = pr->k1 * pr->x[0] + pr->k2 * pr->x[2]
             - pr->k3 * pr->y[1] - pr->k4 * pr->y[2];
    pr->x[2] = pr->x[1];
    pr->x[1] = pr->x[0];
    pr->y[2] = pr->y[1];
    pr->y[1] = pr->y[0];

    pr->out = kp_part + pr->y[0];
    pr->out = clampf(pr->out, pr->umin, pr->umax);
    return pr->out;
}

static void rms_clear(PfcRms *r)
{
    memset(r, 0, sizeof(*r));
}

static float rms_update(PfcRms *r, float x)
{
    float sq = x * x;
    float mean;

    r->square_sum -= r->buf[r->index];
    r->square_sum += sq;
    r->buf[r->index] = sq;
    r->index++;
    if (r->index >= PFC_RMS_COUNT) {
        r->index = 0U;
    }
    if (r->count < PFC_RMS_COUNT) {
        r->count++;
    }

    if (r->count == 0U) {
        r->rms = 0.0f;
        return 0.0f;
    }

    mean = r->square_sum / (float)r->count;
    if (mean < 0.0f) {
        mean = 0.0f;
    }
    r->rms = sqrtf(mean);
    return r->rms;
}

static void power_clear(PfcPower *power)
{
    memset(power, 0, sizeof(*power));
}

static float power_update(PfcPower *power, float instantaneous_power)
{
    power->sum -= power->buf[power->index];
    power->sum += instantaneous_power;
    power->buf[power->index] = instantaneous_power;
    power->index++;
    if (power->index >= PFC_RMS_COUNT) {
        power->index = 0U;
    }
    if (power->count < PFC_RMS_COUNT) {
        power->count++;
    }
    return (power->count > 0U) ? (power->sum / (float)power->count) : 0.0f;
}

static void update_observables(float vac, float il, float vdc)
{
    pfc_vac = vac;
    pfc_il = il;
    pfc_vbus = vdc;
    if (!s_vdc_control_ready) {
        s_vdc_control = vdc;
        s_vdc_control_ready = 1U;
    } else {
        s_vdc_control += PFC_VDC_CTRL_FILTER_ALPHA * (vdc - s_vdc_control);
    }
    pfc_vac_rms = rms_update(&s_vac_rms, vac);
    pfc_iac_rms = rms_update(&s_iac_rms, il);
    pfc_input_power_w = power_update(&s_input_power, vac * il);
    pfc_phase = PfcPhase_Update(vac, pfc_vac_rms);
}

static void apply_bipolar_pwm(float modulation)
{
    float m = clampf(modulation * (float)PFC_PWM_SIGN,
                     -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
    float ccr_delta = m * (float)PWM_AMP;
    uint16_t ccr1 = (uint16_t)((float)PWM_AMP + ccr_delta);
    uint16_t ccr2 = (uint16_t)((float)PWM_AMP - ccr_delta);

    /* pfc_mod 报软件侧调制(未乘 PWM_SIGN), 便于对照 Vac */
    pfc_mod = clampf(modulation, -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
    PFC_PWMA(ccr1);
    PFC_PWMB(ccr2);
    PFC_PWM_ENABLE();
}

static void update_soft_factors(void)
{
#if (PFC_VDC_SOFT_ENABLE)
    if (s_vdc_ref_cmd < s_vdc_ref_target) {
        s_vdc_ref_cmd += PFC_VDC_SOFT_STEP_V;
        if (s_vdc_ref_cmd > s_vdc_ref_target) {
            s_vdc_ref_cmd = s_vdc_ref_target;
        }
    } else {
        s_vdc_ref_cmd = s_vdc_ref_target;
    }
#else
    s_vdc_ref_cmd = s_vdc_ref_target;
#endif

#if (PFC_IAMP_SOFT_ENABLE)
    if (s_iamp_soft < 1.0f) {
        s_iamp_soft += PFC_IAMP_SOFT_STEP;
        if (s_iamp_soft > 1.0f) {
            s_iamp_soft = 1.0f;
        }
    }
#else
    s_iamp_soft = 1.0f;
#endif
    pfc_soft = s_iamp_soft;
    pfc_vdc_ref = s_vdc_ref_cmd;
}

void ControlPfc_PwmStop(void)
{
    PFC_PWMA(PWM_AMP);
    PFC_PWMB(PWM_AMP);
    PFC_PWM_DISABLE();
    s_pwm_armed = 0U;
}

void ControlPfc_Init(void)
{
    ControlPfc_Reset();
}

void ControlPfc_Reset(void)
{
    /* A boost-PFC voltage loop commands input-current amplitude, never reverse power. */
    DqPI_Init(&s_vdc_pi, PFC_VDC_KP, PFC_VDC_KI, PFC_IAMP_MAX_A, 0.0f);
    pr_init(&s_ipr, PFC_PR_KP, PFC_PR_KR, PFC_PR_WI, PFC_PR_WM, PFC_PR_OUT_MAX_V);
    rms_clear(&s_vac_rms);
    rms_clear(&s_iac_rms);
    power_clear(&s_input_power);
    PfcPhase_Reset();

    s_vdc_ref_target = PFC_VDC_REF_DEFAULT;
    s_vdc_ref_cmd = 0.0f;
    s_iamp_fixed = PFC_DBG_IAMP_FIXED_A;
    s_iamp_soft = 0.0f;
    s_precharge_cnt = 0U;
    s_pwm_armed = 0U;
    s_vdc_idle = 0U;
    s_vdc_control = 0.0f;
    s_vdc_control_ready = 0U;

    pfc_vac = 0.0f;
    pfc_vbus = 0.0f;
    pfc_il = 0.0f;
    pfc_iac_rms = 0.0f;
    pfc_input_power_w = 0.0f;
    pfc_idc = 0.0f;
    pfc_vac_rms = 0.0f;
    pfc_phase = 0.0f;
    pfc_iref = 0.0f;
    pfc_iamp = 0.0f;
    pfc_mod = 0.0f;
    pfc_vdc_ref = s_vdc_ref_target;
    pfc_soft = 0.0f;
    pfc_u_pr = 0.0f;

    ControlPfc_PwmStop();
}

void ControlPfc_OnStart(void)
{
    float target = s_vdc_ref_target;
    float iamp_keep = s_iamp_fixed;
    float vdc_control_keep = s_vdc_control;
    uint8_t vdc_control_ready_keep = s_vdc_control_ready;

    ControlPfc_Reset();
    s_vdc_ref_target = target;
    pfc_vdc_ref = target;
    s_iamp_fixed = iamp_keep;
    s_vdc_control = vdc_control_keep;
    s_vdc_control_ready = vdc_control_ready_keep;

#if (PFC_VDC_SOFT_ENABLE)
    s_vdc_ref_cmd = 0.0f;
#else
    s_vdc_ref_cmd = target;
#endif
    s_iamp_soft = 0.0f;
    s_precharge_cnt = 0U;
    s_pwm_armed = 0U;
    s_vdc_idle = 0U;
}

void ControlPfc_SetVdcRef(float vdc_ref)
{
    s_vdc_ref_target = clampf(vdc_ref, PFC_VDC_REF_MIN, PFC_VDC_REF_MAX);
    pfc_vdc_ref = s_vdc_ref_target;
}

float ControlPfc_GetVdcRef(void)
{
    return s_vdc_ref_target;
}

uint8_t ControlPfc_IsPwmArmed(void)
{
    return s_pwm_armed;
}

uint8_t ControlPfc_IsVoltageIdle(void)
{
    return s_vdc_idle;
}

void ControlPfc_OnVdcUp(void)
{
    ControlPfc_SetVdcRef(s_vdc_ref_target + PFC_VDC_KEY_STEP);
}

void ControlPfc_OnVdcDown(void)
{
    ControlPfc_SetVdcRef(s_vdc_ref_target - PFC_VDC_KEY_STEP);
}

void ControlPfc_OnIampUp(void)
{
    s_iamp_fixed = clampf(s_iamp_fixed + PFC_DBG_IAMP_KEY_STEP_A,
                          PFC_DBG_IAMP_MIN_A, PFC_DBG_IAMP_MAX_A);
}

void ControlPfc_OnIampDown(void)
{
    s_iamp_fixed = clampf(s_iamp_fixed - PFC_DBG_IAMP_KEY_STEP_A,
                          PFC_DBG_IAMP_MIN_A, PFC_DBG_IAMP_MAX_A);
}

void ControlPfc_UpdateMeasurement(float vac, float il, float vdc)
{
    vac *= (float)PFC_VAC_SIGN;
    il  *= (float)PFC_IAC_SIGN;
    update_observables(vac, il, vdc);
    pfc_iref = 0.0f;
    pfc_iamp = 0.0f;
    pfc_mod = 0.0f;
    pfc_soft = s_iamp_soft;
    pfc_u_pr = 0.0f;
}

static uint8_t precharge_ready(float vac, float vdc)
{
    float vac_peak;

#if (!PFC_PRECHARGE_ENABLE)
    (void)vac;
    (void)vdc;
    return 1U;
#else
    if (s_precharge_cnt < PFC_PRECHARGE_TICKS) {
        s_precharge_cnt++;
        return 0U;
    }
    if (pfc_vac_rms < PFC_PRECHARGE_MIN_VAC_RMS_V) {
        return 0U;
    }
    vac_peak = 1.41421356f * pfc_vac_rms;
    if (vdc < (PFC_PRECHARGE_MIN_PEAK_RATIO * vac_peak)) {
        return 0U;
    }
    (void)vac;
    return 1U;
#endif
}

void ControlPfc_UpdateDcCurrent(float idc)
{
    /* About 6 Hz cutoff at the 20 kHz control rate: stable OLED/GUI DC reading. */
    pfc_idc += 0.002f * (idc - pfc_idc);
}

void ControlPfc_Execute(float vac, float il, float vdc)
{
    float iamp;
    float u_inv;
    float mod;
    float vdc_safe;
    float vdc_control;
    float initial_m;
    uint8_t resume_from_idle = 0U;

    vac *= (float)PFC_VAC_SIGN;
    il  *= (float)PFC_IAC_SIGN;
    update_observables(vac, il, vdc);
    vdc_control = s_vdc_control_ready ? s_vdc_control : vdc;

    if (!Control_IsPfcEnabled()) {
        ControlPfc_PwmStop();
        return;
    }

    if (!PfcPhase_IsLocked()) {
        pfc_iref = 0.0f;
        pfc_iamp = 0.0f;
        pfc_mod = 0.0f;
        pfc_soft = 0.0f;
        pfc_u_pr = 0.0f;
        if (s_pwm_armed) {
            Control_TripFault(CONTROL_FAULT_PHASE_SYNC);
        } else {
            ControlPfc_PwmStop();
        }
        return;
    }

    if (!s_vdc_idle &&
        (vdc_control >= (s_vdc_ref_target + PFC_VDC_IDLE_ENTER_MARGIN_V)) &&
        (s_vdc_pi.Out <= PFC_VDC_IDLE_MAX_IAMP_A)) {
        s_vdc_idle = 1U;
        /* Keep the voltage-loop bias for a bumpless restart under light load. */
        pr_clear(&s_ipr);
    }

    if (s_vdc_idle) {
        if (vdc_control > (s_vdc_ref_target - PFC_VDC_IDLE_EXIT_MARGIN_V)) {
            ControlPfc_PwmStop();
            pfc_iref = 0.0f;
            pfc_iamp = 0.0f;
            pfc_mod = 0.0f;
            pfc_soft = 0.0f;
            pfc_u_pr = 0.0f;
            pfc_vdc_ref = s_vdc_ref_target;
            return;
        }
        resume_from_idle = 1U;
        s_vdc_idle = 0U;
    }

    if (!s_pwm_armed) {
        if (!precharge_ready(vac, vdc)) {
            ControlPfc_PwmStop();
            pfc_soft = 0.0f;
            return;
        }
        pr_clear(&s_ipr);
        if (!resume_from_idle) {
            DqPI_Clear(&s_vdc_pi);
#if (PFC_VDC_SOFT_ENABLE)
            s_vdc_ref_cmd = clampf(vdc_control, 0.0f, s_vdc_ref_target);
#else
            s_vdc_ref_cmd = s_vdc_ref_target;
#endif
            s_iamp_soft = 0.0f;
        }

        vdc_safe = (vdc_control < 1.0f) ? 1.0f : vdc_control;
        initial_m = clampf(vac / vdc_safe, -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
        apply_bipolar_pwm(initial_m);
        TIM8->EGR = TIM_EGR_UG;
        s_pwm_armed = 1U;
    }

    update_soft_factors();

#if (PFC_LOOP_MODE == PFC_LOOP_OPEN)
    /* 开环: m = (Iamp_fixed/Iamp_max)*OPEN_M*sinφ, 按键调 Iamp_fixed 改深度 */
    (void)il;
    pfc_iamp = s_iamp_fixed * s_iamp_soft;
    pfc_iref = 0.0f;
    pfc_u_pr = 0.0f;
    mod = (s_iamp_fixed / PFC_DBG_IAMP_MAX_A) * PFC_DBG_OPEN_M * pfc_phase * s_iamp_soft;
    apply_bipolar_pwm(mod);
    return;

#elif (PFC_LOOP_MODE == PFC_LOOP_CURRENT)
    /* 只调电流环: 固定 Iamp */
    iamp = s_iamp_fixed * s_iamp_soft;
    pfc_iamp = iamp;
    pfc_iref = iamp * pfc_phase;
    pfc_u_pr = pr_run(&s_ipr, pfc_iref, il);
    u_inv = vac - pfc_u_pr;
    u_inv += (il >= 0.0f) ? (vdc_control * PFC_DEAD_TIME_COMP_RATIO)
                          : -(vdc_control * PFC_DEAD_TIME_COMP_RATIO);
    vdc_safe = (vdc_control < 1.0f) ? 1.0f : vdc_control;
    mod = clampf(u_inv / vdc_safe, -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
    apply_bipolar_pwm(mod);
    return;

#elif (PFC_LOOP_MODE == PFC_LOOP_VOLTAGE)
    /* 只调电压环: VPI→Iamp, 电流开环 m∝Iamp·sin */
    s_vdc_pi.Ref = s_vdc_ref_cmd;
    s_vdc_pi.Fbk = vdc_control;
    DqPI_Run(&s_vdc_pi);
    iamp = s_vdc_pi.Out * s_iamp_soft;
    pfc_iamp = iamp;
    pfc_iref = iamp * pfc_phase;
    pfc_u_pr = 0.0f;
    mod = clampf((iamp / PFC_IAMP_MAX_A) * PFC_DBG_OPEN_M * pfc_phase,
                 -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
    apply_bipolar_pwm(mod);
    return;

#else
    /* 双环 */
    s_vdc_pi.Ref = s_vdc_ref_cmd;
    s_vdc_pi.Fbk = vdc_control;
    DqPI_Run(&s_vdc_pi);
    iamp = s_vdc_pi.Out * s_iamp_soft;
    pfc_iamp = iamp;
    pfc_iref = iamp * pfc_phase;

    pfc_u_pr = pr_run(&s_ipr, pfc_iref, il);
    u_inv = vac - pfc_u_pr;
    /* Dead-time feedforward: compensate voltage error proportional to current sign */
    u_inv += (il >= 0.0f) ? (vdc_control * PFC_DEAD_TIME_COMP_RATIO)
                          : -(vdc_control * PFC_DEAD_TIME_COMP_RATIO);
    vdc_safe = (vdc_control < 1.0f) ? 1.0f : vdc_control;
    mod = clampf(u_inv / vdc_safe, -PFC_MODULATION_LIMIT, PFC_MODULATION_LIMIT);
    apply_bipolar_pwm(mod);
#endif
}

