#include "relay.h"
#include "stm32f4xx.h"

#define RELAY_PORT  GPIOC
static const uint16_t s_relay_pins[RELAY_CH_COUNT] = {
    GPIO_Pin_0, GPIO_Pin_1, GPIO_Pin_2, GPIO_Pin_3
};

#if RELAY_PC_ACTIVE_HIGH
#define RELAY_PIN_ON(pin)   GPIO_SetBits(RELAY_PORT, (pin))
#define RELAY_PIN_OFF(pin)  GPIO_ResetBits(RELAY_PORT, (pin))
#else
#define RELAY_PIN_ON(pin)   GPIO_ResetBits(RELAY_PORT, (pin))
#define RELAY_PIN_OFF(pin)  GPIO_SetBits(RELAY_PORT, (pin))
#endif

void Relay_Init(void)
{
    GPIO_InitTypeDef gpio;
    uint8_t i;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC, ENABLE);

    gpio.GPIO_Mode  = GPIO_Mode_OUT;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd  = GPIO_PuPd_DOWN;

    for (i = 0U; i < RELAY_CH_COUNT; i++)
    {
        RELAY_PIN_OFF(s_relay_pins[i]);
        gpio.GPIO_Pin = s_relay_pins[i];
        GPIO_Init(RELAY_PORT, &gpio);
        RELAY_PIN_OFF(s_relay_pins[i]);
    }
}

void Relay_On(uint8_t ch)
{
    if ((ch == 0U) || (ch > RELAY_CH_COUNT))
    {
        return;
    }
    RELAY_PIN_ON(s_relay_pins[ch - 1U]);
}

void Relay_Off(uint8_t ch)
{
    if ((ch == 0U) || (ch > RELAY_CH_COUNT))
    {
        return;
    }
    RELAY_PIN_OFF(s_relay_pins[ch - 1U]);
}

void Relay_AllOn(void)
{
    uint8_t i;
    for (i = 0U; i < RELAY_CH_COUNT; i++)
    {
        RELAY_PIN_ON(s_relay_pins[i]);
    }
}

void Relay_AllOff(void)
{
    uint8_t i;
    for (i = 0U; i < RELAY_CH_COUNT; i++)
    {
        RELAY_PIN_OFF(s_relay_pins[i]);
    }
}

void Relay_AC1_On(void)
{
    Relay_On(1U);
    Relay_On(2U);
}

void Relay_AC1_Off(void)
{
    Relay_Off(1U);
    Relay_Off(2U);
}

void Relay_AC2_On(void)
{
    Relay_On(3U);
    Relay_On(4U);
}

void Relay_AC2_Off(void)
{
    Relay_Off(3U);
    Relay_Off(4U);
}

uint8_t Relay_GetState(uint8_t ch)
{
    if ((ch == 0U) || (ch > RELAY_CH_COUNT))
    {
        return 0U;
    }
#if RELAY_PC_ACTIVE_HIGH
    return (GPIO_ReadOutputDataBit(RELAY_PORT, s_relay_pins[ch - 1U]) == Bit_SET) ? 1U : 0U;
#else
    return (GPIO_ReadOutputDataBit(RELAY_PORT, s_relay_pins[ch - 1U]) == Bit_RESET) ? 1U : 0U;
#endif
}
