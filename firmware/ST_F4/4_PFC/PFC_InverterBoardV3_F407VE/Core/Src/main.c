/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  */
/* USER CODE END Header */
#include "main.h"
#include "adc.h"
#include "dma.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"
#include "i2c.h"

#include "../user/adc_convert.h"
#include "../user/adc_calib.h"
#include "../user/control.h"
#include "../user/control_pfc.h"
#include "../user/debug_capture.h"
#include "../user/telemetry.h"
#include "../user/oled/ssd1306.h"
#include <stdio.h>

volatile uint16_t adc_value[ADC_DMA_CH_COUNT];
volatile uint32_t oled_diag = 0U;

static uint8_t s_oled_ready = 0U;
static uint32_t s_oled_update_tick = 0U;
static uint32_t s_oled_cycle_tick = 0U;
static uint16_t s_run_led_tick = 0U;
static uint16_t s_pwm_led_tick = 0U;

#define OLED_REFRESH_MS          500U
#define OLED_CYCLE_MS           2000U
#define OLED_LABEL_PAGE_MS       500U
#define RUN_LED_PERIOD_TICKS  20000U
#define RUN_LED_ON_TICKS          4U
#define PWM_LED_PERIOD_TICKS  20000U
#define PWM_LED_HALF_TICKS    10000U

void SystemClock_Config(void);
static void OLED_UpdateStatus(void);
static void OLED_FormatValue(char *text, float value, uint8_t decimals, char unit);
static void OLED_ComposeColumns(char *line, const char *left, const char *right);
static const char *OLED_GetState(void);
static void RunLed_UpdateISR(void);
static void PwmLed_UpdateISR(void);

int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_TIM8_Init();
  MX_USART2_UART_Init();
  MX_I2C1_Init();

  /* Display failure must not prevent the PFC control loop from starting. */
  if (SSD1306_Init() == HAL_OK) {
    s_oled_ready = 1U;
    oled_diag = 0x00000100U | SSD1306_GetAddress7Bit();
  } else {
    oled_diag = 0x80000000U | ((HAL_I2C_GetError(&hi2c1) & 0x7FFFU) << 16);
  }

  DebugCapture_Init();
  Control_Init();
  Telemetry_Init();

  if (s_oled_ready) {
    s_oled_cycle_tick = HAL_GetTick();
    OLED_UpdateStatus();
    /* Start the 0.5 s label-page interval after the first frame is visible. */
    s_oled_cycle_tick = HAL_GetTick();
    s_oled_update_tick = s_oled_cycle_tick;
  }

  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_value, ADC_DMA_CH_COUNT) != HAL_OK) {
    Error_Handler();
  }
  /* TIM8 update triggers the four-channel ADC scan and generates PFC PWM. */
  if (HAL_TIM_Base_Start(&htim8) != HAL_OK) {
    Error_Handler();
  }

  while (1)
  {
    if (s_oled_ready && ((HAL_GetTick() - s_oled_update_tick) >= OLED_REFRESH_MS)) {
      s_oled_update_tick = HAL_GetTick();
      OLED_UpdateStatus();
    }
    Telemetry_Send();
  }
}

static void OLED_UpdateStatus(void)
{
  uint32_t now = HAL_GetTick();
  uint32_t elapsed = (now - s_oled_cycle_tick) % OLED_CYCLE_MS;
  uint32_t total_seconds = now / 1000U;
  uint32_t hours = (total_seconds / 3600U) % 100U;
  uint32_t minutes = (total_seconds / 60U) % 60U;
  uint32_t seconds = total_seconds % 60U;
  const char *state = OLED_GetState();
  uint8_t fault_code = Control_GetFaultCode();
  uint8_t state_inverse = ((state[0] == 'R') && (state[1] == 'U') &&
                           ((elapsed % 1000U) >= 500U)) ? 1U : 0U;
  char line[22];
  char left[12];
  char right[12];
  HAL_StatusTypeDef display_status;

  SSD1306_BeginFrame();
  if (elapsed < OLED_LABEL_PAGE_MS) {
    OLED_ComposeColumns(line, "ACVIN", "DCVOUT");
    SSD1306_DrawLine(0U, line, 0U);
    OLED_ComposeColumns(line, "ACIIN", "DCIOUT");
    SSD1306_DrawLine(1U, line, 0U);
  } else {
    OLED_FormatValue(left, pfc_vac_rms, 1U, 'V');
    OLED_FormatValue(right, pfc_vbus, 1U, 'V');
    OLED_ComposeColumns(line, left, right);
    SSD1306_DrawLine(0U, line, 0U);

    OLED_FormatValue(left, pfc_iac_rms, 2U, 'A');
    OLED_FormatValue(right, pfc_idc, 2U, 'A');
    OLED_ComposeColumns(line, left, right);
    SSD1306_DrawLine(1U, line, 0U);
  }

  if (fault_code != CONTROL_FAULT_NONE) {
    SSD1306_DrawFaultReason(2U, fault_code, 0U);
  } else {
    (void)sprintf(line, "STA:      %s", state);
    SSD1306_DrawLine(2U, line, state_inverse);
  }

  (void)sprintf(line, (elapsed < OLED_LABEL_PAGE_MS) ? "RUN:  %02lu:%02lu:%02lu"
                                                      : "TIME: %02lu:%02lu:%02lu",
                (unsigned long)hours,
                (unsigned long)minutes,
                (unsigned long)seconds);
  SSD1306_DrawLine(3U, line, 0U);

  display_status = SSD1306_Present();

  if (display_status == HAL_OK) {
    oled_diag = 0x00000100U | SSD1306_GetAddress7Bit();
  } else {
    oled_diag = 0x40000000U | ((HAL_I2C_GetError(&hi2c1) & 0x3FFFU) << 16)
              | SSD1306_GetAddress7Bit();
  }
}

static void OLED_FormatValue(char *text, float value, uint8_t decimals, char unit)
{
  uint32_t scaled;

  if (value < 0.0f) value = -value;
  if (decimals == 2U) {
    scaled = (uint32_t)(value * 100.0f + 0.5f);
    (void)sprintf(text, "%lu.%02lu%c",
                  (unsigned long)(scaled / 100U),
                  (unsigned long)(scaled % 100U), unit);
  } else {
    scaled = (uint32_t)(value * 10.0f + 0.5f);
    (void)sprintf(text, "%lu.%01lu%c",
                  (unsigned long)(scaled / 10U),
                  (unsigned long)(scaled % 10U), unit);
  }
}

static void OLED_ComposeColumns(char *line, const char *left, const char *right)
{
  uint8_t i;

  for (i = 0U; i < 21U; i++) line[i] = ' ';
  line[21] = '\0';
  for (i = 0U; (i < 10U) && (left[i] != '\0'); i++) line[i] = left[i];
  for (i = 0U; (i < 9U) && (right[i] != '\0'); i++) line[12U + i] = right[i];
}

static const char *OLED_GetState(void)
{
  if (!AdcCalib_IsReady()) return "CAL";
  if (Control_IsFault()) return "FAULT";
  if (ControlPfc_IsPwmArmed()) return "RUN";
  return "READY";
}

void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef* hadc)
{
    float vdc;
    float vac;
    float il;
    float idc;

    if (hadc->Instance != ADC1) {
        return;
    }

    RunLed_UpdateISR();

    AdcCalib_ProcessISR();
    Control_UpdateKeys();

    /* PFC fixed four-channel scan. */
    vac  = PFC_READ_VAC();   /* PA4 */
    il   = PFC_READ_IAC();   /* PA6 */
    vdc  = PFC_READ_VDC();   /* PA5 */
    idc  = PFC_READ_IDC();   /* PC4 */

    ControlPfc_UpdateDcCurrent(idc);

    DebugCapture_PushISR(vac * (float)PFC_VAC_SIGN,
                         il * (float)PFC_IAC_SIGN, vdc, idc,
                         pfc_mod, pfc_phase, pfc_iref, pfc_iamp,
                         adc_value);

    Control_CheckOverCurrentAbs(il);
    Control_CheckOverVoltage(vdc);

    if (!Control_IsPfcEnabled()) {
        ControlPfc_PwmStop();
        ControlPfc_UpdateMeasurement(vac, il, vdc);
    } else {
        ControlPfc_Execute(vac, il, vdc);
        if (!Control_IsPfcEnabled()) {
            Control_PfcPwmStop();
        }
    }

    PwmLed_UpdateISR();
    Telemetry_PushISR();
}

static void RunLed_UpdateISR(void)
{
    if (s_run_led_tick == 0U) {
        LED2_GPIO_Port->BSRR = LED2_Pin;
    } else if (s_run_led_tick == RUN_LED_ON_TICKS) {
        LED2_GPIO_Port->BSRR = (uint32_t)LED2_Pin << 16U;
    }

    s_run_led_tick++;
    if (s_run_led_tick >= RUN_LED_PERIOD_TICKS) {
        s_run_led_tick = 0U;
    }
}

static void PwmLed_UpdateISR(void)
{
    if (!ControlPfc_IsPwmArmed()) {
        LED1_GPIO_Port->BSRR = (uint32_t)LED1_Pin << 16U;
        s_pwm_led_tick = 0U;
        return;
    }

    if (s_pwm_led_tick == 0U) {
        LED1_GPIO_Port->BSRR = LED1_Pin;
    } else if (s_pwm_led_tick == PWM_LED_HALF_TICKS) {
        LED1_GPIO_Port->BSRR = (uint32_t)LED1_Pin << 16U;
    }

    s_pwm_led_tick++;
    if (s_pwm_led_tick >= PWM_LED_PERIOD_TICKS) {
        s_pwm_led_tick = 0U;
    }
}

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}

#ifdef  USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
}
#endif
