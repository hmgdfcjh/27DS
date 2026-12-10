#include "usart.h"
#include "stm32f4xx.h"
#include "misc.h"

volatile u8 USART_RX_BUF[USART_REC_LEN];
volatile u16 USART_RX_STA;

__attribute__((noreturn)) void _sys_exit(int return_code);
void USART1_IRQHandler(void);

int fputc(int ch, FILE *stream)
{
  (void)stream;
  while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET)
  {
  }
  USART_SendData(USART1, (uint16_t)(uint8_t)ch);
  return ch;
}

__attribute__((noreturn)) void _sys_exit(int return_code)
{
  (void)return_code;
  while (1)
  {
  }
}

void uart_init(u32 bound)
{
  GPIO_InitTypeDef gpio;
  USART_InitTypeDef usart;
  NVIC_InitTypeDef nvic;

  RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);

  GPIO_PinAFConfig(GPIOA, GPIO_PinSource9, GPIO_AF_USART1);
  GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_USART1);

  gpio.GPIO_Pin = GPIO_Pin_9 | GPIO_Pin_10;
  gpio.GPIO_Mode = GPIO_Mode_AF;
  gpio.GPIO_OType = GPIO_OType_PP;
  gpio.GPIO_PuPd = GPIO_PuPd_UP;
  gpio.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOA, &gpio);

  USART_StructInit(&usart);
  usart.USART_BaudRate = bound;
  usart.USART_WordLength = USART_WordLength_8b;
  usart.USART_StopBits = USART_StopBits_1;
  usart.USART_Parity = USART_Parity_No;
  usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
  usart.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
  USART_Init(USART1, &usart);

  USART_RX_STA = 0U;
  USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

  nvic.NVIC_IRQChannel = USART1_IRQn;
  nvic.NVIC_IRQChannelPreemptionPriority = 3U;
  nvic.NVIC_IRQChannelSubPriority = 3U;
  nvic.NVIC_IRQChannelCmd = ENABLE;
  NVIC_Init(&nvic);

  USART_Cmd(USART1, ENABLE);
}

void USART1_IRQHandler(void)
{
  u8 received;
  u16 length;

  if (USART_GetITStatus(USART1, USART_IT_RXNE) == RESET)
  {
    return;
  }

  received = (u8)USART_ReceiveData(USART1);
  if ((USART_RX_STA & 0x8000U) != 0U)
  {
    return;
  }

  length = USART_RX_STA & 0x3FFFU;
  if ((received == '\r') || (received == '\n') || (received == ';'))
  {
    if (length != 0U)
    {
      USART_RX_STA |= 0x8000U;
    }
    return;
  }

  if ((received == '\b') || (received == 0x7FU))
  {
    if (length != 0U)
    {
      USART_RX_STA =
        (USART_RX_STA & 0xC000U) | (uint16_t)(length - 1U);
    }
    return;
  }

  if ((received < 0x20U) || (received > 0x7EU))
  {
    return;
  }

  if (length < (USART_REC_LEN - 1U))
  {
    USART_RX_BUF[length] = received;
    USART_RX_STA = (USART_RX_STA & 0xC000U) | (length + 1U);
  }
  else
  {
    USART_RX_STA |= 0x8000U;
  }
}
