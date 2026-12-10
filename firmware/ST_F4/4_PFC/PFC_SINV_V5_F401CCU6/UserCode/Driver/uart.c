/****************************************************************************************
  * @file    uart.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "uart.h"

DataReportConfig g_sendToPC = {0};

// UART1初始化函数
void UartInit(void)
{
    USART_InitTypeDef USART_InitStruct;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);

    USART_DeInit(USART1);
    USART_InitStruct.USART_BaudRate = 115200;
    USART_InitStruct.USART_StopBits = USART_StopBits_1;
    USART_InitStruct.USART_Parity = USART_Parity_No;
    USART_InitStruct.USART_WordLength = USART_WordLength_8b;
    USART_InitStruct.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_InitStruct.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_Init(USART1, &USART_InitStruct);
    USART_Cmd(USART1, ENABLE);
}

// 阻塞式发送单个字节
void UartSendByte(uint8_t data)
{
    while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
    USART_SendData(USART1, data);
}

// 阻塞式发送缓冲区
void UartSendBuffer(uint8_t *buf, uint16_t len)
{
    uint16_t i;
    for (i = 0; i < len; i++) {
        UartSendByte(buf[i]);
    }
    // 等待发送完成
    while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET);
}

// 发送数据帧: AA 55 + 12字节数据 + 0D 0A
void SendDataFrame(void)
{
    uint8_t *p = (uint8_t *)&g_sendToPC;

    // 发送帧头
    UartSendByte(FRAME_HEADER_1);
    UartSendByte(FRAME_HEADER_2);

    // 发送12字节数据
    UartSendBuffer(p, sizeof(g_sendToPC));

    // 发送帧尾
    UartSendByte(FRAME_TAIL_1);
    UartSendByte(FRAME_TAIL_2);
}
