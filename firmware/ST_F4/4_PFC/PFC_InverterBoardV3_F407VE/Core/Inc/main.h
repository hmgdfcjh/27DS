#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

void Error_Handler(void);

/*
 * Board pin map for project rework.
 * Keep peripheral pin assignments here so the hardware mapping is easy to audit.
 */

/* TIM8 single-phase PFC bridge: active outputs are CH1/CH1N and CH2/CH2N. */
#define PFC_PWM_AH_Pin GPIO_PIN_6
#define PFC_PWM_AH_GPIO_Port GPIOC       /* TIM8_CH1  */
#define PFC_PWM_AL_Pin GPIO_PIN_7
#define PFC_PWM_AL_GPIO_Port GPIOA       /* TIM8_CH1N */
#define PFC_PWM_BH_Pin GPIO_PIN_7
#define PFC_PWM_BH_GPIO_Port GPIOC       /* TIM8_CH2  */
#define PFC_PWM_BL_Pin GPIO_PIN_0
#define PFC_PWM_BL_GPIO_Port GPIOB       /* TIM8_CH2N */

/* SSD1306 hardware I2C1. */
#define OLED_SCL_Pin GPIO_PIN_8
#define OLED_SCL_GPIO_Port GPIOB
#define OLED_SDA_Pin GPIO_PIN_7
#define OLED_SDA_GPIO_Port GPIOB

/* LEDs: push-pull outputs, low level after power-on. */
#define LED0_Pin GPIO_PIN_0
#define LED0_GPIO_Port GPIOC
#define LED1_Pin GPIO_PIN_1
#define LED1_GPIO_Port GPIOC
#define LED2_Pin GPIO_PIN_2
#define LED2_GPIO_Port GPIOC

/* Keys: active low with internal pull-up. */
#define KEY1_Pin GPIO_PIN_1
#define KEY1_GPIO_Port GPIOD  /* Start PFC PWM */
#define KEY2_Pin GPIO_PIN_0
#define KEY2_GPIO_Port GPIOD  /* Reserved, no action */
#define KEY3_Pin GPIO_PIN_4
#define KEY3_GPIO_Port GPIOD  /* Software reset */
#define KEY4_Pin GPIO_PIN_7
#define KEY4_GPIO_Port GPIOD  /* Clear fault latch */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
