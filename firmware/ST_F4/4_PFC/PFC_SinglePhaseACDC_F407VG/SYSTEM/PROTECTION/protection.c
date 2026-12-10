#include "system.h"
#include "protection.h"

#define RELAY_GPIO_PORT                GPIOD
#define RELAY_GPIO_PIN                 GPIO_Pin_2
#define START_GPIO_PORT                GPIOD
#define START_GPIO_PIN                 GPIO_Pin_0
#define PWM_SD_GPIO_PORT               GPIOD
#define PWM_SD_GPIO_PIN                GPIO_Pin_1
#define START_DEBOUNCE_TICKS           200U

#if RELAY_PD2_ACTIVE_LOW
#define RELAY_ON()                     GPIO_ResetBits(RELAY_GPIO_PORT, RELAY_GPIO_PIN)
#define RELAY_OFF()                    GPIO_SetBits(RELAY_GPIO_PORT, RELAY_GPIO_PIN)
#else
#define RELAY_ON()                     GPIO_SetBits(RELAY_GPIO_PORT, RELAY_GPIO_PIN)
#define RELAY_OFF()                    GPIO_ResetBits(RELAY_GPIO_PORT, RELAY_GPIO_PIN)
#endif

#define OVERVOLTAGE_CONFIRM_TICKS     5000U   /* 500ms @ 10kHz */
#define ADC_SAT_CONFIRM_TICKS         1000U   /* 100ms @ 10kHz */
#define FEEDBACK_LOSS_TICKS           50000U  /* 5s   @ 10kHz */
#define ADC_SATURATION_RAW            4070U
#define FEEDBACK_LOSS_RAW             8U

static volatile uint8_t s_fault_mask;
static volatile uint8_t s_software_enabled = 1U;
static uint16_t s_overvoltage_count;
static uint16_t s_adc_saturation_count;
static uint16_t s_feedback_loss_count;
static uint16_t s_start_low_count;
static volatile uint8_t s_start_pending;
static uint8_t s_start_armed = 1U;
static volatile uint8_t s_start_state = PROTECTION_STATE_IDLE;
static uint32_t s_startup_ticks;
static uint8_t  s_startup_checked;

#define STARTUP_TIMEOUT_TICKS  30000U  /* 3s @ 10kHz */

extern u8 start_m;
extern u8 start_fi;

void Protection_ForceStop(void)
{
    /* IR2104 SD# is active-low: shut the gate drivers down first. */
    GPIO_ResetBits(PWM_SD_GPIO_PORT, PWM_SD_GPIO_PIN);
    RELAY_OFF();
    start_m = 0U;
    start_fi = 0U;
    m = 1.0;
    TIM_CtrlPWMOutputs(TIM1, DISABLE);
    s_start_state = PROTECTION_STATE_IDLE;
}

uint8_t Protection_StartOutput(void)
{
    if (Protection_CanStart() == 0U)
    {
        Protection_ForceStop();
        return 0U;
    }

    start_m = 1U;
    TIM_CtrlPWMOutputs(TIM1, ENABLE);
    GPIO_SetBits(PWM_SD_GPIO_PORT, PWM_SD_GPIO_PIN);
    s_start_state = PROTECTION_STATE_PWM_RUN;
    return 1U;
}

void Protection_Trip(uint8_t fault)
{
    if (fault == 0U)
    {
        return;
    }

    s_fault_mask |= fault;
    ShortFlag = s_fault_mask;
    s_start_state = PROTECTION_STATE_IDLE;
    Protection_ForceStop();
}

void Protection_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOD, ENABLE);

    /* PD1 drives the two IR2104 SD# inputs. Low is the safe state. */
    GPIO_ResetBits(PWM_SD_GPIO_PORT, PWM_SD_GPIO_PIN);
    gpio.GPIO_Pin = PWM_SD_GPIO_PIN;
    gpio.GPIO_Mode = GPIO_Mode_OUT;
    gpio.GPIO_Speed = GPIO_Speed_100MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd = GPIO_PuPd_DOWN;
    GPIO_Init(PWM_SD_GPIO_PORT, &gpio);
    GPIO_ResetBits(PWM_SD_GPIO_PORT, PWM_SD_GPIO_PIN);

    /* START button connects PD0 to GND, therefore use the internal pull-up. */
    gpio.GPIO_Pin = START_GPIO_PIN;
    gpio.GPIO_Mode = GPIO_Mode_IN;
    gpio.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_Init(START_GPIO_PORT, &gpio);

    /* PD2 now drives the relay (was hardware protect input).
       Push-pull output, idle state = relay open. */
    RELAY_OFF();
    gpio.GPIO_Pin = RELAY_GPIO_PIN;
    gpio.GPIO_Mode = GPIO_Mode_OUT;
    gpio.GPIO_Speed = GPIO_Speed_100MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd = GPIO_PuPd_DOWN;
    GPIO_Init(RELAY_GPIO_PORT, &gpio);
    RELAY_OFF();

    s_fault_mask = 0U;
    ShortFlag = 0U;
    s_overvoltage_count = 0U;
    s_adc_saturation_count = 0U;
    s_feedback_loss_count = 0U;
    s_start_low_count = 0U;
    s_start_pending = 0U;
    s_start_armed = 1U;
    s_start_state = PROTECTION_STATE_IDLE;
    s_startup_ticks = 0U;
    s_startup_checked = 0U;
    Protection_ForceStop();
}

void Protection_FastMonitor(void)
{
    float overvoltage_limit;

    /* 10 kHz key scan: accept one press only after 20 ms stable low. */
    if (GPIO_ReadInputDataBit(START_GPIO_PORT, START_GPIO_PIN) == Bit_RESET)
    {
        if (s_start_armed != 0U)
        {
            if (++s_start_low_count >= START_DEBOUNCE_TICKS)
            {
                s_start_low_count = 0U;
                s_start_armed = 0U;
                s_start_pending = 1U;
            }
        }
    }
    else
    {
        s_start_low_count = 0U;
        s_start_armed = 1U;
    }

    /* Startup timeout: only start counting after relay group 2 (AC2) is ON.
       If DC voltage not controlled within 3s, shut down AC2 + PWM. */
    if (s_start_state == PROTECTION_STATE_RELAY_ON && s_startup_checked == 0U)
    {
        if (++s_startup_ticks >= STARTUP_TIMEOUT_TICKS)
        {
            s_startup_checked = 1U;
            {
                float err = (Tar_Ua > v3) ? (Tar_Ua - v3) : (v3 - Tar_Ua);
                if (err > 2.0f && v3 < Tar_Ua * 0.85f)
                {
                    Relay_AC2_Off();
                    Protection_Trip(PROTECTION_FAULT_STARTUP_TIMEOUT);
                    return;
                }
            }
        }
    }
    if (s_start_state != PROTECTION_STATE_RELAY_ON)
    {
        s_startup_ticks = 0U;
        s_startup_checked = 0U;
    }

    /* Software protections only active after relay group 2 is ON,
       so PWM-only mode (START 1st press) won't false-trip. */
    if ((s_software_enabled == 0U) || (s_start_state != PROTECTION_STATE_RELAY_ON))
    {
        s_overvoltage_count = 0U;
        s_adc_saturation_count = 0U;
        s_feedback_loss_count = 0U;
        return;
    }

    overvoltage_limit = Tar_Ua * 1.15f + 2.0f;
    if (overvoltage_limit < 10.0f)
    {
        overvoltage_limit = 10.0f;
    }
    if (overvoltage_limit > 70.0f)
    {
        overvoltage_limit = 70.0f;
    }

    if ((v3 != v3) || (v3 > overvoltage_limit))
    {
        if (++s_overvoltage_count >= OVERVOLTAGE_CONFIRM_TICKS)
        {
            Protection_Trip(PROTECTION_FAULT_OVERVOLTAGE);
            return;
        }
    }
    else
    {
        s_overvoltage_count = 0U;
    }

    if (ADC_RAW_12BIT(ADCValue[2]) >= ADC_SATURATION_RAW)
    {
        if (++s_adc_saturation_count >= ADC_SAT_CONFIRM_TICKS)
        {
            Protection_Trip(PROTECTION_FAULT_ADC_SATURATION);
            return;
        }
    }
    else
    {
        s_adc_saturation_count = 0U;
    }

    if (ADC_RAW_12BIT(ADCValue[2]) <= FEEDBACK_LOSS_RAW)
    {
        if (++s_feedback_loss_count >= FEEDBACK_LOSS_TICKS)
        {
            Protection_Trip(PROTECTION_FAULT_FEEDBACK_LOSS);
        }
    }
    else
    {
        s_feedback_loss_count = 0U;
    }
}

void Protection_Process(void)
{
    if (s_start_pending == 0U)
    {
        return;
    }

    s_start_pending = 0U;

    switch (s_start_state)
    {
        case PROTECTION_STATE_IDLE:
            /* 1st press: start PWM, relay stays open. */
            if (Protection_StartOutput() != 0U)
            {
                s_start_state = PROTECTION_STATE_PWM_RUN;
            }
            break;

        case PROTECTION_STATE_PWM_RUN:
            /* 2nd press: close relay. */
            RELAY_ON();
            s_start_state = PROTECTION_STATE_RELAY_ON;
            break;

        case PROTECTION_STATE_RELAY_ON:
            /* 3rd press: stop everything, back to idle. */
            Protection_ForceStop();
            s_start_state = PROTECTION_STATE_IDLE;
            break;

        default:
            Protection_ForceStop();
            s_start_state = PROTECTION_STATE_IDLE;
            break;
    }
}

uint8_t Protection_CanStart(void)
{
    return (s_fault_mask == 0U) ? 1U : 0U;
}

uint8_t Protection_Clear(void)
{
    if ((start_m != 0U) || ((TIM1->BDTR & TIM_BDTR_MOE) != 0U))
    {
        return 0U;
    }

    s_fault_mask = 0U;
    ShortFlag = 0U;
    s_overvoltage_count = 0U;
    s_adc_saturation_count = 0U;
    s_feedback_loss_count = 0U;
    s_start_state = PROTECTION_STATE_IDLE;
    return 1U;
}

uint8_t Protection_GetFault(void)
{
    return s_fault_mask;
}

const char *Protection_FaultText(uint8_t fault)
{
    if ((fault & PROTECTION_FAULT_OVERVOLTAGE) != 0U)
    {
        return "DC output overvoltage";
    }
    if ((fault & PROTECTION_FAULT_ADC_SATURATION) != 0U)
    {
        return "PA2 ADC saturation";
    }
    if ((fault & PROTECTION_FAULT_FEEDBACK_LOSS) != 0U)
    {
        return "PA2 feedback lost";
    }
    if ((fault & PROTECTION_FAULT_STARTUP_TIMEOUT) != 0U)
    {
        return "Startup timeout";
    }
    return "none";
}

void Protection_SetSoftwareEnabled(uint8_t enabled)
{
    s_software_enabled = (enabled != 0U) ? 1U : 0U;
}

uint8_t Protection_SoftwareEnabled(void)
{
    return s_software_enabled;
}

uint8_t Protection_RelayEnabled(void)
{
    return (s_start_state == PROTECTION_STATE_RELAY_ON) ? 1U : 0U;
}

uint8_t Protection_StartState(void)
{
    return s_start_state;
}

void Protection_RelayOn(void)
{
    RELAY_ON();
}

void Protection_RelayOff(void)
{
    RELAY_OFF();
}
