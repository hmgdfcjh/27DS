#ifndef __TELEMETRY_H__
#define __TELEMETRY_H__

#include "main.h"

#define TELEMETRY_FRAME_SIZE       36U
#define TELEMETRY_RATE_HZ          20U
#define TELEMETRY_PROTOCOL_VERSION 3U

#define TELEMETRY_CMD_PING         0x01U
#define TELEMETRY_CMD_STOP         0x02U
#define TELEMETRY_CMD_CLEAR        0x03U
#define TELEMETRY_CMD_START        0x04U
#define TELEMETRY_CMD_DUMP         0x05U
#define TELEMETRY_CMD_ARM          0x06U

void Telemetry_Init(void);
void Telemetry_PushISR(void);
void Telemetry_Send(void);

#endif /* __TELEMETRY_H__ */
