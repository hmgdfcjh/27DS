#include "gate_driver.h"

void GateDriver_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC, ENABLE);

    /*
     * Preload the output latch high before selecting output mode. This keeps
     * every UCC21520 disabled without producing a low-going enable pulse.
     */
    GPIO_SetBits(GPIOC, GPIO_Pin_5);

    gpio.GPIO_Pin = GPIO_Pin_5;
    gpio.GPIO_Mode = GPIO_Mode_OUT;
    gpio.GPIO_Speed = GPIO_Speed_25MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_Init(GPIOC, &gpio);

    GateDriver_SetDisabled(1U);
}

void GateDriver_SetDisabled(u8 disabled)
{
    if (disabled != 0U)
        GPIO_SetBits(GPIOC, GPIO_Pin_5);
    else
        GPIO_ResetBits(GPIOC, GPIO_Pin_5);
}

u8 GateDriver_IsDisabled(void)
{
    return (GPIO_ReadOutputDataBit(GPIOC, GPIO_Pin_5) != Bit_RESET) ?
           1U : 0U;
}
