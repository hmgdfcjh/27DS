#include "stm32f4xx.h"
#include "delay.h"
#include "usart.h"
#include "main.h"
#include "oled.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * STM32F407VGT6 bidirectional synchronous buck/boost debug firmware.
 *
 * PE9  -> UCC21520 INA / PH1 (TIM1_CH1, high-side command)
 * PE8  -> UCC21520 INB / PL1 (TIM1_CH1N, complementary low-side command)
 * PB1  -> UCC21520 DISABLE (HIGH = disabled, LOW = enabled)
 * PA2  -> sampling module 1 VO (physical high-voltage-side voltage)
 * PA3  -> sampling module 1 IO (physical high-voltage-side current)
 * PA0  -> sampling module 2 VO (physical low-voltage-side voltage)
 * PA1  -> sampling module 2 IO (physical low-voltage-side current)
 * PA9/PA10 -> USART1 TX/RX
 * PB7  -> OLED SDA (software I2C)
 * PB8  -> OLED SCL (software I2C)
 * PD0  <- KEY2 button (active low, clear fault)
 * PD1  <- KEY1 button (active low, start/stop PWM)
 * PD4  <- KEY3 button (active low, toggle relay)
 * PD7  <- KEY4 button (active low, reset MCU)
 * PD15 -> Relay control (HIGH = relay on)
 * PA13/PA14 -> SWDIO/SWCLK
 *
 * Outputs always start disabled. Verify PE9/PE8 without bus power first.
 */

#define DCDC_PWM_CLOCK_HZ          168000000UL
#define DCDC_DEFAULT_FREQ_HZ       100000UL
#define DCDC_MIN_FREQ_HZ           20000UL
#define DCDC_MAX_FREQ_HZ           200000UL
#define DCDC_DEFAULT_DUTY_PERMILLE 500U
#define DCDC_MIN_DUTY_PERMILLE     50U
#define DCDC_MAX_DUTY_PERMILLE     950U
#define DCDC_DEADTIME_TICKS        33U       /* About 196 ns at 168 MHz. */

#define BUCK_TARGET_DEFAULT_MV      32000UL
#define BUCK_TARGET_MIN_MV           5000UL
#define BUCK_TARGET_MAX_MV          40000UL
#define BUCK_OVERVOLTAGE_MARGIN_MV   3000UL
#define BUCK_INPUT_MIN_MV           20000UL
#define BUCK_DUTY_MIN_PERMILLE         50U
#define BUCK_DUTY_MAX_PERMILLE        700U
#define BUCK_SOFTSTART_STEP_MV        100UL
#define BUCK_KP_DIVISOR                200L
#define BUCK_KI_DIVISOR              50000L
#define BUCK_INTEGRAL_LIMIT        5000000L

#define BOOST_TARGET_DEFAULT_MV      10000UL
#define BOOST_TARGET_MIN_MV           7000UL
#define BOOST_TARGET_MAX_MV          55000UL
#define BOOST_OVERVOLTAGE_MARGIN_MV   3000UL
#define BOOST_INPUT_MIN_MV            5000UL
#define BOOST_TARGET_HEADROOM_MV      2000UL
#define BOOST_PRECHARGE_MARGIN_MV     2000UL
#define BOOST_DUTY_MIN_PERMILLE         50U
#define BOOST_DUTY_MAX_PERMILLE        650U
#define BOOST_SOFTSTART_STEP_MV        100UL
#define BOOST_KP_DIVISOR                200L
#define BOOST_KI_DIVISOR              50000L
#define BOOST_INTEGRAL_LIMIT        5000000L

#define ADC_REFERENCE_MV           3300UL
#define ADC_FULL_SCALE             4095UL
#define ADC_FILTER_SAMPLES          32U
#define ADC_IIR_SHIFT               3U
#define SERIAL_IDLE_EXECUTE_MS      80U
#define CURRENT_LIMIT_DEFAULT_MA    1000UL
#define CURRENT_ZERO_MAX_MV       1200UL
#define CURRENT_ADC_RAIL_HIGH_MV   3275UL

#define VOLTAGE1_GAIN_PERMILLE_DEFAULT 18182UL
#define VOLTAGE2_GAIN_PERMILLE_DEFAULT 18182UL
#define VOLTAGE1_ZERO_MV_DEFAULT          18UL
#define VOLTAGE2_ZERO_MV_DEFAULT           7UL
#define CURRENT1_MV_PER_AMP_DEFAULT    400UL
#define CURRENT2_MV_PER_AMP_DEFAULT    400UL
#define CURRENT1_ZERO_MV_NOMINAL          29UL
#define CURRENT2_ZERO_MV_NOMINAL          21UL
#define CURRENT1_ZERO_CUTOFF_MV            26UL
#define CURRENT2_ZERO_CUTOFF_MV            19UL
#define VOLTAGE_LUT_POINTS                 61U
#define VOLTAGE_LUT_GUARD_MV               10U
#define VOLTAGE_INPUT_OFFSET_MV             0UL
#define VOLTAGE_OUTPUT_CORRECTION_MV        0UL

#define DRIVER_DISABLE_PORT        GPIOB
#define DRIVER_DISABLE_PIN         GPIO_Pin_1
#define RELAY_PORT                 GPIOD
#define RELAY_PIN                  GPIO_Pin_15

#define KEY1_PORT                  GPIOD
#define KEY1_PIN                   GPIO_Pin_1   /* Start/Stop PWM */
#define KEY2_PORT                  GPIOD
#define KEY2_PIN                   GPIO_Pin_0   /* Clear fault */
#define KEY3_PORT                  GPIOD
#define KEY3_PIN                   GPIO_Pin_4   /* Toggle relay */
#define KEY4_PORT                  GPIOD
#define KEY4_PIN                   GPIO_Pin_7   /* Reset MCU */

#define DRIVER_DISABLE() GPIO_SetBits(DRIVER_DISABLE_PORT, DRIVER_DISABLE_PIN)
#define DRIVER_ENABLE()  GPIO_ResetBits(DRIVER_DISABLE_PORT, DRIVER_DISABLE_PIN)
#define RELAY_ON()       GPIO_SetBits(RELAY_PORT, RELAY_PIN)
#define RELAY_OFF()      GPIO_ResetBits(RELAY_PORT, RELAY_PIN)

typedef enum
{
  DCDC_MODE_BUCK = 0,
  DCDC_MODE_BOOST
} DCDC_Mode;

typedef struct
{
  uint16_t raw[4];
  uint16_t filtered[4];
  uint16_t current_zero_raw[2];
  uint32_t pin_mv[4];
  uint32_t voltage_mv[2];
  int32_t current_delta_mv[2];
  int32_t current_ma[2];
} DCDC_AdcData;

static DCDC_Mode dcdc_mode = DCDC_MODE_BOOST;
static uint32_t pwm_frequency_hz = DCDC_DEFAULT_FREQ_HZ;
static uint16_t duty_permille = DCDC_DEFAULT_DUTY_PERMILLE;
static uint8_t pwm_running;
static uint8_t protection_enabled = 1U;
static uint8_t fault_latched;
static uint8_t closed_loop_enabled = 1U;
static uint8_t voltage_nonlinear_enabled = 1U;
static uint8_t current_sensing_enabled = 0U;
static uint8_t relay_state;
static uint32_t target_mv = BOOST_TARGET_DEFAULT_MV;
static uint32_t soft_target_mv;
static int32_t voltage_integral;
static uint16_t current_zero_raw[2];
static uint32_t current_limit_ma = CURRENT_LIMIT_DEFAULT_MA;
static uint32_t voltage_gain_permille[2] =
{
  VOLTAGE1_GAIN_PERMILLE_DEFAULT,
  VOLTAGE2_GAIN_PERMILLE_DEFAULT
};
static uint32_t voltage_zero_mv[2] =
{
  VOLTAGE1_ZERO_MV_DEFAULT,
  VOLTAGE2_ZERO_MV_DEFAULT
};
static uint32_t current_mv_per_amp[2] =
{
  CURRENT1_MV_PER_AMP_DEFAULT,
  CURRENT2_MV_PER_AMP_DEFAULT
};
static const uint32_t current_zero_cutoff_mv[2] =
{
  CURRENT1_ZERO_CUTOFF_MV,
  CURRENT2_ZERO_CUTOFF_MV
};
static int8_t current_polarity[2] = {1, 1};
static DCDC_AdcData adc_data;

static const uint16_t voltage1_lut_mv[VOLTAGE_LUT_POINTS] =
{
  12U, 53U, 104U, 155U, 205U, 256U, 307U, 356U, 408U, 458U,
  508U, 559U, 610U, 660U, 711U, 761U, 812U, 863U, 913U, 964U,
  1015U, 1066U, 1116U, 1167U, 1219U, 1269U, 1319U, 1369U,
  1419U, 1469U, 1517U, 1565U, 1613U, 1661U, 1707U, 1753U,
  1798U, 1841U, 1884U, 1925U, 1965U, 2004U, 2041U, 2078U,
  2112U, 2146U, 2179U, 2209U, 2239U, 2269U, 2296U, 2323U,
  2349U, 2373U, 2397U, 2420U, 2442U, 2463U, 2485U, 2505U,
  2524U
};

static const uint16_t voltage2_lut_mv[VOLTAGE_LUT_POINTS] =
{
  20U, 66U, 119U, 173U, 226U, 278U, 332U, 386U, 439U, 491U,
  543U, 597U, 651U, 704U, 757U, 811U, 864U, 917U, 971U, 1025U,
  1078U, 1131U, 1184U, 1237U, 1290U, 1344U, 1395U, 1448U,
  1499U, 1550U, 1600U, 1651U, 1700U, 1747U, 1794U, 1839U,
  1884U, 1927U, 1969U, 2009U, 2048U, 2086U, 2122U, 2156U,
  2190U, 2221U, 2252U, 2281U, 2309U, 2336U, 2363U, 2388U,
  2411U, 2435U, 2457U, 2479U, 2500U, 2520U, 2540U, 2558U,
  2577U
};

u8 start_status;
u8 protect_status;
u8 jisuan_status;
float inverter_duty;
u16 AC_V1_vref;
float AC_V1_ratio;

static uint16_t DCDC_GetTimerPeriod(uint32_t frequency_hz)
{
  uint32_t period;

  period = DCDC_PWM_CLOCK_HZ / (2UL * frequency_hz);
  if (period < 2UL)
  {
    period = 2UL;
  }
  return (uint16_t)(period - 1UL);
}

static uint16_t DCDC_GetHighSideCompare(void)
{
  uint32_t high_side_permille;
  uint32_t period_counts;

  if (dcdc_mode == DCDC_MODE_BUCK)
  {
    high_side_permille = duty_permille;
  }
  else
  {
    high_side_permille = 1000UL - duty_permille;
  }

  period_counts = (uint32_t)TIM1->ARR + 1UL;
  return (uint16_t)((period_counts * high_side_permille) / 1000UL);
}

static void DCDC_ApplyDuty(void)
{
  TIM_SetCompare1(TIM1, DCDC_GetHighSideCompare());
}

static uint32_t DCDC_GetInputVoltageMv(void)
{
  return (dcdc_mode == DCDC_MODE_BUCK)
           ? adc_data.voltage_mv[0] : adc_data.voltage_mv[1];
}

static uint32_t DCDC_GetOutputVoltageMv(void)
{
  return (dcdc_mode == DCDC_MODE_BUCK)
           ? adc_data.voltage_mv[1] : adc_data.voltage_mv[0];
}

static int32_t DCDC_ClampIntegral(int32_t value, int32_t limit)
{
  if (value > limit)
  {
    return limit;
  }
  if (value < -limit)
  {
    return -limit;
  }
  return value;
}

static void DCDC_GpioInit(void)
{
  GPIO_InitTypeDef gpio;

  RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA |
                         RCC_AHB1Periph_GPIOB |
                         RCC_AHB1Periph_GPIOD |
                         RCC_AHB1Periph_GPIOE,
                         ENABLE);

  /* PB1: UCC21520 DISABLE (output, default HIGH = disabled) */
  gpio.GPIO_Pin = DRIVER_DISABLE_PIN;
  gpio.GPIO_Speed = GPIO_Speed_50MHz;
  gpio.GPIO_Mode = GPIO_Mode_OUT;
  gpio.GPIO_OType = GPIO_OType_PP;
  gpio.GPIO_PuPd = GPIO_PuPd_NOPULL;
  GPIO_Init(DRIVER_DISABLE_PORT, &gpio);
  DRIVER_DISABLE();

  /* PE8: TIM1_CH1N, PE9: TIM1_CH1 */
  gpio.GPIO_Pin = GPIO_Pin_8 | GPIO_Pin_9;
  gpio.GPIO_Mode = GPIO_Mode_AF;
  gpio.GPIO_OType = GPIO_OType_PP;
  gpio.GPIO_PuPd = GPIO_PuPd_UP;
  gpio.GPIO_Speed = GPIO_Speed_100MHz;
  GPIO_Init(GPIOE, &gpio);
  GPIO_PinAFConfig(GPIOE, GPIO_PinSource8, GPIO_AF_TIM1);
  GPIO_PinAFConfig(GPIOE, GPIO_PinSource9, GPIO_AF_TIM1);

  /* PD0, PD1, PD4, PD7: buttons (input, pull-up) */
  gpio.GPIO_Pin = KEY1_PIN | KEY2_PIN | KEY3_PIN | KEY4_PIN;
  gpio.GPIO_Mode = GPIO_Mode_IN;
  gpio.GPIO_PuPd = GPIO_PuPd_UP;
  gpio.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOD, &gpio);

  /* PD15: relay control (output, default LOW = off) */
  gpio.GPIO_Pin = RELAY_PIN;
  gpio.GPIO_Mode = GPIO_Mode_OUT;
  gpio.GPIO_OType = GPIO_OType_PP;
  gpio.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOD, &gpio);
  RELAY_OFF();
  relay_state = 0U;
}

static void DCDC_PwmInit(void)
{
  TIM_TimeBaseInitTypeDef time_base;
  TIM_OCInitTypeDef output_compare;
  TIM_BDTRInitTypeDef bdtr;

  RCC_APB2PeriphClockCmd(RCC_APB2Periph_TIM1, ENABLE);
  TIM_DeInit(TIM1);

  time_base.TIM_Prescaler = 0U;
  time_base.TIM_CounterMode = TIM_CounterMode_CenterAligned1;
  time_base.TIM_Period = DCDC_GetTimerPeriod(pwm_frequency_hz);
  time_base.TIM_ClockDivision = TIM_CKD_DIV1;
  time_base.TIM_RepetitionCounter = 0U;
  TIM_TimeBaseInit(TIM1, &time_base);

  output_compare.TIM_OCMode = TIM_OCMode_PWM1;
  output_compare.TIM_OutputState = TIM_OutputState_Enable;
  output_compare.TIM_OutputNState = TIM_OutputNState_Enable;
  output_compare.TIM_Pulse = 0U;
  output_compare.TIM_OCPolarity = TIM_OCPolarity_High;
  output_compare.TIM_OCNPolarity = TIM_OCNPolarity_High;
  output_compare.TIM_OCIdleState = TIM_OCIdleState_Reset;
  output_compare.TIM_OCNIdleState = TIM_OCNIdleState_Reset;
  TIM_OC1Init(TIM1, &output_compare);
  TIM_OC1PreloadConfig(TIM1, TIM_OCPreload_Enable);
  TIM_ARRPreloadConfig(TIM1, ENABLE);

  bdtr.TIM_OSSRState = TIM_OSSRState_Enable;
  bdtr.TIM_OSSIState = TIM_OSSIState_Enable;
  bdtr.TIM_LOCKLevel = TIM_LOCKLevel_OFF;
  bdtr.TIM_DeadTime = DCDC_DEADTIME_TICKS;
  bdtr.TIM_Break = TIM_Break_Disable;
  bdtr.TIM_BreakPolarity = TIM_BreakPolarity_Low;
  bdtr.TIM_AutomaticOutput = TIM_AutomaticOutput_Disable;
  TIM_BDTRConfig(TIM1, &bdtr);

  DCDC_ApplyDuty();
  TIM_CtrlPWMOutputs(TIM1, DISABLE);
  TIM_Cmd(TIM1, ENABLE);
}

static void DCDC_AdcInit(void)
{
  GPIO_InitTypeDef gpio;
  ADC_CommonInitTypeDef adc_common;
  ADC_InitTypeDef adc;

  RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);

  gpio.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3;
  gpio.GPIO_Mode = GPIO_Mode_AN;
  gpio.GPIO_PuPd = GPIO_PuPd_NOPULL;
  gpio.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOA, &gpio);

  ADC_DeInit();
  adc_common.ADC_Mode = ADC_Mode_Independent;
  adc_common.ADC_Prescaler = ADC_Prescaler_Div4;
  adc_common.ADC_DMAAccessMode = ADC_DMAAccessMode_Disabled;
  adc_common.ADC_TwoSamplingDelay = ADC_TwoSamplingDelay_5Cycles;
  ADC_CommonInit(&adc_common);

  adc.ADC_Resolution = ADC_Resolution_12b;
  adc.ADC_ScanConvMode = DISABLE;
  adc.ADC_ContinuousConvMode = DISABLE;
  adc.ADC_ExternalTrigConvEdge = ADC_ExternalTrigConvEdge_None;
  adc.ADC_ExternalTrigConv = ADC_ExternalTrigConv_T1_CC1;
  adc.ADC_DataAlign = ADC_DataAlign_Right;
  adc.ADC_NbrOfConversion = 1U;
  ADC_Init(ADC1, &adc);

  ADC_Cmd(ADC1, ENABLE);
}

static uint16_t DCDC_ReadAdcChannel(uint8_t channel)
{
  uint32_t sum = 0UL;
  uint16_t sample;
  uint16_t minimum = 0xFFFFU;
  uint16_t maximum = 0U;
  uint8_t i;

  ADC_RegularChannelConfig(ADC1, channel, 1U, ADC_SampleTime_56Cycles);
  for (i = 0U; i < ADC_FILTER_SAMPLES; i++)
  {
    ADC_SoftwareStartConv(ADC1);
    while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
    {
    }
    sample = ADC_GetConversionValue(ADC1);
    sum += sample;
    if (sample < minimum)
    {
      minimum = sample;
    }
    if (sample > maximum)
    {
      maximum = sample;
    }
  }
  sum -= minimum;
  sum -= maximum;
  return (uint16_t)(sum / (ADC_FILTER_SAMPLES - 2U));
}

static uint32_t DCDC_RawToPinMillivolts(uint16_t raw)
{
  return ((uint32_t)raw * ADC_REFERENCE_MV) / ADC_FULL_SCALE;
}

static uint32_t DCDC_VoltageFromLut(
  uint32_t pin_mv,
  const uint16_t lut_mv[VOLTAGE_LUT_POINTS])
{
  uint16_t index;
  uint32_t lower_pin_mv;
  uint32_t upper_pin_mv;
  uint32_t span_mv;
  uint32_t offset_mv;

  if (pin_mv <= (uint32_t)lut_mv[0])
  {
    return 0UL;
  }

  for (index = 1U; index < VOLTAGE_LUT_POINTS; index++)
  {
    upper_pin_mv = (uint32_t)lut_mv[index];
    if (pin_mv <= upper_pin_mv)
    {
      lower_pin_mv = (uint32_t)lut_mv[index - 1U];
      span_mv = upper_pin_mv - lower_pin_mv;
      offset_mv = pin_mv - lower_pin_mv;
      return ((uint32_t)(index - 1U) * 1000UL) +
             ((offset_mv * 1000UL + (span_mv / 2UL)) / span_mv);
    }
  }

  return (uint32_t)(VOLTAGE_LUT_POINTS - 1U) * 1000UL;
}

static void DCDC_CalibrateCurrentZero(void)
{
  uint32_t sum1 = 0UL;
  uint32_t sum2 = 0UL;
  uint8_t i;

  for (i = 0U; i < 64U; i++)
  {
    sum1 += DCDC_ReadAdcChannel(ADC_Channel_3);  /* PA3 - Module 1 current */
    sum2 += DCDC_ReadAdcChannel(ADC_Channel_1);  /* PA1 - Module 2 current */
  }
  current_zero_raw[0] = (uint16_t)(sum1 / 64UL);
  current_zero_raw[1] = (uint16_t)(sum2 / 64UL);
}

static void DCDC_UpdateAdc(void)
{
  static uint8_t filter_initialized;
  static const uint8_t channels[4] =
  {
    ADC_Channel_2,  /* PA2 - Module 1 VO (high-voltage side voltage) */
    ADC_Channel_3,  /* PA3 - Module 1 IO (high-voltage side current) */
    ADC_Channel_0,  /* PA0 - Module 2 VO (low-voltage side voltage) */
    ADC_Channel_1   /* PA1 - Module 2 IO (low-voltage side current) */
  };
  uint8_t i;
  uint32_t voltage_signal_mv;

  for (i = 0U; i < 4U; i++)
  {
    int32_t difference;

    adc_data.raw[i] = DCDC_ReadAdcChannel(channels[i]);
    if (filter_initialized == 0U)
    {
      adc_data.filtered[i] = adc_data.raw[i];
    }
    else
    {
      difference =
        (int32_t)adc_data.raw[i] - (int32_t)adc_data.filtered[i];
      adc_data.filtered[i] =
        (uint16_t)((int32_t)adc_data.filtered[i] +
                   difference / (1L << ADC_IIR_SHIFT));
    }
    adc_data.pin_mv[i] = DCDC_RawToPinMillivolts(adc_data.filtered[i]);
  }
  filter_initialized = 1U;

  adc_data.current_zero_raw[0] = current_zero_raw[0];
  adc_data.current_zero_raw[1] = current_zero_raw[1];
  if (voltage_nonlinear_enabled != 0U)
  {
    adc_data.voltage_mv[0] =
      DCDC_VoltageFromLut(adc_data.pin_mv[0], voltage1_lut_mv);
    adc_data.voltage_mv[1] =
      DCDC_VoltageFromLut(adc_data.pin_mv[2], voltage2_lut_mv);
  }
  else
  {
    voltage_signal_mv =
      (adc_data.pin_mv[0] > voltage_zero_mv[0])
        ? (adc_data.pin_mv[0] - voltage_zero_mv[0]) : 0UL;
    adc_data.voltage_mv[0] =
      (voltage_signal_mv * voltage_gain_permille[0]) / 1000UL;

    voltage_signal_mv =
      (adc_data.pin_mv[2] > voltage_zero_mv[1])
        ? (adc_data.pin_mv[2] - voltage_zero_mv[1]) : 0UL;
    adc_data.voltage_mv[1] =
      (voltage_signal_mv * voltage_gain_permille[1]) / 1000UL;
  }

  if (adc_data.voltage_mv[0] != 0UL)
  {
    adc_data.voltage_mv[0] += VOLTAGE_INPUT_OFFSET_MV;
  }
  if (adc_data.voltage_mv[1] > VOLTAGE_OUTPUT_CORRECTION_MV)
  {
    adc_data.voltage_mv[1] -= VOLTAGE_OUTPUT_CORRECTION_MV;
  }
  else
  {
    adc_data.voltage_mv[1] = 0UL;
  }

  if (current_sensing_enabled == 0U)
  {
    adc_data.current_delta_mv[0] = 0L;
    adc_data.current_delta_mv[1] = 0L;
    adc_data.current_ma[0] = 0L;
    adc_data.current_ma[1] = 0L;
    return;
  }

  adc_data.current_delta_mv[0] =
    (((int32_t)adc_data.filtered[1] - (int32_t)current_zero_raw[0]) *
     (int32_t)ADC_REFERENCE_MV) / (int32_t)ADC_FULL_SCALE;
  adc_data.current_delta_mv[1] =
    (((int32_t)adc_data.filtered[3] - (int32_t)current_zero_raw[1]) *
     (int32_t)ADC_REFERENCE_MV) / (int32_t)ADC_FULL_SCALE;

  for (i = 0U; i < 2U; i++)
  {
    uint8_t pin_index = (uint8_t)(i * 2U + 1U);

    if (adc_data.pin_mv[pin_index] <= current_zero_cutoff_mv[i])
    {
      adc_data.current_delta_mv[i] = 0L;
      adc_data.current_ma[i] = 0L;
    }
    else if (current_mv_per_amp[i] != 0UL)
    {
      adc_data.current_ma[i] =
        ((adc_data.current_delta_mv[i] * 1000L) /
         (int32_t)current_mv_per_amp[i]) *
        (int32_t)current_polarity[i];
    }
    else
    {
      adc_data.current_ma[i] = 0L;
    }
  }
}

static uint32_t DCDC_AbsSigned(int32_t value)
{
  return (value < 0) ? (uint32_t)(-value) : (uint32_t)value;
}

static void DCDC_Stop(const char *reason)
{
  DRIVER_DISABLE();
  TIM_CtrlPWMOutputs(TIM1, DISABLE);
  pwm_running = 0U;
  soft_target_mv = 0UL;
  voltage_integral = 0L;
  start_status = 0U;
  if (fault_latched != 0U)
  {
    RELAY_OFF();
    relay_state = 0U;
    printf("RELAY OFF (fault protection)\r\n");
  }
  if (reason != NULL)
  {
    printf("STOP: %s\r\n", reason);
  }
}

static void DCDC_Start(void)
{
  uint32_t zero_mv1;
  uint32_t zero_mv2;

  DCDC_UpdateAdc();
  zero_mv1 = DCDC_RawToPinMillivolts(current_zero_raw[0]);
  zero_mv2 = DCDC_RawToPinMillivolts(current_zero_raw[1]);

  if ((protection_enabled != 0U) && (fault_latched != 0U))
  {
    printf("REFUSED: fault active; use clear after removing fault\r\n");
    return;
  }

  if ((current_sensing_enabled != 0U) &&
      (protection_enabled != 0U) &&
      ((zero_mv1 > CURRENT_ZERO_MAX_MV) ||
       (zero_mv2 > CURRENT_ZERO_MAX_MV)))
  {
    printf("REFUSED: current zero unsafe: I1=%lumV I2=%lumV\r\n",
           (unsigned long)zero_mv1,
           (unsigned long)zero_mv2);
    return;
  }

  if ((current_sensing_enabled != 0U) &&
      (protection_enabled != 0U) &&
      (current_limit_ma != 0UL) &&
      ((DCDC_AbsSigned(adc_data.current_ma[0]) > current_limit_ma) ||
       (DCDC_AbsSigned(adc_data.current_ma[1]) > current_limit_ma)))
  {
    printf("REFUSED: current is not zero: I1=%ldmA I2=%ldmA limit=%lumA\r\n",
           (long)adc_data.current_ma[0],
           (long)adc_data.current_ma[1],
           (unsigned long)current_limit_ma);
    return;
  }

  if ((protection_enabled != 0U) &&
      (dcdc_mode == DCDC_MODE_BOOST) &&
      (adc_data.pin_mv[0] >=
       ((uint32_t)voltage1_lut_mv[VOLTAGE_LUT_POINTS - 1U] -
        VOLTAGE_LUT_GUARD_MV)))
  {
    printf("REFUSED: voltage calibration range exceeded on PA0\r\n");
    return;
  }

  if (closed_loop_enabled != 0U)
  {
    uint32_t input_mv = DCDC_GetInputVoltageMv();
    uint32_t output_mv = DCDC_GetOutputVoltageMv();

    if (protection_enabled != 0U)
    {
      uint32_t input_min_mv =
        (dcdc_mode == DCDC_MODE_BUCK) ? BUCK_INPUT_MIN_MV : BOOST_INPUT_MIN_MV;
      uint32_t ov_margin_mv =
        (dcdc_mode == DCDC_MODE_BUCK)
          ? BUCK_OVERVOLTAGE_MARGIN_MV : BOOST_OVERVOLTAGE_MARGIN_MV;

      if (input_mv < input_min_mv)
      {
        printf("REFUSED: %s input is only %lu.%03luV; need >=%luV\r\n",
               (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
               (unsigned long)(input_mv / 1000UL),
               (unsigned long)(input_mv % 1000UL),
               (unsigned long)(input_min_mv / 1000UL));
        return;
      }

      if (output_mv >= (target_mv + ov_margin_mv))
      {
        printf("REFUSED: output already above over-voltage limit\r\n");
        return;
      }

      if (dcdc_mode == DCDC_MODE_BOOST)
      {
        if (target_mv <= (input_mv + BOOST_TARGET_HEADROOM_MV))
        {
          printf("REFUSED: BOOST target must exceed input by at least %luV\r\n",
                 (unsigned long)(BOOST_TARGET_HEADROOM_MV / 1000UL));
          return;
        }
        if (output_mv > (input_mv + BOOST_PRECHARGE_MARGIN_MV))
        {
          printf("REFUSED: BOOST high-voltage output is precharged/external; reverse power risk\r\n");
          return;
        }
      }
    }

    if (dcdc_mode == DCDC_MODE_BOOST)
    {
      soft_target_mv = input_mv;
      duty_permille = BOOST_DUTY_MIN_PERMILLE;
    }
    else
    {
      soft_target_mv = 0UL;
      duty_permille = BUCK_DUTY_MIN_PERMILLE;
    }
    voltage_integral = 0L;
  }

  DCDC_ApplyDuty();
  TIM_ClearFlag(TIM1, TIM_FLAG_Update);
  TIM_CtrlPWMOutputs(TIM1, ENABLE);
  delay_us(10U);
  DRIVER_ENABLE();
  pwm_running = 1U;
  start_status = 1U;
  printf("PWM started\r\n");
}

static void DCDC_RunVoltageLoop(void)
{
  uint32_t input_mv;
  uint32_t output_mv;
  uint32_t input_min_mv;
  uint32_t ov_margin_mv;
  uint32_t soft_step_mv;
  uint32_t feedforward_permille;
  uint16_t duty_min_permille;
  uint16_t duty_max_permille;
  int32_t kp_divisor;
  int32_t ki_divisor;
  int32_t integral_limit;
  int32_t error_mv;
  int32_t candidate_integral;
  int32_t unclamped_command;
  int32_t command_permille;

  if ((pwm_running == 0U) ||
      (closed_loop_enabled == 0U))
  {
    return;
  }

  input_mv = DCDC_GetInputVoltageMv();
  output_mv = DCDC_GetOutputVoltageMv();
  if (dcdc_mode == DCDC_MODE_BUCK)
  {
    input_min_mv = BUCK_INPUT_MIN_MV;
    ov_margin_mv = BUCK_OVERVOLTAGE_MARGIN_MV;
    soft_step_mv = BUCK_SOFTSTART_STEP_MV;
    duty_min_permille = BUCK_DUTY_MIN_PERMILLE;
    duty_max_permille = BUCK_DUTY_MAX_PERMILLE;
    kp_divisor = BUCK_KP_DIVISOR;
    ki_divisor = BUCK_KI_DIVISOR;
    integral_limit = BUCK_INTEGRAL_LIMIT;
  }
  else
  {
    input_min_mv = BOOST_INPUT_MIN_MV;
    ov_margin_mv = BOOST_OVERVOLTAGE_MARGIN_MV;
    soft_step_mv = BOOST_SOFTSTART_STEP_MV;
    duty_min_permille = BOOST_DUTY_MIN_PERMILLE;
    duty_max_permille = BOOST_DUTY_MAX_PERMILLE;
    kp_divisor = BOOST_KP_DIVISOR;
    ki_divisor = BOOST_KI_DIVISOR;
    integral_limit = BOOST_INTEGRAL_LIMIT;
  }

  if ((protection_enabled != 0U) &&
      (output_mv >= (target_mv + ov_margin_mv)))
  {
    fault_latched = 1U;
    protect_status = 1U;
    DCDC_Stop((dcdc_mode == DCDC_MODE_BUCK)
                ? "BUCK output over-voltage" : "BOOST output over-voltage");
    return;
  }

  if (soft_target_mv < target_mv)
  {
    soft_target_mv += soft_step_mv;
    if (soft_target_mv > target_mv)
    {
      soft_target_mv = target_mv;
    }
  }

  if (input_mv < input_min_mv)
  {
    if (protection_enabled != 0U)
    {
      fault_latched = 1U;
      protect_status = 1U;
      DCDC_Stop((dcdc_mode == DCDC_MODE_BUCK)
                  ? "BUCK input under-voltage" : "BOOST input under-voltage");
    }
    return;
  }

  if (dcdc_mode == DCDC_MODE_BUCK)
  {
    feedforward_permille = (soft_target_mv * 1000UL) / input_mv;
  }
  else
  {
    if (soft_target_mv <= input_mv)
    {
      feedforward_permille = 0UL;
    }
    else
    {
      feedforward_permille =
        1000UL - ((input_mv * 1000UL) / soft_target_mv);
    }
  }
  error_mv = (int32_t)soft_target_mv - (int32_t)output_mv;

  candidate_integral =
    DCDC_ClampIntegral(voltage_integral + error_mv, integral_limit);
  unclamped_command =
    (int32_t)feedforward_permille +
    (error_mv / kp_divisor) +
    (candidate_integral / ki_divisor);
  command_permille = unclamped_command;

  if (command_permille < (int32_t)duty_min_permille)
  {
    command_permille = (int32_t)duty_min_permille;
    if (error_mv >= 0L)
    {
      voltage_integral = candidate_integral;
    }
  }
  else if (command_permille > (int32_t)duty_max_permille)
  {
    command_permille = (int32_t)duty_max_permille;
    if (error_mv <= 0L)
    {
      voltage_integral = candidate_integral;
    }
  }
  else
  {
    voltage_integral = candidate_integral;
  }

  duty_permille = (uint16_t)command_permille;
  DCDC_ApplyDuty();
}

static void DCDC_CheckSamplingProtection(void)
{
  if ((pwm_running == 0U) ||
      (protection_enabled == 0U))
  {
    return;
  }

  if ((dcdc_mode == DCDC_MODE_BOOST) &&
      (adc_data.pin_mv[0] >=
       ((uint32_t)voltage1_lut_mv[VOLTAGE_LUT_POINTS - 1U] -
        VOLTAGE_LUT_GUARD_MV)))
  {
    fault_latched = 1U;
    protect_status = 1U;
    DCDC_Stop("voltage calibration range exceeded");
    return;
  }

  if ((adc_data.pin_mv[1] >= CURRENT_ADC_RAIL_HIGH_MV) ||
      (adc_data.pin_mv[3] >= CURRENT_ADC_RAIL_HIGH_MV))
  {
    fault_latched = 1U;
    protect_status = 1U;
    DCDC_Stop("current ADC reached rail");
  }
  else if ((current_sensing_enabled != 0U) &&
           (current_limit_ma != 0UL) &&
           ((DCDC_AbsSigned(adc_data.current_ma[0]) > current_limit_ma) ||
            (DCDC_AbsSigned(adc_data.current_ma[1]) > current_limit_ma)))
  {
    fault_latched = 1U;
    protect_status = 1U;
    DCDC_Stop("software over-current threshold");
  }
}

static void DCDC_SetFrequency(uint32_t frequency_hz)
{
  uint16_t new_period;

  if (frequency_hz < DCDC_MIN_FREQ_HZ)
  {
    frequency_hz = DCDC_MIN_FREQ_HZ;
  }
  if (frequency_hz > DCDC_MAX_FREQ_HZ)
  {
    frequency_hz = DCDC_MAX_FREQ_HZ;
  }

  new_period = DCDC_GetTimerPeriod(frequency_hz);
  pwm_frequency_hz = frequency_hz;
  TIM_SetAutoreload(TIM1, new_period);
  TIM_SetCounter(TIM1, 0U);
  DCDC_ApplyDuty();
}

static void DCDC_SetDuty(uint16_t new_duty_permille)
{
  if (new_duty_permille < DCDC_MIN_DUTY_PERMILLE)
  {
    new_duty_permille = DCDC_MIN_DUTY_PERMILLE;
  }
  if (new_duty_permille > DCDC_MAX_DUTY_PERMILLE)
  {
    new_duty_permille = DCDC_MAX_DUTY_PERMILLE;
  }
  duty_permille = new_duty_permille;
  DCDC_ApplyDuty();
}

static void DCDC_UartLinePace(void)
{
  while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET)
  {
  }
  delay_ms(2U);
}

static void DCDC_PrintData(void)
{
  DCDC_UpdateAdc();
  printf("D,%s,%s,%lu,%u.%u,%s,%u,%s,%lu.%03lu,%lu.%03lu,%lu.%03lu,%lu.%03lu,%lu.%03lu,%ld,%lu.%03lu,%ld,%s\r\n",
         (pwm_running != 0U) ? "RUN" : "STOP",
         (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
         (unsigned long)(pwm_frequency_hz / 1000UL),
         duty_permille / 10U,
         duty_permille % 10U,
         (protection_enabled != 0U) ? "ON" : "OFF",
         (unsigned int)fault_latched,
         (relay_state != 0U) ? "ON" : "OFF",
         (unsigned long)(DCDC_GetInputVoltageMv() / 1000UL),
         (unsigned long)(DCDC_GetInputVoltageMv() % 1000UL),
         (unsigned long)(DCDC_GetOutputVoltageMv() / 1000UL),
         (unsigned long)(DCDC_GetOutputVoltageMv() % 1000UL),
         (unsigned long)(target_mv / 1000UL),
         (unsigned long)(target_mv % 1000UL),
         (unsigned long)(soft_target_mv / 1000UL),
         (unsigned long)(soft_target_mv % 1000UL),
         (unsigned long)(adc_data.voltage_mv[0] / 1000UL),
         (unsigned long)(adc_data.voltage_mv[0] % 1000UL),
         (long)adc_data.current_ma[0],
         (unsigned long)(adc_data.voltage_mv[1] / 1000UL),
         (unsigned long)(adc_data.voltage_mv[1] % 1000UL),
         (long)adc_data.current_ma[1],
         (current_sensing_enabled != 0U) ? "ON" : "OFF");
}

static void DCDC_PrintStatus(void)
{
  DCDC_UpdateAdc();
  printf("\r\n------ DC-DC STATUS ------\r\n");
  DCDC_UartLinePace();
  printf("state=%s mode=%s freq=%luHz duty=%u.%u%% protect=%s fault=%u relay=%s\r\n",
         (pwm_running != 0U) ? "RUN" : "STOP",
         (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
         (unsigned long)pwm_frequency_hz,
         duty_permille / 10U,
         duty_permille % 10U,
         (protection_enabled != 0U) ? "ON" : "OFF",
         (unsigned int)fault_latched,
         (relay_state != 0U) ? "ON" : "OFF");
  DCDC_UartLinePace();
  printf("loop=%s Vin=%lu.%03luV Vout=%lu.%03luV target=%lu.%03luV ramp=%lu.%03luV\r\n",
         (closed_loop_enabled != 0U) ? "ON" : "OFF",
         (unsigned long)(DCDC_GetInputVoltageMv() / 1000UL),
         (unsigned long)(DCDC_GetInputVoltageMv() % 1000UL),
         (unsigned long)(DCDC_GetOutputVoltageMv() / 1000UL),
         (unsigned long)(DCDC_GetOutputVoltageMv() % 1000UL),
         (unsigned long)(target_mv / 1000UL),
         (unsigned long)(target_mv % 1000UL),
         (unsigned long)(soft_target_mv / 1000UL),
         (unsigned long)(soft_target_mv % 1000UL));
  DCDC_UartLinePace();
  printf("M1-V: %lu.%03luV  M1-I: %ldmA  M2-V: %lu.%03luV  M2-I: %ldmA\r\n",
         (unsigned long)(adc_data.voltage_mv[0] / 1000UL),
         (unsigned long)(adc_data.voltage_mv[0] % 1000UL),
         (long)adc_data.current_ma[0],
         (unsigned long)(adc_data.voltage_mv[1] / 1000UL),
         (unsigned long)(adc_data.voltage_mv[1] % 1000UL),
         (long)adc_data.current_ma[1]);
  DCDC_UartLinePace();
  printf("--------------------------\r\n");
  DCDC_UartLinePace();
}

static void DCDC_PrintHelp(void)
{
  printf("\r\nSTM32F407 DC-DC commands (115200 8N1):\r\n");
  DCDC_UartLinePace();
  printf("End with CR/LF/CRLF/';' or wait 80ms\r\n");
  DCDC_UartLinePace();
  printf("help | adc | status | start | stop\r\n");
  DCDC_UartLinePace();
  printf("mode buck | mode boost\r\n");
  DCDC_UartLinePace();
  printf("target <V> | loop on/off (range depends on mode)\r\n");
  DCDC_UartLinePace();
  printf("duty 5..95 | freq 20..200 | ilim 0..20000\r\n");
  DCDC_UartLinePace();
  printf("zero | clear | protect on | protect off\r\n");
  DCDC_UartLinePace();
  printf("current on | current off\r\n");
  DCDC_UartLinePace();
  printf("relay on | relay off | reset\r\n");
  DCDC_UartLinePace();
  printf("cal v1 <mV> | cal v2 <mV>\r\n");
  DCDC_UartLinePace();
  printf("cal vz1 <mV> | cal vz2 <mV>\r\n");
  DCDC_UartLinePace();
  printf("cal curve on/off | cal show\r\n");
  DCDC_UartLinePace();
  printf("cal i1 <mA> | cal i2 <mA>\r\n\r\n");
  DCDC_UartLinePace();
}

static void DCDC_NormalizeCommand(char *line)
{
  size_t read_index = 0U;
  size_t write_index = 0U;
  uint8_t pending_space = 0U;
  char character;

  while ((line[read_index] == ' ') || (line[read_index] == '\t'))
  {
    read_index++;
  }

  while (line[read_index] != '\0')
  {
    character = line[read_index++];
    if ((character == ' ') || (character == '\t'))
    {
      if (write_index != 0U)
      {
        pending_space = 1U;
      }
      continue;
    }

    if (pending_space != 0U)
    {
      line[write_index++] = ' ';
      pending_space = 0U;
    }
    if ((character >= 'A') && (character <= 'Z'))
    {
      character = (char)(character - 'A' + 'a');
    }
    line[write_index++] = character;
  }
  line[write_index] = '\0';
}

static void DCDC_ProcessCommand(char *line)
{
  uint32_t value;
  int32_t signed_value;

  DCDC_NormalizeCommand(line);
  if (line[0] == '\0')
  {
    return;
  }

  if ((strcmp(line, "help") == 0) || (strcmp(line, "?") == 0))
  {
    DCDC_PrintHelp();
  }
  else if (strcmp(line, "status") == 0)
  {
    DCDC_PrintStatus();
  }
  else if (strcmp(line, "adc") == 0)
  {
    DCDC_PrintData();
  }
  else if (strcmp(line, "start") == 0)
  {
    DCDC_Start();
  }
  else if (strcmp(line, "stop") == 0)
  {
    DCDC_Stop("command");
  }
  else if (strcmp(line, "mode buck") == 0)
  {
    if (pwm_running != 0U)
    {
      DCDC_Stop("mode change");
    }
    dcdc_mode = DCDC_MODE_BUCK;
    target_mv = BUCK_TARGET_DEFAULT_MV;
    soft_target_mv = 0UL;
    voltage_integral = 0L;
    DCDC_ApplyDuty();
    printf("mode=BUCK target=%luV input=PA0 output=PA2\r\n",
           (unsigned long)(target_mv / 1000UL));
  }
  else if (strcmp(line, "mode boost") == 0)
  {
    if (pwm_running != 0U)
    {
      DCDC_Stop("mode change");
    }
    dcdc_mode = DCDC_MODE_BOOST;
    target_mv = BOOST_TARGET_DEFAULT_MV;
    soft_target_mv = 0UL;
    voltage_integral = 0L;
    DCDC_ApplyDuty();
    printf("mode=BOOST target=%luV input=PA2 output=PA0\r\n",
           (unsigned long)(target_mv / 1000UL));
  }
  else if (strncmp(line, "duty ", 5U) == 0)
  {
    if (closed_loop_enabled != 0U)
    {
      printf("REFUSED: use 'loop off' before manual duty\r\n");
    }
    else
    {
      value = (uint32_t)atoi(&line[5]);
      DCDC_SetDuty((uint16_t)(value * 10UL));
      printf("duty=%u.%u%%\r\n",
             duty_permille / 10U,
             duty_permille % 10U);
    }
  }
  else if (strncmp(line, "target ", 7U) == 0)
  {
    uint32_t minimum_mv;
    uint32_t maximum_mv;

    value = (uint32_t)atoi(&line[7]) * 1000UL;
    minimum_mv = (dcdc_mode == DCDC_MODE_BUCK)
                   ? BUCK_TARGET_MIN_MV : BOOST_TARGET_MIN_MV;
    maximum_mv = (dcdc_mode == DCDC_MODE_BUCK)
                   ? BUCK_TARGET_MAX_MV : BOOST_TARGET_MAX_MV;
    if ((value < minimum_mv) || (value > maximum_mv))
    {
      printf("REFUSED: %s target range is %lu..%luV\r\n",
             (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
             (unsigned long)(minimum_mv / 1000UL),
             (unsigned long)(maximum_mv / 1000UL));
    }
    else
    {
      target_mv = value;
      if (soft_target_mv > target_mv)
      {
        soft_target_mv = target_mv;
      }
      printf("%s target=%lu.%03luV\r\n",
             (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
             (unsigned long)(target_mv / 1000UL),
             (unsigned long)(target_mv % 1000UL));
    }
  }
  else if (strcmp(line, "loop on") == 0)
  {
    closed_loop_enabled = 1U;
    voltage_integral = 0L;
    if (pwm_running != 0U)
    {
      soft_target_mv = DCDC_GetOutputVoltageMv();
      if ((dcdc_mode == DCDC_MODE_BOOST) &&
          (soft_target_mv < DCDC_GetInputVoltageMv()))
      {
        soft_target_mv = DCDC_GetInputVoltageMv();
      }
    }
    printf("%s voltage loop=ON target=%lu.%03luV\r\n",
           (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BOOST",
           (unsigned long)(target_mv / 1000UL),
           (unsigned long)(target_mv % 1000UL));
  }
  else if (strcmp(line, "loop off") == 0)
  {
    closed_loop_enabled = 0U;
    voltage_integral = 0L;
    printf("WARNING: voltage loop=OFF, duty is manual\r\n");
  }
  else if (strncmp(line, "freq ", 5U) == 0)
  {
    value = (uint32_t)atoi(&line[5]);
    DCDC_SetFrequency(value * 1000UL);
    printf("freq=%luHz\r\n", (unsigned long)pwm_frequency_hz);
  }
  else if (strcmp(line, "zero") == 0)
  {
    if (current_sensing_enabled == 0U)
    {
      printf("REFUSED: current sensing is OFF; use 'current on'\r\n");
    }
    else if (pwm_running != 0U)
    {
      printf("REFUSED: stop PWM before zero calibration\r\n");
    }
    else
    {
      DCDC_CalibrateCurrentZero();
      DCDC_UpdateAdc();
      printf("I1 zero=%u/%lumV, I2 zero=%u/%lumV\r\n",
             current_zero_raw[0],
             (unsigned long)DCDC_RawToPinMillivolts(current_zero_raw[0]),
             current_zero_raw[1],
             (unsigned long)DCDC_RawToPinMillivolts(current_zero_raw[1]));
    }
  }
  else if (strncmp(line, "ilim ", 5U) == 0)
  {
    value = (uint32_t)atoi(&line[5]);
    if (value > 20000UL)
    {
      value = 20000UL;
    }
    current_limit_ma = value;
    printf("software current limit=%lumA (%s)\r\n",
           (unsigned long)current_limit_ma,
           (current_sensing_enabled != 0U) ? "ACTIVE" : "INACTIVE");
  }
  else if (strcmp(line, "current on") == 0)
  {
    if (pwm_running != 0U)
    {
      printf("REFUSED: stop PWM before enabling current sensing\r\n");
    }
    else
    {
      DCDC_CalibrateCurrentZero();
      current_sensing_enabled = 1U;
      DCDC_UpdateAdc();
      printf("current sensing=ON; current protection=ACTIVE\r\n");
      printf("I1 zero=%lumV I2 zero=%lumV\r\n",
             (unsigned long)DCDC_RawToPinMillivolts(current_zero_raw[0]),
             (unsigned long)DCDC_RawToPinMillivolts(current_zero_raw[1]));
    }
  }
  else if (strcmp(line, "current off") == 0)
  {
    if (pwm_running != 0U)
    {
      printf("REFUSED: stop PWM before disabling current sensing\r\n");
    }
    else
    {
      current_sensing_enabled = 0U;
      DCDC_UpdateAdc();
      printf("current sensing=OFF; current protection=RAW-RAIL ONLY\r\n");
    }
  }
  else if (strcmp(line, "cal curve on") == 0)
  {
    voltage_nonlinear_enabled = 1U;
    DCDC_UpdateAdc();
    printf("voltage calibration=61-POINT LUT\r\n");
  }
  else if (strcmp(line, "cal curve off") == 0)
  {
    voltage_nonlinear_enabled = 0U;
    DCDC_UpdateAdc();
    printf("WARNING: voltage calibration=LINEAR\r\n");
  }
  else if (strncmp(line, "cal v1 ", 7U) == 0)
  {
    uint32_t signal_mv;

    value = (uint32_t)atoi(&line[7]);
    DCDC_UpdateAdc();
    signal_mv =
      (adc_data.pin_mv[0] > voltage_zero_mv[0])
        ? (adc_data.pin_mv[0] - voltage_zero_mv[0]) : 0UL;
    if ((value == 0UL) || (signal_mv < 10UL))
    {
      printf("REFUSED: known voltage or PA0 reading is invalid\r\n");
    }
    else
    {
      voltage_gain_permille[0] = (value * 1000UL) / signal_mv;
      printf("V1 legacy linear gain=%lu permille; use 'cal curve off' to apply\r\n",
             (unsigned long)voltage_gain_permille[0]);
    }
  }
  else if (strncmp(line, "cal v2 ", 7U) == 0)
  {
    uint32_t signal_mv;

    value = (uint32_t)atoi(&line[7]);
    DCDC_UpdateAdc();
    signal_mv =
      (adc_data.pin_mv[2] > voltage_zero_mv[1])
        ? (adc_data.pin_mv[2] - voltage_zero_mv[1]) : 0UL;
    if ((value == 0UL) || (signal_mv < 10UL))
    {
      printf("REFUSED: known voltage or PA2 reading is invalid\r\n");
    }
    else
    {
      voltage_gain_permille[1] = (value * 1000UL) / signal_mv;
      printf("V2 legacy linear gain=%lu permille; use 'cal curve off' to apply\r\n",
             (unsigned long)voltage_gain_permille[1]);
    }
  }
  else if (strncmp(line, "cal vz1 ", 8U) == 0)
  {
    value = (uint32_t)atoi(&line[8]);
    if (value > 500UL)
    {
      printf("REFUSED: V1 zero must be 0..500mV\r\n");
    }
    else
    {
      voltage_zero_mv[0] = value;
      printf("V1 zero=%lumV\r\n", (unsigned long)voltage_zero_mv[0]);
    }
  }
  else if (strncmp(line, "cal vz2 ", 8U) == 0)
  {
    value = (uint32_t)atoi(&line[8]);
    if (value > 500UL)
    {
      printf("REFUSED: V2 zero must be 0..500mV\r\n");
    }
    else
    {
      voltage_zero_mv[1] = value;
      printf("V2 zero=%lumV\r\n", (unsigned long)voltage_zero_mv[1]);
    }
  }
  else if (strncmp(line, "cal i1 ", 7U) == 0)
  {
    signed_value = (int32_t)atoi(&line[7]);
    DCDC_UpdateAdc();
    if ((signed_value == 0L) || (adc_data.current_delta_mv[0] == 0L))
    {
      printf("REFUSED: known current or PA1 delta is zero\r\n");
    }
    else
    {
      current_mv_per_amp[0] =
        (DCDC_AbsSigned(adc_data.current_delta_mv[0]) * 1000UL) /
        DCDC_AbsSigned(signed_value);
      current_polarity[0] =
        (((adc_data.current_delta_mv[0] < 0L) &&
          (signed_value < 0L)) ||
         ((adc_data.current_delta_mv[0] > 0L) &&
          (signed_value > 0L))) ? 1 : -1;
      printf("I1 sensitivity=%lumV/A polarity=%d\r\n",
             (unsigned long)current_mv_per_amp[0],
             (int)current_polarity[0]);
    }
  }
  else if (strncmp(line, "cal i2 ", 7U) == 0)
  {
    signed_value = (int32_t)atoi(&line[7]);
    DCDC_UpdateAdc();
    if ((signed_value == 0L) || (adc_data.current_delta_mv[1] == 0L))
    {
      printf("REFUSED: known current or PA3 delta is zero\r\n");
    }
    else
    {
      current_mv_per_amp[1] =
        (DCDC_AbsSigned(adc_data.current_delta_mv[1]) * 1000UL) /
        DCDC_AbsSigned(signed_value);
      current_polarity[1] =
        (((adc_data.current_delta_mv[1] < 0L) &&
          (signed_value < 0L)) ||
         ((adc_data.current_delta_mv[1] > 0L) &&
          (signed_value > 0L))) ? 1 : -1;
      printf("I2 sensitivity=%lumV/A polarity=%d\r\n",
             (unsigned long)current_mv_per_amp[1],
             (int)current_polarity[1]);
    }
  }
  else if (strcmp(line, "cal show") == 0)
  {
    printf("curve=%s; V1 gain=%lu zero=%lumV; V2 gain=%lu zero=%lumV; "
           "I1=%lu(p%d) I2=%lu(p%d) mV/A\r\n",
           (voltage_nonlinear_enabled != 0U) ? "LUT61" : "LINEAR",
           (unsigned long)voltage_gain_permille[0],
           (unsigned long)voltage_zero_mv[0],
           (unsigned long)voltage_gain_permille[1],
           (unsigned long)voltage_zero_mv[1],
           (unsigned long)current_mv_per_amp[0],
           (int)current_polarity[0],
           (unsigned long)current_mv_per_amp[1],
           (int)current_polarity[1]);
  }
  else if (strcmp(line, "protect on") == 0)
  {
    protection_enabled = 1U;
    printf("protection=ON\r\n");
  }
  else if (strcmp(line, "protect off") == 0)
  {
    protection_enabled = 0U;
    printf("WARNING: protection=OFF\r\n");
  }
  else if (strcmp(line, "relay on") == 0)
  {
    RELAY_ON();
    relay_state = 1U;
    printf("relay=ON\r\n");
  }
  else if (strcmp(line, "relay off") == 0)
  {
    RELAY_OFF();
    relay_state = 0U;
    printf("relay=OFF\r\n");
  }
  else if (strcmp(line, "reset") == 0)
  {
    printf("System reset...\r\n");
    DCDC_UartLinePace();
    NVIC_SystemReset();
  }
  else if (strcmp(line, "clear") == 0)
  {
    if (pwm_running != 0U)
    {
      printf("REFUSED: stop PWM first\r\n");
    }
    else
    {
      fault_latched = 0U;
      protect_status = 0U;
      printf("fault cleared\r\n");
    }
  }
  else
  {
    printf("unknown command: %s\r\n", line);
  }
}

static void DCDC_PollSerial(void)
{
  static uint16_t previous_length;
  static uint16_t idle_time_ms;
  uint16_t state;
  uint16_t length;
  uint16_t i;
  uint8_t command_ready;
  char line[USART_REC_LEN];

  state = USART_RX_STA;
  length = state & 0x3FFFU;
  command_ready = ((state & 0x8000U) != 0U) ? 1U : 0U;

  if (length == 0U)
  {
    previous_length = 0U;
    idle_time_ms = 0U;
    return;
  }

  if (length != previous_length)
  {
    previous_length = length;
    idle_time_ms = 0U;
  }
  else if (idle_time_ms < SERIAL_IDLE_EXECUTE_MS)
  {
    idle_time_ms++;
  }

  if ((command_ready == 0U) && (idle_time_ms < SERIAL_IDLE_EXECUTE_MS))
  {
    return;
  }

  USART_ITConfig(USART1, USART_IT_RXNE, DISABLE);
  state = USART_RX_STA;
  length = state & 0x3FFFU;
  if (length >= USART_REC_LEN)
  {
    length = USART_REC_LEN - 1U;
  }
  for (i = 0U; i < length; i++)
  {
    line[i] = (char)USART_RX_BUF[i];
  }
  line[length] = '\0';
  USART_RX_STA = 0U;
  USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

  previous_length = 0U;
  idle_time_ms = 0U;
  DCDC_NormalizeCommand(line);
  if (line[0] == '\0')
  {
    return;
  }
  printf("\r\n> %s\r\n", line);
  DCDC_ProcessCommand(line);
  printf("> ");
}

static void DCDC_OledWriteLine(uint8_t page, const char *text)
{
  char padded[17];
  size_t length;

  memset(padded, ' ', 16U);
  padded[16] = '\0';
  length = strlen(text);
  if (length > 16U)
  {
    length = 16U;
  }
  memcpy(padded, text, length);
  OLED_ShowString(0U, page, padded, 16U);
}

static void DCDC_FormatMeasurementLine(char label,
                                       uint32_t voltage_mv,
                                       int32_t current_ma,
                                       char *line,
                                       size_t line_size)
{
  uint32_t current_abs;
  char sign;

  if (voltage_mv > 99999UL)
  {
    voltage_mv = 99999UL;
  }
  current_abs = DCDC_AbsSigned(current_ma);
  if (current_abs > 9999UL)
  {
    current_abs = 9999UL;
  }
  sign = (current_ma < 0L) ? '-' : '+';

  (void)snprintf(line,
                 line_size,
                 "%c:%02lu.%02luV %c%lu.%02luA",
                 label,
                 (unsigned long)(voltage_mv / 1000UL),
                 (unsigned long)((voltage_mv % 1000UL) / 10UL),
                 sign,
                 (unsigned long)(current_abs / 1000UL),
                 (unsigned long)((current_abs % 1000UL) / 10UL));
}

static void DCDC_UpdateOled(void)
{
  char line[24];
  uint32_t input_voltage_mv;
  uint32_t output_voltage_mv;
  int32_t input_current_ma;
  int32_t output_current_ma;

  if (dcdc_mode == DCDC_MODE_BUCK)
  {
    input_voltage_mv = adc_data.voltage_mv[0];
    input_current_ma = adc_data.current_ma[0];
    output_voltage_mv = adc_data.voltage_mv[1];
    output_current_ma = adc_data.current_ma[1];
  }
  else
  {
    input_voltage_mv = adc_data.voltage_mv[1];
    input_current_ma = adc_data.current_ma[1];
    output_voltage_mv = adc_data.voltage_mv[0];
    output_current_ma = adc_data.current_ma[0];
  }

  DCDC_FormatMeasurementLine('I',
                             input_voltage_mv,
                             input_current_ma,
                             line,
                             sizeof(line));
  DCDC_OledWriteLine(0U, line);

  DCDC_FormatMeasurementLine('O',
                             output_voltage_mv,
                             output_current_ma,
                             line,
                             sizeof(line));
  DCDC_OledWriteLine(2U, line);

  (void)snprintf(line,
                 sizeof(line),
                 "%s T%02lu D%02u.%u",
                 (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BST ",
                 (unsigned long)(target_mv / 1000UL),
                 duty_permille / 10U,
                 duty_permille % 10U);
  DCDC_OledWriteLine(4U, line);

  (void)snprintf(line,
                 sizeof(line),
                 "%s R:%s F:%u",
                 (pwm_running != 0U) ? "RUN " : "STOP",
                 (relay_state != 0U) ? "ON" : "OF",
                 (unsigned int)fault_latched);
  DCDC_OledWriteLine(6U, line);
}

static uint8_t oled_line_index = 0U;

static void DCDC_UpdateOledLine(void)
{
  char line[24];
  uint32_t input_voltage_mv;
  uint32_t output_voltage_mv;
  int32_t input_current_ma;
  int32_t output_current_ma;
  static const uint8_t pages[4] = {0U, 2U, 4U, 6U};

  if (dcdc_mode == DCDC_MODE_BUCK)
  {
    input_voltage_mv = adc_data.voltage_mv[0];
    input_current_ma = adc_data.current_ma[0];
    output_voltage_mv = adc_data.voltage_mv[1];
    output_current_ma = adc_data.current_ma[1];
  }
  else
  {
    input_voltage_mv = adc_data.voltage_mv[1];
    input_current_ma = adc_data.current_ma[1];
    output_voltage_mv = adc_data.voltage_mv[0];
    output_current_ma = adc_data.current_ma[0];
  }

  switch (oled_line_index)
  {
  case 0U:
    DCDC_FormatMeasurementLine('I',
                               input_voltage_mv,
                               input_current_ma,
                               line,
                               sizeof(line));
    break;
  case 1U:
    DCDC_FormatMeasurementLine('O',
                               output_voltage_mv,
                               output_current_ma,
                               line,
                               sizeof(line));
    break;
  case 2U:
    (void)snprintf(line,
                   sizeof(line),
                   "%s T%02lu D%02u.%u",
                   (dcdc_mode == DCDC_MODE_BUCK) ? "BUCK" : "BST ",
                   (unsigned long)(target_mv / 1000UL),
                   duty_permille / 10U,
                   duty_permille % 10U);
    break;
  case 3U:
    (void)snprintf(line,
                   sizeof(line),
                   "%s R:%s F:%u",
                   (pwm_running != 0U) ? "RUN " : "STOP",
                   (relay_state != 0U) ? "ON" : "OF",
                   (unsigned int)fault_latched);
    break;
  default:
    return;
  }

  DCDC_OledWriteLine(pages[oled_line_index], line);
  oled_line_index++;
  if (oled_line_index >= 4U)
  {
    oled_line_index = 0U;
  }
}

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t pin;
  uint8_t previous_pressed;
  uint8_t stable_count;
  uint8_t triggered;
} ButtonState;

static ButtonState buttons[4] =
{
  { KEY1_PORT, KEY1_PIN, 0U, 0U, 0U },
  { KEY2_PORT, KEY2_PIN, 0U, 0U, 0U },
  { KEY3_PORT, KEY3_PIN, 0U, 0U, 0U },
  { KEY4_PORT, KEY4_PIN, 0U, 0U, 0U }
};

static void DCDC_PollButtons(void)
{
  uint8_t i;
  uint8_t pressed;

  for (i = 0U; i < 4U; i++)
  {
    pressed =
      (GPIO_ReadInputDataBit(buttons[i].port, buttons[i].pin) == Bit_RESET)
        ? 1U : 0U;

    if (pressed == buttons[i].previous_pressed)
    {
      if (buttons[i].stable_count < 30U)
      {
        buttons[i].stable_count++;
      }
    }
    else
    {
      buttons[i].previous_pressed = pressed;
      buttons[i].stable_count = 0U;
    }

    if ((pressed != 0U) && (buttons[i].stable_count == 20U))
    {
      buttons[i].stable_count++;
      buttons[i].triggered = 1U;
    }
  }

  for (i = 0U; i < 4U; i++)
  {
    if (buttons[i].triggered != 0U)
    {
      buttons[i].triggered = 0U;
      switch (i)
      {
      case 0U:
        if (pwm_running != 0U)
        {
          DCDC_Stop("button K1");
        }
        else
        {
          if (fault_latched != 0U)
          {
            fault_latched = 0U;
            protect_status = 0U;
            printf("K1: fault cleared before start\r\n");
          }
          DCDC_Start();
        }
        break;
      case 1U:
        if (pwm_running != 0U)
        {
          printf("K2: stop PWM before clearing fault\r\n");
        }
        else
        {
          fault_latched = 0U;
          protect_status = 0U;
          printf("K2: fault cleared\r\n");
        }
        break;
      case 2U:
        if (relay_state != 0U)
        {
          RELAY_OFF();
          relay_state = 0U;
          printf("K3: relay OFF\r\n");
        }
        else
        {
          RELAY_ON();
          relay_state = 1U;
          printf("K3: relay ON\r\n");
        }
        break;
      case 3U:
        printf("K4: system reset...\r\n");
        DCDC_UartLinePace();
        NVIC_SystemReset();
        break;
      default:
        break;
      }
    }
  }
}

int main(void)
{
  uint16_t telemetry_counter = 0U;
  uint16_t oled_counter = 0U;

  NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
  delay_init();
  DCDC_GpioInit();
  DCDC_PwmInit();
  DCDC_AdcInit();
  uart_init(115200U);
  printf("\r\nSTM32F407VGT6 bidirectional DC-DC debugger\r\n");
  printf("Initializing OLED (PB7=SDA, PB8=SCL)...\r\n");
  DCDC_UartLinePace();
  OLED_Init();
  OLED_Clear();
  delay_ms(20U);
  printf("OLED init done.\r\n");
  DCDC_UartLinePace();
  if (current_sensing_enabled != 0U)
  {
    DCDC_CalibrateCurrentZero();
  }
  DCDC_UpdateAdc();

  DCDC_Stop(NULL);
  printf("\r\nSTM32F407VGT6 bidirectional DC-DC debugger\r\n");
  printf("Power outputs are DISABLED after reset.\r\n");
  printf("M1 VO/IO->PA0/PA1; M2 VO/IO->PA2/PA3; all grounds common\r\n");
  printf("PWM: PE9=CH1 PE8=CH1N; DIS=PB1; Relay=PD15\r\n");
  printf("Keys: K1=PD1 K2=PD0 K3=PD4 K4=PD7\r\n");
  printf("Default BOOST mapping: input=PA2/M2, output=PA0/M1, target=%luV\r\n",
         (unsigned long)(target_mv / 1000UL));
  printf("Current sensing=%s; current protection=%s\r\n",
         (current_sensing_enabled != 0U) ? "ON" : "OFF",
         (current_sensing_enabled != 0U) ? "ACTIVE" : "RAW-RAIL ONLY");
  printf("Type 'help' for commands; type 'adc' for measurements.\r\n");
  DCDC_UartLinePace();
  printf("> ");
  DCDC_UpdateOled();

  while (1)
  {
    DCDC_PollSerial();
    DCDC_PollButtons();

    telemetry_counter++;
    if (telemetry_counter >= 5U)
    {
      telemetry_counter = 0U;
      DCDC_UpdateAdc();
      DCDC_CheckSamplingProtection();
      DCDC_RunVoltageLoop();
    }
    oled_counter++;
    if (oled_counter >= 50U)
    {
      oled_counter = 0U;
      DCDC_UpdateOledLine();
    }
    delay_ms(1U);
  }
}
