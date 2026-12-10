#include "inverter_link.h"
#include "usart.h"
#include "main.h"    /* HAL_GetTick */

/*
 * PFC-side inverter link over USART2 (PD5 TX / PD6 RX).
 * Protocol: fixed 6-byte frames [0x49][0x4E][payload][seq][crc_hi][crc_lo]
 *
 * PFC is master: only sends commands, expects responses.
 * Inverter is slave: only replies to commands, never initiates.
 */

#define ILINK_SYNC0           0x49U
#define ILINK_SYNC1           0x4EU
#define ILINK_FRAME_SIZE      6U
#define ILINK_TIMEOUT_MS      500U
#define ILINK_PING_DELAY_MS   1000U
#define ILINK_TX_TIMEOUT_MS   10U

/* ====== CRC16-CCITT (XModem, poly=0x1021, init=0x0000) ====== */
static uint16_t ilink_crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0x0000U;
    uint16_t i;
    uint8_t  j;
    for (i = 0U; i < len; i++) {
        crc ^= ((uint16_t)data[i] << 8);
        for (j = 0U; j < 8U; j++) {
            if (crc & 0x8000U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

/* ====== Module state ====== */
static InverterLinkState  s_state       = ILINK_IDLE;
static InverterLinkResult s_result      = ILINK_RESULT_NONE;
static uint8_t  s_seq                   = 0U;
static uint32_t s_request_tick           = 0U;
static uint8_t  s_link_ok               = 0U;
static uint8_t  s_inv_running           = 0U;

/* RX byte-by-byte parser */
static uint8_t  s_rx_byte;
static uint8_t  s_rx_buf[ILINK_FRAME_SIZE];
static uint8_t  s_rx_idx                = 0U;

/* Startup PING */
static uint32_t s_init_tick              = 0U;
static uint8_t  s_ping_sent             = 0U;

/* ====== Internal helpers ====== */
static void ilink_send(uint8_t payload)
{
    uint8_t frame[ILINK_FRAME_SIZE];
    uint16_t crc;
    frame[0] = ILINK_SYNC0;
    frame[1] = ILINK_SYNC1;
    frame[2] = payload;
    frame[3] = s_seq;
    crc = ilink_crc16(frame, 4U);
    frame[4] = (uint8_t)(crc >> 8);
    frame[5] = (uint8_t)(crc & 0xFFU);
    (void)HAL_UART_Transmit(&huart2, frame, ILINK_FRAME_SIZE, ILINK_TX_TIMEOUT_MS);
}

static void ilink_process_response(uint8_t payload, uint8_t seq)
{
    switch (s_state) {
        case ILINK_WAIT_STOP:
            if (payload == ILINK_RSP_STOPPED) {
                s_state       = ILINK_IDLE;
                s_result      = ILINK_RESULT_STOP_OK;
                s_inv_running = 0U;
            }
            break;
        case ILINK_WAIT_START:
            if (payload == ILINK_RSP_STARTED) {
                s_state       = ILINK_IDLE;
                s_result      = ILINK_RESULT_START_OK;
                s_inv_running = 1U;
            }
            break;
        case ILINK_WAIT_PING:
            if (payload == ILINK_RSP_PONG) {
                s_state  = ILINK_IDLE;
                s_link_ok = 1U;
            }
            break;
        default:
            /* Unsolicited response — ignore */
            break;
    }
    (void)seq;
}

/* ====== Public API ====== */
void InverterLink_Init(void)
{
    s_state       = ILINK_IDLE;
    s_result      = ILINK_RESULT_NONE;
    s_seq         = 0U;
    s_link_ok     = 0U;
    s_inv_running = 0U;
    s_rx_idx      = 0U;
    s_ping_sent   = 0U;
    s_init_tick   = HAL_GetTick();
    s_rx_byte     = 0U;
    (void)HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1U);
}

void InverterLink_RequestStop(void)
{
    s_seq++;
    s_result = ILINK_RESULT_NONE;
    ilink_send(ILINK_CMD_STOP);
    s_state          = ILINK_WAIT_STOP;
    s_request_tick   = HAL_GetTick();
}

void InverterLink_RequestStart(void)
{
    s_seq++;
    s_result = ILINK_RESULT_NONE;
    ilink_send(ILINK_CMD_START);
    s_state          = ILINK_WAIT_START;
    s_request_tick   = HAL_GetTick();
}

void InverterLink_RxByte(uint8_t b)
{
    /* Sync hunt */
    if (s_rx_idx == 0U && b != ILINK_SYNC0) {
        return;
    }
    if (s_rx_idx == 1U && b != ILINK_SYNC1) {
        s_rx_idx = 0U;
        return;
    }

    s_rx_buf[s_rx_idx++] = b;
    if (s_rx_idx < ILINK_FRAME_SIZE) {
        return;
    }
    s_rx_idx = 0U;   /* reset for next frame */

    /* Full frame received — verify CRC */
    uint16_t crc_calc = ilink_crc16(s_rx_buf, 4U);
    uint16_t crc_recv = ((uint16_t)s_rx_buf[4] << 8) | s_rx_buf[5];
    if (crc_calc != crc_recv) {
        return;     /* silently drop bad frame */
    }

    ilink_process_response(s_rx_buf[2], s_rx_buf[3]);
}

void InverterLink_OnRxComplete(void)
{
    InverterLink_RxByte(s_rx_byte);
    (void)HAL_UART_Receive_IT(&huart2, &s_rx_byte, 1U);
}

void InverterLink_Process(void)
{
    uint32_t now;
    uint32_t elapsed;

    /* Startup PING (one-shot, 1 second after init) */
    if (!s_ping_sent) {
        if ((HAL_GetTick() - s_init_tick) >= ILINK_PING_DELAY_MS) {
            s_seq++;
            ilink_send(ILINK_CMD_PING);
            s_state        = ILINK_WAIT_PING;
            s_request_tick = HAL_GetTick();
            s_ping_sent    = 1U;
        }
        return;
    }

    /* Timeout handling for pending requests */
    if (s_state != ILINK_IDLE) {
        now     = HAL_GetTick();
        elapsed = now - s_request_tick;
        if (elapsed >= ILINK_TIMEOUT_MS) {
            switch (s_state) {
                case ILINK_WAIT_STOP:
                    s_result = ILINK_RESULT_TIMEOUT;
                    s_inv_running = 0U;
                    break;
                case ILINK_WAIT_START:
                    s_result = ILINK_RESULT_TIMEOUT;
                    break;
                case ILINK_WAIT_PING:
                    /* link_ok stays 0, but don't block operation */
                    break;
                default:
                    break;
            }
            s_state = ILINK_IDLE;
        }
    }
}

InverterLinkState InverterLink_GetState(void)
{
    return s_state;
}

InverterLinkResult InverterLink_GetResult(void)
{
    InverterLinkResult r = s_result;
    s_result = ILINK_RESULT_NONE;   /* auto-reset after read */
    return r;
}

uint8_t InverterLink_IsInvRunning(void)
{
    return s_inv_running;
}

uint8_t InverterLink_IsLinkOk(void)
{
    return s_link_ok;
}

uint8_t InverterLink_GetStatusByte(void)
{
    uint8_t b = (uint8_t)(s_state & 0x03U);
    if (s_link_ok)     b |= 0x04U;
    if (s_inv_running) b |= 0x08U;
    return b;
}
