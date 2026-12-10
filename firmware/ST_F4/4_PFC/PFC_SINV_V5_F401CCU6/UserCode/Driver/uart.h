#ifndef __UART_H__
#define __UART_H__

#include "stm32f4xx.h"

// 帧格式定义
#define FRAME_HEADER_1    0xAA
#define FRAME_HEADER_2    0x55
#define FRAME_TAIL_1      0x0D
#define FRAME_TAIL_2      0x0A

// 串口上报电源状态结构体
typedef struct {
    uint16_t readVdcRefX100;       // 直流电压指令值回读100倍
    uint16_t readFreqRealX100;     // 逆变器频率指令值回读100倍
    uint16_t vdcX100;              // 实际输入直流电压100倍
    uint16_t vacRmsX100;           // 实际输出交流RMS电压100倍
    uint16_t iacRmsX100;           // 实际输入直流电流100倍
    uint16_t invFaultFlag;         // 电源故障标志位
} DataReportConfig;

extern DataReportConfig g_sendToPC;

void UartInit(void);
void UartSendByte(uint8_t data);
void UartSendBuffer(uint8_t *buf, uint16_t len);
void SendDataFrame(void);

#endif
