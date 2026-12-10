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

uint8_t g_cmdFromPC[8] = {0, 0, 0, 0, 0, 0, 0, 0};
DataReportConfig g_sendToPC = {0};

// UART1初始化函数
void UartInit(void)
{
    USART_InitTypeDef  USART_InitStruct;  // uart初始化结构体
    DMA_InitTypeDef DMA_InitStructure;    // DMA初始化结构体
    
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);  // 开启uart3时钟
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA2, ENABLE);    // 开启DMA1时钟
    
    // 初始化UART3
    USART_DeInit(USART1);
    USART_InitStruct.USART_BaudRate = 115200;                                    //波特率设置为115200
    USART_InitStruct.USART_StopBits = USART_StopBits_1;                          //一位停止位
    USART_InitStruct.USART_Parity = USART_Parity_No;                             //无奇偶校验位
    USART_InitStruct.USART_WordLength = USART_WordLength_8b;                     //每次传输8bit
    USART_InitStruct.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;                 //收发模式
    USART_InitStruct.USART_HardwareFlowControl = USART_HardwareFlowControl_None; //使用双线串口，禁能该功能
    USART_Init(USART1, &USART_InitStruct);
    USART_ClearFlag(USART1, USART_FLAG_TC);                                      // 清空发送完成标志
    
    // 初始化DMA通道，用使用DMA进行UART3的收发
    DMA_InitStructure.DMA_Channel = DMA_Channel_4;
    DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t) &(USART1 -> DR);       // 外设地址为RX寄存器地址
    DMA_InitStructure.DMA_Memory0BaseAddr = (uint32_t) g_cmdFromPC;              // 内存地址为存储指令数组的起始地址
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralToMemory;                      // 传输方向为外设到内存，即PC到MCU
    DMA_InitStructure.DMA_BufferSize = 8;                                        // 设置DMA通道的缓冲容量
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;             // 外设地址不递增
    DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;                      // 内存地址递增
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;      // 外设字节宽度8bit
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;              // 内存字节宽度8bit
    DMA_InitStructure.DMA_Mode = DMA_Mode_Circular;                              // 循环模式
    DMA_InitStructure.DMA_Priority = DMA_Priority_Low;                           // 优先级低，为了不阻塞ADC采样的DMA通道
    DMA_Init(DMA2_Stream5, &DMA_InitStructure);                                  // RX采用DMA1_CHN3
    DMA_Cmd(DMA2_Stream5, ENABLE);                                               // 启动DMA
    USART_DMACmd(USART1, USART_DMAReq_Rx, ENABLE);                               // 使能串口接收的DMA请求
    
    DMA_InitStructure.DMA_Channel = DMA_Channel_4;
    DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t) &(USART1 -> DR);       // 外设地址为TX寄存器地址
    DMA_InitStructure.DMA_Memory0BaseAddr = (uint32_t) &g_sendToPC;              // 内存地址为上报参数数组的起始地址
    DMA_InitStructure.DMA_DIR = DMA_DIR_MemoryToPeripheral;                      // 传输方向为内存到外设,即MCU到PC
    DMA_InitStructure.DMA_BufferSize = 12;                                       // 设置DMA通道的缓冲容量
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;             // 外设地址不递增
    DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;                      // 内存递增
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;      // 外设字节宽度 
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;              // 内存字节宽度
    DMA_InitStructure.DMA_Mode = DMA_Mode_Normal;                                // 循环模式
    DMA_InitStructure.DMA_Priority = DMA_Priority_Low;                           // 优先级低，为了不阻塞ADC采样的DMA通道
    DMA_Init(DMA2_Stream7, &DMA_InitStructure);                                  // RX采用DMA1_CHN2
    USART_DMACmd(USART1, USART_DMAReq_Tx, ENABLE);                               // 使能串口发送的DMA请求
    // 使能Uart3
    USART_Cmd(USART1, ENABLE);
}

// UART3发送数据函数
void SendBytesToPc(uint8_t count)
{
    DMA_ClearFlag(DMA2_Stream7, DMA_FLAG_TCIF7);
    DMA_Cmd(DMA2_Stream7, DISABLE);
    DMA_SetCurrDataCounter(DMA2_Stream7, count);
    DMA_Cmd(DMA2_Stream7, ENABLE);
}
