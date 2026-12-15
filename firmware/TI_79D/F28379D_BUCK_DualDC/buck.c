#include "buck.h"

#include "device.h"
#include "driverlib.h"
#include "voltage_calibration.h"

#define DIS_PIN 24U
#define PWM_HZ 100000UL
#define PWM_CLOCK_HZ (DEVICE_SYSCLK_FREQ / 2UL)
#define PWM_PERIOD (PWM_CLOCK_HZ / (2UL * PWM_HZ))
#define DEAD_BAND_NS 500UL
#define DEAD_BAND_COUNTS (PWM_CLOCK_HZ / 1000000UL * DEAD_BAND_NS / 1000UL)
#define SLEW_DIVIDER (BUCK_SAMPLE_HZ / 1000UL)
#define SLEW_STEP 5U
#define IOUT_TRIP_SAMPLES 3U

#if defined(BUCK_60V_BENCH)
#define VIN_MAX_UV 63000000.0f
#if defined(BUCK_VOLTAGE_LOOP)
#define VOUT_MAX_V 48
#define CAL_04_REQUIRED_MAX_V VOUT_MAX_V
#else
#define VOUT_MAX_V 34
#define CAL_04_REQUIRED_MAX_V 30
#endif
#if CAL_03_VERIFIED_MAX_V < 60 || CAL_04_VERIFIED_MAX_V < CAL_04_REQUIRED_MAX_V
#error "Verify the 03 and 04 calibrations through the required ranges for this 60 V bench profile."
#endif
#else
#define VIN_MAX_UV 24000000.0f
#define VOUT_MAX_V 18
#endif

/* ADC delta = abs(amps) * 0.025 ohm * 8.2 * 65536 / 6.0 V. */
#if defined(BUCK_VOLTAGE_LOOP)
#define IOUT_TRIP_CODE_DELTA 11195L  /* 5 A, rounded down */
#define IOUT_PEAK_CODE_DELTA 15674L  /* 7 A, rounded down */
#elif defined(BUCK_60V_BENCH)
#define IOUT_TRIP_CODE_DELTA 426L  /* about 190 mA */
#else
#define IOUT_TRIP_CODE_DELTA 337L  /* about 150 mA */
#endif

#define FAULT_ADC    1U
#define FAULT_VIN    2U
#define FAULT_VOUT   4U
#define FAULT_IOUT   8U
#define FAULT_LINK  16U
#define FAULT_SERIAL 32U

static volatile BuckStatus status;
static volatile bool window_ready;
#if !defined(BUCK_PWM_ONLY)
static volatile uint16_t latest_fault = FAULT_ADC;
static volatile bool iout_high;
static volatile bool vout_prebiased;
#endif
static volatile uint16_t heartbeat_ticks;
static volatile uint16_t slew_ticks;
#if !defined(BUCK_PWM_ONLY)
static volatile uint16_t iout_ticks;
static uint16_t vin_min_code;
static uint16_t vin_max_code;
static uint16_t vout_max_code;
static uint16_t vout_start_max_code;
#endif

#if defined(BUCK_VOLTAGE_LOOP)
#define FAULT_HEADROOM 64U
#define FAULT_TRACKING 128U
#define FAULT_IOUT_PEAK 256U
#define FAULT_DUTY_LIMIT 512U
#define REF_STEP_MV 50U
#define FEEDBACK_ALPHA 0.10f
#define VOLTAGE_KP 0.025f
#define VOLTAGE_KI_STEP 0.003f  /* voltage-loop update interval is 1 ms */
#define REQUEST_RATIO_MAX 0.752f  /* Allow 45 V with small input variation around 60 V. */
#define RUN_RATIO_MAX 0.78f
#define TRACKING_TIMEOUT_MS 200U

static volatile uint16_t latest_vin_code;
static volatile uint16_t latest_vout_code;
static uint32_t vin_sum;
static uint32_t vout_sum;
static float vin_filtered;
static float vout_filtered;
static float voltage_integral;
static uint16_t tracking_ms;

static float code_to_volts(float code, const VoltageCalibration *calibration)
{
    return ((code - CALIBRATION_CODE_CENTER) * calibration->slope_uv_per_code +
            calibration->offset_uv) * 0.000001f;
}
#endif

#if !defined(BUCK_PWM_ONLY)
static uint16_t voltage_to_code(float uv, const VoltageCalibration *calibration)
{
    return (uint16_t)(CALIBRATION_CODE_CENTER + (uv - calibration->offset_uv) /
                      calibration->slope_uv_per_code + 0.5f);
}
#endif

static void set_duty(uint16_t duty)
{
    uint16_t compare = (uint16_t)((PWM_PERIOD * duty + 500UL) / 1000UL);
    EPWM_setCounterCompareValue(EPWM1_BASE, EPWM_COUNTER_COMPARE_A, compare);
    status.applied_permille = duty;
}

static void disable_with_fault(uint16_t faults)
{
    GPIO_writePin(DIS_PIN, 1U);
    EPWM_forceTripZoneEvent(EPWM1_BASE, EPWM_TZ_FORCE_EVENT_OST);
    status.running = false;
    status.target_permille = 0U;
    status.applied_permille = 0U;
    status.faults |= faults;
#if defined(BUCK_VOLTAGE_LOOP)
    status.closed_loop = false;
    status.target_decivolts = 0U;
    status.reference_mv = 0U;
#endif
}

void Buck_init(void)
{
    GPIO_setMasterCore(DIS_PIN, GPIO_CORE_CPU1);
    GPIO_setPinConfig(GPIO_24_GPIO24);
    GPIO_setPadConfig(DIS_PIN, GPIO_PIN_TYPE_STD);
    GPIO_writePin(DIS_PIN, 1U);
    GPIO_setDirectionMode(DIS_PIN, GPIO_DIR_MODE_OUT);

    SysCtl_disablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);
    SysCtl_setEPWMClockDivider(SYSCTL_EPWMCLK_DIV_2);
    EPWM_setTripZoneAction(EPWM1_BASE, EPWM_TZ_ACTION_EVENT_TZA, EPWM_TZ_ACTION_LOW);
    EPWM_setTripZoneAction(EPWM1_BASE, EPWM_TZ_ACTION_EVENT_TZB, EPWM_TZ_ACTION_LOW);
    disable_with_fault(0U);

    EPWM_setClockPrescaler(EPWM1_BASE, EPWM_CLOCK_DIVIDER_1, EPWM_HSCLOCK_DIVIDER_1);
    EPWM_setTimeBasePeriod(EPWM1_BASE, (uint16_t)PWM_PERIOD);
    EPWM_setTimeBaseCounter(EPWM1_BASE, 0U);
    EPWM_setTimeBaseCounterMode(EPWM1_BASE, EPWM_COUNTER_MODE_UP_DOWN);
    EPWM_setCounterCompareShadowLoadMode(EPWM1_BASE, EPWM_COUNTER_COMPARE_A,
                                         EPWM_COMP_LOAD_ON_CNTR_ZERO);
    EPWM_setCounterCompareValue(EPWM1_BASE, EPWM_COUNTER_COMPARE_A,
                               (uint16_t)(PWM_PERIOD * BUCK_DUTY_MIN_PERMILLE / 1000UL));
    EPWM_setActionQualifierAction(EPWM1_BASE, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_LOW,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_UP_CMPA);
    EPWM_setActionQualifierAction(EPWM1_BASE, EPWM_AQ_OUTPUT_A, EPWM_AQ_OUTPUT_HIGH,
                                  EPWM_AQ_OUTPUT_ON_TIMEBASE_DOWN_CMPA);
    EPWM_setRisingEdgeDeadBandDelayInput(EPWM1_BASE, EPWM_DB_INPUT_EPWMA);
    EPWM_setFallingEdgeDeadBandDelayInput(EPWM1_BASE, EPWM_DB_INPUT_EPWMA);
    EPWM_setDeadBandCounterClock(EPWM1_BASE, EPWM_DB_COUNTER_CLOCK_FULL_CYCLE);
    EPWM_setDeadBandDelayPolarity(EPWM1_BASE, EPWM_DB_RED, EPWM_DB_POLARITY_ACTIVE_HIGH);
    EPWM_setDeadBandDelayPolarity(EPWM1_BASE, EPWM_DB_FED, EPWM_DB_POLARITY_ACTIVE_LOW);
    EPWM_setRisingEdgeDelayCount(EPWM1_BASE, (uint16_t)DEAD_BAND_COUNTS);
    EPWM_setFallingEdgeDelayCount(EPWM1_BASE, (uint16_t)DEAD_BAND_COUNTS);
    EPWM_setDeadBandDelayMode(EPWM1_BASE, EPWM_DB_RED, true);
    EPWM_setDeadBandDelayMode(EPWM1_BASE, EPWM_DB_FED, true);

    // Switch the pads only after both PWM outputs are held low by the trip zone.
    GPIO_setPinConfig(GPIO_0_EPWM1A);
    GPIO_setPinConfig(GPIO_1_EPWM1B);
    SysCtl_enablePeripheral(SYSCTL_PERIPH_CLK_TBCLKSYNC);

#if !defined(BUCK_PWM_ONLY)
    vin_min_code = voltage_to_code(5000000.0f, &CAL_03_J21);
    vin_max_code = voltage_to_code(VIN_MAX_UV, &CAL_03_J21);
    vout_max_code = voltage_to_code(VOUT_MAX_V * 1000000.0f, &CAL_04_J3);
    vout_start_max_code = voltage_to_code(1000000.0f, &CAL_04_J3);
#endif
}

void Buck_setWindowReady(bool complete)
{
    window_ready = complete;
}

#if defined(BUCK_VOLTAGE_LOOP)
static void update_voltage_loop(void)
{
    uint16_t target_mv = status.target_decivolts * 100U;
    float vin = code_to_volts((float)vin_sum / (float)SLEW_DIVIDER, &CAL_03_J21);
    float vout = code_to_volts((float)vout_sum / (float)SLEW_DIVIDER, &CAL_04_J3);
    float reference;
    float error;
    float effort;
    float min_effort;
    float max_effort;

    vin_sum = 0UL;
    vout_sum = 0UL;
    vin_filtered += FEEDBACK_ALPHA * (vin - vin_filtered);
    vout_filtered += FEEDBACK_ALPHA * (vout - vout_filtered);
    if ((float)target_mv * 0.001f > RUN_RATIO_MAX * vin_filtered)
    {
        disable_with_fault(FAULT_HEADROOM);
        return;
    }

    if (status.reference_mv < target_mv)
    {
        uint16_t remaining = target_mv - status.reference_mv;
        status.reference_mv += remaining < REF_STEP_MV ? remaining : REF_STEP_MV;
    }
    else if (status.reference_mv > target_mv)
    {
        uint16_t remaining = status.reference_mv - target_mv;
        status.reference_mv -= remaining < REF_STEP_MV ? remaining : REF_STEP_MV;
    }

    reference = (float)status.reference_mv * 0.001f;
    if (reference >= 4.0f && vout_filtered < 0.25f * reference)
    {
        if (++tracking_ms >= TRACKING_TIMEOUT_MS)
        {
            disable_with_fault(FAULT_TRACKING);
            return;
        }
    }
    else
    {
        tracking_ms = 0U;
    }

    // Controller effort is in volts. Divide by measured VIN for duty feed-forward.
    error = reference - vout_filtered;
    effort = reference + VOLTAGE_KP * error + voltage_integral;
    min_effort = vin_filtered * (BUCK_DUTY_MIN_PERMILLE * 0.001f);
    max_effort = vin_filtered * (BUCK_DUTY_MAX_PERMILLE * 0.001f);
    // Integrate only toward available actuator range, including the applied-duty slew limit.
    if ((error > 0.0f && effort < max_effort && status.applied_permille >= status.target_permille) ||
        (error < 0.0f && effort > min_effort && status.applied_permille <= status.target_permille))
    {
        float adjustment = VOLTAGE_KI_STEP * error;
        voltage_integral += adjustment;
        effort += adjustment;
    }
    if (effort > max_effort)
    {
        disable_with_fault(FAULT_DUTY_LIMIT);
    }
    else if (effort <= min_effort)
    {
        status.target_permille = BUCK_DUTY_MIN_PERMILLE;
    }
    else
    {
        status.target_permille = (uint16_t)(1000.0f * effort / vin_filtered + 0.5f);
    }
}

static bool has_input_headroom(uint16_t target)
{
    float vin = code_to_volts((float)latest_vin_code, &CAL_03_J21);
    return (float)target * 0.1f <= REQUEST_RATIO_MAX * vin;
}
#endif

#if defined(BUCK_PWM_ONLY)
void Buck_tick(void)
#else
void Buck_tick(bool valid, uint16_t vin_code, uint16_t vout_code, uint16_t iout_code)
#endif
{
    uint16_t faults = 0U;
#if !defined(BUCK_PWM_ONLY)
    if (valid)
    {
        int32_t delta = (int32_t)iout_code - 32768L;
        int32_t magnitude = delta < 0L ? -delta : delta;
#if defined(BUCK_VOLTAGE_LOOP)
        latest_vin_code = vin_code;
        latest_vout_code = vout_code;
        if (magnitude >= IOUT_PEAK_CODE_DELTA)
        {
            faults |= FAULT_IOUT_PEAK;
        }
#endif
        iout_high = magnitude >= IOUT_TRIP_CODE_DELTA;
        vout_prebiased = vout_code > vout_start_max_code;
        if (vin_code < vin_min_code || vin_code > vin_max_code)
        {
            faults |= FAULT_VIN;
        }
        if (vout_code > vout_max_code)
        {
            faults |= FAULT_VOUT;
        }
    }
    else
    {
        iout_high = false;
        faults |= FAULT_ADC;
    }
    latest_fault = faults;
#endif

    if (!status.running)
    {
        return;
    }

#if !defined(BUCK_PWM_ONLY)
    iout_ticks = iout_high ? iout_ticks + 1U : 0U;
    if (iout_ticks >= IOUT_TRIP_SAMPLES)
    {
        faults |= FAULT_IOUT;
    }
#endif
    if (--heartbeat_ticks == 0U)
    {
        faults |= FAULT_LINK;
    }
    if (faults != 0U)
    {
        disable_with_fault(faults);
        return;
    }

#if defined(BUCK_VOLTAGE_LOOP)
    if (status.closed_loop)
    {
        vin_sum += vin_code;
        vout_sum += vout_code;
    }
#endif
    if (++slew_ticks == SLEW_DIVIDER)
    {
        int16_t delta;
        slew_ticks = 0U;
#if defined(BUCK_VOLTAGE_LOOP)
        if (status.closed_loop)
        {
            update_voltage_loop();
            if (!status.running)
            {
                return;
            }
        }
#endif
        delta = (int16_t)status.target_permille - (int16_t)status.applied_permille;
        if (delta > (int16_t)SLEW_STEP)
        {
            delta = (int16_t)SLEW_STEP;
        }
        if (delta < -(int16_t)SLEW_STEP)
        {
            delta = -(int16_t)SLEW_STEP;
        }
        if (delta != 0)
        {
            set_duty((uint16_t)((int16_t)status.applied_permille + delta));
        }
    }
}

#if defined(BUCK_VOLTAGE_LOOP)
static void start(uint16_t target, bool closed_loop)
#else
static void start(uint16_t target)
#endif
{
#if defined(BUCK_PWM_ONLY)
    // Ignore commands until the timer has published its first status frame.
    if (!window_ready)
    {
        return;
    }
#else
    uint16_t faults = latest_fault;
    if (!window_ready)
    {
        faults |= FAULT_ADC;
    }
    if (iout_high)
    {
        faults |= FAULT_IOUT;
    }
    if (vout_prebiased)
    {
        faults |= FAULT_VOUT;
    }
#if defined(BUCK_VOLTAGE_LOOP)
    if (closed_loop && faults == 0U && !has_input_headroom(target))
    {
        faults |= FAULT_HEADROOM;
    }
#endif
    if (faults != 0U)
    {
        disable_with_fault(faults);
        return;
    }

#endif
    heartbeat_ticks = (uint16_t)BUCK_SAMPLE_HZ;
    slew_ticks = 0U;
#if !defined(BUCK_PWM_ONLY)
    iout_ticks = 0U;
#endif
#if defined(BUCK_VOLTAGE_LOOP)
    status.closed_loop = closed_loop;
    if (closed_loop)
    {
        status.target_decivolts = target;
        status.reference_mv = 0U;
        status.target_permille = BUCK_DUTY_MIN_PERMILLE;
        vin_filtered = code_to_volts((float)latest_vin_code, &CAL_03_J21);
        vout_filtered = code_to_volts((float)latest_vout_code, &CAL_04_J3);
        vin_sum = 0UL;
        vout_sum = 0UL;
        voltage_integral = 0.0f;
        tracking_ms = 0U;
    }
    else
    {
        status.target_decivolts = 0U;
        status.reference_mv = 0U;
        status.target_permille = target;
    }
#else
    status.target_permille = target;
#endif
    set_duty(BUCK_DUTY_MIN_PERMILLE);
    // Allow at least one PWM period for CMPA shadow load before enabling gates.
    DEVICE_DELAY_US(12U);
    EPWM_clearTripZoneFlag(EPWM1_BASE, EPWM_TZ_FLAG_OST);
    status.running = true;
#if !defined(BUCK_PWM_ONLY)
    GPIO_writePin(DIS_PIN, 0U);
#endif
}

void Buck_command(char command, uint16_t request)
{
    if (command == 'S')
    {
        disable_with_fault(0U);
    }
    else if (command == 'R' && !status.running)
    {
        status.faults = 0U;
    }
    else if (command == 'K' && status.running)
    {
        heartbeat_ticks = (uint16_t)BUCK_SAMPLE_HZ;
    }
#if defined(BUCK_VOLTAGE_LOOP)
    else if (command == BUCK_START_COMMAND || command == BUCK_UPDATE_COMMAND)
    {
        if (request >= BUCK_REQUEST_MIN && request <= BUCK_REQUEST_MAX)
        {
            if (command == BUCK_START_COMMAND && !status.running && status.faults == 0U)
            {
                start(request, true);
            }
            else if (command == BUCK_UPDATE_COMMAND && status.running && status.closed_loop)
            {
                if (has_input_headroom(request))
                {
                    status.target_decivolts = request;
                }
                else
                {
                    disable_with_fault(FAULT_HEADROOM);
                }
            }
        }
    }
    else if (command == BUCK_OPEN_START_COMMAND || command == BUCK_OPEN_UPDATE_COMMAND)
    {
        if (request >= BUCK_DUTY_MIN_PERMILLE && request <= BUCK_DUTY_MAX_PERMILLE)
        {
            if (command == BUCK_OPEN_START_COMMAND && !status.running && status.faults == 0U)
            {
                start(request, false);
            }
            else if (command == BUCK_OPEN_UPDATE_COMMAND && status.running && !status.closed_loop)
            {
                status.target_permille = request;
            }
        }
    }
#else
    else if (request >= BUCK_REQUEST_MIN && request <= BUCK_REQUEST_MAX)
    {
        if (command == BUCK_START_COMMAND && !status.running && status.faults == 0U)
        {
            start(request);
        }
        else if (command == BUCK_UPDATE_COMMAND && status.running)
        {
            status.target_permille = request;
        }
    }
#endif
}

void Buck_serialError(void)
{
    if (status.running)
    {
        disable_with_fault(FAULT_SERIAL);
    }
}

BuckStatus Buck_status(void)
{
    return status;
}
