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
#if CAL_03_VERIFIED_MAX_V < 60 || CAL_04_VERIFIED_MAX_V < 30
#error "Verify the 03 voltage calibration through 60 V and the 04 through 30 V before building the 60 V bench profile."
#endif
#define VIN_MAX_UV 63000000.0f
#define VOUT_MAX_UV 34000000.0f
#define IOUT_TRIP_CODE_DELTA 425L  /* about 190 mA from nominal midscale */
#else
#define VIN_MAX_UV 24000000.0f
#define VOUT_MAX_UV 18000000.0f
#define IOUT_TRIP_CODE_DELTA 336L  /* about 150 mA from nominal midscale */
#endif
/* Current thresholds assume a 3.0 V ADC reference, 25 mOhm shunt and AMC1301 gain of 8.2. */

#define FAULT_ADC    1U
#define FAULT_VIN    2U
#define FAULT_VOUT   4U
#define FAULT_IOUT   8U
#define FAULT_LINK  16U
#define FAULT_SERIAL 32U

static volatile BuckStatus status;
static volatile bool window_ready;
static volatile uint16_t latest_fault = FAULT_ADC;
static volatile bool iout_high;
static volatile bool vout_prebiased;
static volatile uint16_t heartbeat_ticks;
static volatile uint16_t slew_ticks;
static volatile uint16_t iout_ticks;
static uint16_t vin_min_code;
static uint16_t vin_max_code;
static uint16_t vout_max_code;
static uint16_t vout_start_max_code;

static uint16_t voltage_to_code(float uv, const VoltageCalibration *calibration)
{
    return (uint16_t)(CALIBRATION_CODE_CENTER + (uv - calibration->offset_uv) /
                      calibration->slope_uv_per_code + 0.5f);
}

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

    vin_min_code = voltage_to_code(5000000.0f, &CAL_03_J21);
    vin_max_code = voltage_to_code(VIN_MAX_UV, &CAL_03_J21);
    vout_max_code = voltage_to_code(VOUT_MAX_UV, &CAL_04_J3);
    vout_start_max_code = voltage_to_code(1000000.0f, &CAL_04_J3);
}

void Buck_setWindowReady(bool complete)
{
    window_ready = complete;
}

void Buck_tick(bool valid, uint16_t vin_code, uint16_t vout_code, uint16_t iout_code)
{
    uint16_t faults = 0U;
    if (valid)
    {
        int32_t delta = (int32_t)iout_code - 32768L;
        iout_high = delta > IOUT_TRIP_CODE_DELTA || delta < -IOUT_TRIP_CODE_DELTA;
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

    if (!status.running)
    {
        return;
    }

    iout_ticks = iout_high ? iout_ticks + 1U : 0U;
    if (iout_ticks >= IOUT_TRIP_SAMPLES)
    {
        faults |= FAULT_IOUT;
    }
    if (--heartbeat_ticks == 0U)
    {
        faults |= FAULT_LINK;
    }
    if (faults != 0U)
    {
        disable_with_fault(faults);
        return;
    }

    if (++slew_ticks == SLEW_DIVIDER)
    {
        int16_t delta = (int16_t)status.target_permille - (int16_t)status.applied_permille;
        slew_ticks = 0U;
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

static void start(uint16_t target)
{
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
    if (faults != 0U)
    {
        disable_with_fault(faults);
        return;
    }

    heartbeat_ticks = (uint16_t)BUCK_SAMPLE_HZ;
    slew_ticks = 0U;
    iout_ticks = 0U;
    status.target_permille = target;
    set_duty(BUCK_DUTY_MIN_PERMILLE);
    // Allow at least one PWM period for CMPA shadow load before enabling gates.
    DEVICE_DELAY_US(12U);
    EPWM_clearTripZoneFlag(EPWM1_BASE, EPWM_TZ_FLAG_OST);
    status.running = true;
    GPIO_writePin(DIS_PIN, 0U);
}

void Buck_command(char command, uint16_t duty)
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
    else if (duty >= BUCK_DUTY_MIN_PERMILLE && duty <= BUCK_DUTY_MAX_PERMILLE)
    {
        if (command == 'A' && !status.running && status.faults == 0U)
        {
            start(duty);
        }
        else if (command == 'D' && status.running)
        {
            status.target_permille = duty;
        }
    }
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
