#ifndef __INVERTER_LINK_H__
#define __INVERTER_LINK_H__

#include <stdint.h>

/*
 * PFC -> Inverter MCU link over USART2 (PD5 TX / PD6 RX), 115200 8N1.
 *
 * Protocol: fixed 6-byte frames
 *   [0x49] [0x4E] [payload] [seq] [crc_hi] [crc_lo]
 *
 * PFC -> INV payloads: 0x01=STOP, 0x02=START, 0x03=PING
 * INV  -> PFC payloads: 0x81=STOPPED, 0x82=STARTED, 0x83=PONG
 *
 * Stop sequence (planned, e.g. KEY1 toggle):
 *   1) PFC sends STOP
 *   2) Inverter shuts down, replies STOPPED
 *   3) PFC stops its own PWM
 *
 * Fault sequence (OCP/OVP/PHASE):
 *   1) PFC immediately stops PWM (safety)
 *   2) PFC sends STOP in main loop
 *
 * Start sequence:
 *   1) PFC starts its own PWM
 *   2) PFC sends START
 *   3) Inverter starts, replies STARTED
 */

/* Payload definitions */
#define ILINK_CMD_STOP       0x01U
#define ILINK_CMD_START      0x02U
#define ILINK_CMD_PING       0x03U

#define ILINK_RSP_STOPPED    0x81U
#define ILINK_RSP_STARTED    0x82U
#define ILINK_RSP_PONG       0x83U

/* Link state machine */
typedef enum {
    ILINK_IDLE = 0,         /* no pending request */
    ILINK_WAIT_STOP,        /* sent STOP, waiting for STOPPED */
    ILINK_WAIT_START,       /* sent START, waiting for STARTED */
    ILINK_WAIT_PING,        /* sent PING, waiting for PONG */
} InverterLinkState;

/* Result codes for completed requests */
typedef enum {
    ILINK_RESULT_NONE = 0,
    ILINK_RESULT_STOP_OK,   /* inverter confirmed stopped */
    ILINK_RESULT_START_OK,  /* inverter confirmed started */
    ILINK_RESULT_TIMEOUT,   /* no response within timeout */
} InverterLinkResult;

void InverterLink_Init(void);
void InverterLink_Process(void);              /* call from main loop */
void InverterLink_RxByte(uint8_t b);          /* call from USART2 RX ISR */
void InverterLink_OnRxComplete(void);         /* call from HAL_UART_RxCpltCallback for huart2 */

/* Non-blocking request functions — send command and return immediately.
 * Poll InverterLink_GetResult() from main loop to check completion. */
void InverterLink_RequestStop(void);
void InverterLink_RequestStart(void);

InverterLinkState  InverterLink_GetState(void);
InverterLinkResult InverterLink_GetResult(void);   /* resets to NONE after read */
uint8_t            InverterLink_IsInvRunning(void); /* 1 = inverter confirmed started */
uint8_t            InverterLink_IsLinkOk(void);     /* 1 = PONG received at startup */
uint8_t            InverterLink_GetStatusByte(void); /* packed: bits 0-1 state, 2 link_ok, 3 inv_running */

#endif /* __INVERTER_LINK_H__ */
