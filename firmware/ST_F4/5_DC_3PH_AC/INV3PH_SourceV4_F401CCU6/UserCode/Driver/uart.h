#ifndef __UART_H__
#define __UART_H__

#include "stm32f4xx.h"


// 串口上报电源状态结构体
typedef struct {
    uint16_t readVoRefX100;        // 输出电压指令值回读100倍
    uint16_t readFreqRefX100;      // 逆变器频率指令值回读100倍
    uint16_t vdcX100;              // 实际输入直流电压100倍
    uint16_t vacRmsX100;           // 实际输出交流RMS电压100倍
    uint16_t iacRmsX100;           // 实际输入直流电流100倍
    uint16_t invFaultFlag;         // 电源故障标志位
} DataReportConfig;

extern uint8_t g_cmdFromPC[8];
extern DataReportConfig g_sendToPC;

void UartInit(void);
void SendBytesToPc(uint8_t count);

#endif
