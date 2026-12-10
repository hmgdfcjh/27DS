#ifndef __UART3_H
#define __UART3_H

#include "sys.h"

#define UART3_DEBUG_BAUDRATE  115200U

/* USART3: PB10=TX, PB11=RX, 3.3V TTL, 8-N-1. */
void UART3_Init(u32 baudrate);
void UART3_SendByte(u8 data);
void UART3_WriteString(const char *text);
u8 UART3_Available(void);
u8 UART3_ReadByte(u8 *data);

#endif
