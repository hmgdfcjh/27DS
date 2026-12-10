#ifndef __gpio_H
#define __gpio_H

#include "stm32f4xx.h"


#define ONOFF_STATUS   GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_1)
#define KEY_STATUS     GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_0)
#define ENCODE1_STATUS GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_3)
#define ENCODE2_STATUS GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_3)
#define ENCODE3_STATUS GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_2)

#define LED_YELLOW_ON  GPIO_SetBits(GPIOC, GPIO_Pin_14);
#define LED_YELLOW_OFF GPIO_ResetBits(GPIOC, GPIO_Pin_14);
#define LED_RED_ON     GPIO_SetBits(GPIOC, GPIO_Pin_13);
#define LED_RED_OFF    GPIO_ResetBits(GPIOC, GPIO_Pin_13);


void GpioInit(void);
void GpioInitConfig(GPIO_TypeDef * GPIO_Type, uint32_t GPIO_Pin, GPIOMode_TypeDef GPIO_Mode, GPIOPuPd_TypeDef GPIO_PuPd_Mode);
void GpioOutputToggle(GPIO_TypeDef * GPIO_Type, uint32_t GPIO_Pin);

#endif
