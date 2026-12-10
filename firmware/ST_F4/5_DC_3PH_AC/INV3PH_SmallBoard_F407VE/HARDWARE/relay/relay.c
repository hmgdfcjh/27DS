#include "relay.h"

void Relay_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOD, ENABLE);

    /* Preload the output latch low before changing PD15 to output mode so
       the relay cannot pulse during initialization. */
    GPIO_ResetBits(GPIOD, GPIO_Pin_15);

    gpio.GPIO_Pin = GPIO_Pin_15;
    gpio.GPIO_Mode = GPIO_Mode_OUT;
    gpio.GPIO_Speed = GPIO_Speed_25MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd = GPIO_PuPd_DOWN;
    GPIO_Init(GPIOD, &gpio);

    Relay_Set(0U);
}

void Relay_Set(u8 connected)
{
    if (connected != 0U)
        GPIO_SetBits(GPIOD, GPIO_Pin_15);
    else
        GPIO_ResetBits(GPIOD, GPIO_Pin_15);
}

u8 Relay_Get(void)
{
    return (GPIO_ReadOutputDataBit(GPIOD, GPIO_Pin_15) != Bit_RESET) ?
           1U : 0U;
}
