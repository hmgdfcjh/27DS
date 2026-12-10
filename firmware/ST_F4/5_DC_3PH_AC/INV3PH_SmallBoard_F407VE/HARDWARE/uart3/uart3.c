#include "uart3.h"

#define UART3_RX_BUFFER_SIZE  128U
#define UART3_RX_BUFFER_MASK  (UART3_RX_BUFFER_SIZE - 1U)

static volatile u8 uart3_rx_buffer[UART3_RX_BUFFER_SIZE];
static volatile u8 uart3_rx_head = 0U;
static volatile u8 uart3_rx_tail = 0U;

void UART3_Init(u32 baudrate)
{
    GPIO_InitTypeDef gpio;
    USART_InitTypeDef usart;
    NVIC_InitTypeDef nvic;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, ENABLE);

    GPIO_PinAFConfig(GPIOB, GPIO_PinSource10, GPIO_AF_USART3);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource11, GPIO_AF_USART3);

    gpio.GPIO_Pin = GPIO_Pin_10 | GPIO_Pin_11;
    gpio.GPIO_Mode = GPIO_Mode_AF;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_OType = GPIO_OType_PP;
    gpio.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_Init(GPIOB, &gpio);

    USART_StructInit(&usart);
    usart.USART_BaudRate = baudrate;
    usart.USART_WordLength = USART_WordLength_8b;
    usart.USART_StopBits = USART_StopBits_1;
    usart.USART_Parity = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART3, &usart);

    uart3_rx_head = 0U;
    uart3_rx_tail = 0U;
    USART_ClearFlag(USART3, USART_FLAG_TC);
    USART_ITConfig(USART3, USART_IT_RXNE, ENABLE);

    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
    nvic.NVIC_IRQChannel = USART3_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 0U;
    nvic.NVIC_IRQChannelSubPriority = 0U;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);

    USART_Cmd(USART3, ENABLE);
}

void UART3_SendByte(u8 data)
{
    while (USART_GetFlagStatus(USART3, USART_FLAG_TXE) == RESET) { }
    USART_SendData(USART3, data);
}

void UART3_WriteString(const char *text)
{
    if (text == 0) return;
    while (*text != '\0') UART3_SendByte((u8)*text++);
}

u8 UART3_Available(void)
{
    return (uart3_rx_head != uart3_rx_tail) ? 1U : 0U;
}

u8 UART3_ReadByte(u8 *data)
{
    if ((data == 0) || (uart3_rx_head == uart3_rx_tail)) return 0U;
    *data = uart3_rx_buffer[uart3_rx_tail];
    uart3_rx_tail = (u8)((uart3_rx_tail + 1U) & UART3_RX_BUFFER_MASK);
    return 1U;
}

void USART3_IRQHandler(void)
{
    if (USART_GetITStatus(USART3, USART_IT_RXNE) != RESET)
    {
        u8 received = (u8)USART_ReceiveData(USART3);
        u8 next = (u8)((uart3_rx_head + 1U) & UART3_RX_BUFFER_MASK);
        if (next != uart3_rx_tail)
        {
            uart3_rx_buffer[uart3_rx_head] = received;
            uart3_rx_head = next;
        }
    }
}
