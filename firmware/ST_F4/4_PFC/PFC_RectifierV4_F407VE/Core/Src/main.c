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

#include "../user/adc_convert.h"
#include "../user/adc_calib.h"
#include "../user/control.h"
#include "../user/control_pfc.h"
#include "../user/debug_capture.h"
#include "../user/telemetry.h"
#include "../user/inverter_link.h"

volatile uint16_t adc_value[ADC_DMA_CH_COUNT];

static uint16_t s_led_blink_tick = 0U;

#define LED_BLINK_PERIOD_TICKS 20000U
#define LED_BLINK_HALF_TICKS   10000U

void SystemClock_Config(void);
static void Led_UpdateISR(void);

int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_TIM8_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();

  DebugCapture_Init();
  Control_Init();
  Telemetry_Init();
  InverterLink_Init();

  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_value, ADC_DMA_CH_COUNT) != HAL_OK) {
    Error_Handler();
  }
  /* TIM8 update triggers the four-channel ADC scan and generates PFC PWM. */
  if (HAL_TIM_Base_Start(&htim8) != HAL_OK) {
    Error_Handler();
  }

  while (1)
  {
    InverterLink_Process();
    Control_ProcessInverterLink();
    Telemetry_Send();
  }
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

    Control_CheckOverCurrentAbs(il, adc_value[ADC_PFC_IAC_DMA_IDX]);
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

    Led_UpdateISR();
    Telemetry_PushISR();
}

/*
 * LED mapping:
 *   Normal (no fault):  PC1 solid ON while PWM is armed; PC0/PC2 off.
 *   Fault latched:      only the fault-corresponding LED blinks at 1 Hz, 50% duty.
 *     0x01 OCP (PA6)      -> PC0 blink
 *     0x02 PHASE_SYNC     -> PC1 blink
 *     0x03 OVP (VDC)      -> PC2 blink
 */
static void Led_UpdateISR(void)
{
    uint8_t fault_code = Control_GetFaultCode();
    uint8_t pc0_on = 0U;
    uint8_t pc1_on = 0U;
    uint8_t pc2_on = 0U;
    uint8_t blink_on;

    s_led_blink_tick++;
    if (s_led_blink_tick >= LED_BLINK_PERIOD_TICKS) {
        s_led_blink_tick = 0U;
    }
    blink_on = (s_led_blink_tick < LED_BLINK_HALF_TICKS) ? 1U : 0U;

    if (fault_code == CONTROL_FAULT_NONE) {
        pc1_on = ControlPfc_IsPwmArmed() ? 1U : 0U;
    } else {
        switch (fault_code) {
            case CONTROL_FAULT_OCP:        pc0_on = blink_on; break;
            case CONTROL_FAULT_PHASE_SYNC: pc1_on = blink_on; break;
            case CONTROL_FAULT_OVP:        pc2_on = blink_on; break;
            default:                       break;
        }
    }

    LED0_GPIO_Port->BSRR = pc0_on ? LED0_Pin : ((uint32_t)LED0_Pin << 16U);
    LED1_GPIO_Port->BSRR = pc1_on ? LED1_Pin : ((uint32_t)LED1_Pin << 16U);
    LED2_GPIO_Port->BSRR = pc2_on ? LED2_Pin : ((uint32_t)LED2_Pin << 16U);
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
