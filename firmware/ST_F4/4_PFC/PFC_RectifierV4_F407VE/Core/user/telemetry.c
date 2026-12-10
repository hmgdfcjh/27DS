#include "telemetry.h"
#include "usart.h"
#include "control.h"
#include "control_pfc.h"
#include "adc_calib.h"
#include "adc_convert.h"
#include "debug_capture.h"
#include "pfc_phase_lut.h"
#include "inverter_link.h"
#include <string.h>

#define TELEMETRY_DECIMATION       ((uint16_t)(PWM_FREQ_HZ / TELEMETRY_RATE_HZ))
#define TELEMETRY_BUF_DEPTH        4U
#define COMMAND_FRAME_SIZE         8U
#define DEBUG_FRAME_SIZE           32U

#define COMMAND_SYNC_0             0xC3U
#define COMMAND_SYNC_1             0x3CU
#define COMMAND_VERSION            0x01U

#define DEBUG_SYNC_0               0xD6U
#define DEBUG_SYNC_1               0x6DU
#define DEBUG_VERSION              0x01U
#define DEBUG_TYPE_HEADER          0x01U
#define DEBUG_TYPE_SAMPLE          0x02U
#define DEBUG_TYPE_END             0x03U
#define DEBUG_TYPE_ACK             0x04U

#define COMMAND_STATUS_OK          0x00U
#define COMMAND_STATUS_FAULT       0x01U
#define COMMAND_STATUS_ADC         0x02U
#define COMMAND_STATUS_NO_CAPTURE  0x03U
#define COMMAND_STATUS_BUSY        0x04U
#define COMMAND_STATUS_UNKNOWN     0x7FU

#define FLAG_PFC_ENABLED           0x01U
#define FLAG_PWM_ACTIVE            0x02U
#define FLAG_FAULT                 0x04U
#define FLAG_ADC_READY             0x08U
#define FLAG_LED0                  0x10U
#define FLAG_LED1                  0x20U
#define FLAG_LED2                  0x40U
#define FLAG_PHASE_LOCKED          0x80U

#define TX_KIND_NONE               0U
#define TX_KIND_TELEMETRY          1U
#define TX_KIND_ACK                2U
#define TX_KIND_DUMP               3U

static uint8_t s_frames[TELEMETRY_BUF_DEPTH][TELEMETRY_FRAME_SIZE];
static uint8_t s_debug_frame[DEBUG_FRAME_SIZE];
static volatile uint8_t s_head;
static volatile uint8_t s_tail;
static volatile uint8_t s_tx_busy;
static volatile uint8_t s_tx_kind;
static uint16_t s_decimation;
static uint8_t s_sequence;

static uint8_t s_rx_byte;
static uint8_t s_command_frame[COMMAND_FRAME_SIZE];
static volatile uint8_t s_command_index;
static volatile uint8_t s_pending_command;
static volatile uint8_t s_pending_sequence;
static volatile uint8_t s_pending_argument;

static uint8_t s_ack_pending;
static uint8_t s_ack_command;
static uint8_t s_ack_sequence;
static uint8_t s_ack_status;

static uint8_t s_dump_active;
static uint8_t s_dump_stage;
static uint16_t s_dump_index;

extern volatile uint16_t adc_value[];

static uint16_t crc16_ccitt(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFFU;
    uint16_t i;
    uint8_t bit;

    for (i = 0U; i < length; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (bit = 0U; bit < 8U; bit++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static uint16_t scale_u16(float value, float scale)
{
    float scaled = value * scale;

    if (scaled <= 0.0f) return 0U;
    if (scaled >= 65535.0f) return 65535U;
    return (uint16_t)(scaled + 0.5f);
}

static int16_t scale_i16(float value, float scale)
{
    float scaled = value * scale;

    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    return (int16_t)((scaled >= 0.0f) ? (scaled + 0.5f) : (scaled - 0.5f));
}

static void put_u16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)(value & 0xFFU);
    dst[1] = (uint8_t)((value >> 8) & 0xFFU);
    dst[2] = (uint8_t)((value >> 16) & 0xFFU);
    dst[3] = (uint8_t)(value >> 24);
}

static uint8_t read_keys(void)
{
    uint8_t keys = 0U;

    if (HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET) keys |= 0x01U;
    if (HAL_GPIO_ReadPin(KEY2_GPIO_Port, KEY2_Pin) == GPIO_PIN_RESET) keys |= 0x02U;
    if (HAL_GPIO_ReadPin(KEY3_GPIO_Port, KEY3_Pin) == GPIO_PIN_RESET) keys |= 0x04U;
    if (HAL_GPIO_ReadPin(KEY4_GPIO_Port, KEY4_Pin) == GPIO_PIN_RESET) keys |= 0x08U;
    return keys;
}

static uint8_t read_flags(void)
{
    uint8_t flags = 0U;

    if (Control_IsPfcEnabled()) flags |= FLAG_PFC_ENABLED;
    if (ControlPfc_IsPwmArmed()) flags |= FLAG_PWM_ACTIVE;
    if (Control_IsFault()) flags |= FLAG_FAULT;
    if (AdcCalib_IsReady()) flags |= FLAG_ADC_READY;
    if (HAL_GPIO_ReadPin(LED0_GPIO_Port, LED0_Pin) == GPIO_PIN_SET) flags |= FLAG_LED0;
    if (HAL_GPIO_ReadPin(LED1_GPIO_Port, LED1_Pin) == GPIO_PIN_SET) flags |= FLAG_LED1;
    if (HAL_GPIO_ReadPin(LED2_GPIO_Port, LED2_Pin) == GPIO_PIN_SET) flags |= FLAG_LED2;
    if (PfcPhase_IsLocked()) flags |= FLAG_PHASE_LOCKED;
    return flags;
}

static uint8_t capture_wire_state(void)
{
    return s_dump_active ? 3U : DebugCapture_GetState();
}

static void command_parser_push(uint8_t value)
{
    uint16_t received_crc;

    if (s_command_index == 0U) {
        if (value == COMMAND_SYNC_0) {
            s_command_frame[0] = value;
            s_command_index = 1U;
        }
        return;
    }
    if (s_command_index == 1U) {
        if (value == COMMAND_SYNC_1) {
            s_command_frame[1] = value;
            s_command_index = 2U;
        } else {
            s_command_index = (value == COMMAND_SYNC_0) ? 1U : 0U;
        }
        return;
    }

    s_command_frame[s_command_index++] = value;
    if (s_command_index < COMMAND_FRAME_SIZE) {
        return;
    }
    s_command_index = 0U;
    received_crc = (uint16_t)s_command_frame[6]
                 | ((uint16_t)s_command_frame[7] << 8);
    if ((s_command_frame[2] != COMMAND_VERSION) ||
        (received_crc != crc16_ccitt(s_command_frame, 6U))) {
        return;
    }
    if (s_pending_command == 0U) {
        s_pending_command = s_command_frame[3];
        s_pending_sequence = s_command_frame[4];
        s_pending_argument = s_command_frame[5];
    }
}

static void process_pending_command(void)
{
    uint8_t command;
    uint8_t sequence;
    uint8_t argument;
    uint8_t status = COMMAND_STATUS_OK;
    uint32_t primask;

    if (s_pending_command == 0U) {
        return;
    }

    primask = __get_PRIMASK();
    __disable_irq();
    command = s_pending_command;
    sequence = s_pending_sequence;
    argument = s_pending_argument;
    s_pending_command = 0U;
    if (primask == 0U) {
        __enable_irq();
    }
    (void)argument;

    switch (command) {
    case TELEMETRY_CMD_PING:
        break;
    case TELEMETRY_CMD_STOP:
        Control_StopPfc();
        break;
    case TELEMETRY_CMD_CLEAR:
        Control_ClearFault();
        break;
    case TELEMETRY_CMD_START:
        if (s_dump_active) {
            status = COMMAND_STATUS_BUSY;
        } else if (!AdcCalib_IsReady()) {
            status = COMMAND_STATUS_ADC;
        } else if (Control_IsFault() || !Control_StartPfc()) {
            status = COMMAND_STATUS_FAULT;
        }
        break;
    case TELEMETRY_CMD_DUMP:
        if (s_dump_active) {
            status = COMMAND_STATUS_BUSY;
        } else if (DebugCapture_GetState() != DEBUG_CAPTURE_FROZEN) {
            status = COMMAND_STATUS_NO_CAPTURE;
        } else {
            s_dump_active = 1U;
            s_dump_stage = 0U;
            s_dump_index = 0U;
        }
        break;
    case TELEMETRY_CMD_ARM:
        if (Control_IsPfcEnabled() || s_dump_active) {
            status = COMMAND_STATUS_BUSY;
        } else {
            DebugCapture_Arm();
        }
        break;
    default:
        status = COMMAND_STATUS_UNKNOWN;
        break;
    }

    s_ack_command = command;
    s_ack_sequence = sequence;
    s_ack_status = status;
    s_ack_pending = 1U;
}

static void finish_debug_crc(void)
{
    put_u16(&s_debug_frame[30], crc16_ccitt(s_debug_frame, 30U));
}

static void build_debug_common(uint8_t type, uint16_t index)
{
    memset(s_debug_frame, 0, sizeof(s_debug_frame));
    s_debug_frame[0] = DEBUG_SYNC_0;
    s_debug_frame[1] = DEBUG_SYNC_1;
    s_debug_frame[2] = DEBUG_VERSION;
    s_debug_frame[3] = type;
    put_u16(&s_debug_frame[4], index);
}

static void build_ack_frame(void)
{
    build_debug_common(DEBUG_TYPE_ACK, 0U);
    s_debug_frame[6] = s_ack_command;
    s_debug_frame[7] = s_ack_status;
    s_debug_frame[8] = s_ack_sequence;
    s_debug_frame[9] = Control_GetFaultCode();
    s_debug_frame[10] = capture_wire_state();
    put_u16(&s_debug_frame[12], DebugCapture_GetCount());
    finish_debug_crc();
}

static void build_dump_header(void)
{
    build_debug_common(DEBUG_TYPE_HEADER, 0U);
    put_u16(&s_debug_frame[6], DebugCapture_GetCount());
    put_u16(&s_debug_frame[8], DEBUG_CAPTURE_SAMPLE_RATE_HZ);
    put_u16(&s_debug_frame[10], DebugCapture_GetFaultCode());
    put_u16(&s_debug_frame[12], DebugCapture_GetState());
    put_u32(&s_debug_frame[14], DebugCapture_GetFreezeTickMs());
    put_u16(&s_debug_frame[18], DEBUG_CAPTURE_SAMPLE_COUNT);
    put_u16(&s_debug_frame[20], (uint16_t)sizeof(DebugCaptureSample));
    put_u16(&s_debug_frame[22], scale_u16(ControlPfc_GetVdcRef(), 10.0f));
    finish_debug_crc();
}

static void build_dump_sample(uint16_t index)
{
    DebugCaptureSample sample;

    build_debug_common(DEBUG_TYPE_SAMPLE, index);
    memset(&sample, 0, sizeof(sample));
    (void)DebugCapture_GetSample(index, &sample);
    put_u16(&s_debug_frame[6], sample.iac_raw);
    put_u16(&s_debug_frame[8], sample.vdc_raw);
    put_u16(&s_debug_frame[10], sample.vac_raw);
    put_u16(&s_debug_frame[12], sample.idc_raw);
    put_u16(&s_debug_frame[14], (uint16_t)sample.vac_deci_v);
    put_u16(&s_debug_frame[16], (uint16_t)sample.iac_centi_a);
    put_u16(&s_debug_frame[18], sample.vdc_deci_v);
    put_u16(&s_debug_frame[20], (uint16_t)sample.idc_centi_a);
    put_u16(&s_debug_frame[22], (uint16_t)sample.modulation_1e4);
    put_u16(&s_debug_frame[24], (uint16_t)sample.phase_1e4);
    put_u16(&s_debug_frame[26], (uint16_t)sample.iref_centi_a);
    put_u16(&s_debug_frame[28], sample.iamp_centi_a);
    finish_debug_crc();
}

static void build_dump_end(void)
{
    build_debug_common(DEBUG_TYPE_END, DebugCapture_GetCount());
    put_u16(&s_debug_frame[6], DebugCapture_GetCount());
    put_u16(&s_debug_frame[8], DebugCapture_GetFaultCode());
    finish_debug_crc();
}

void Telemetry_Init(void)
{
    s_head = 0U;
    s_tail = 0U;
    s_tx_busy = 0U;
    s_tx_kind = TX_KIND_NONE;
    s_decimation = 0U;
    s_sequence = 0U;
    s_command_index = 0U;
    s_pending_command = 0U;
    s_ack_pending = 0U;
    s_dump_active = 0U;
    s_dump_stage = 0U;
    s_dump_index = 0U;
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

void Telemetry_PushISR(void)
{
    uint8_t head;
    uint8_t next;
    uint8_t *frame;
    uint16_t crc;

    if (++s_decimation < TELEMETRY_DECIMATION) return;
    s_decimation = 0U;

    head = s_head;
    next = (uint8_t)((head + 1U) % TELEMETRY_BUF_DEPTH);
    if (next == s_tail) {
        s_sequence++;
        return;
    }

    frame = s_frames[head];
    frame[0] = 0xA5U;
    frame[1] = 0x5AU;
    frame[2] = TELEMETRY_PROTOCOL_VERSION;
    frame[3] = s_sequence++;
    frame[4] = read_flags();
    frame[5] = read_keys();
    frame[6] = Control_GetFaultCode();
    frame[7] = capture_wire_state();
    put_u32(&frame[8], HAL_GetTick() / 1000U);
    put_u16(&frame[12], scale_u16(pfc_vac_rms, 10.0f));
    put_u16(&frame[14], scale_u16(pfc_vbus, 10.0f));
    put_u16(&frame[16], (uint16_t)scale_i16(pfc_il, 100.0f));
    put_u16(&frame[18], (uint16_t)scale_i16(pfc_vac, 10.0f));
    put_u16(&frame[20], (uint16_t)scale_i16(pfc_mod, 10000.0f));
    put_u16(&frame[22], scale_u16(ControlPfc_GetVdcRef(), 10.0f));
    put_u16(&frame[24], scale_u16(pfc_iac_rms, 100.0f));
    put_u16(&frame[26], adc_value[ADC_PFC_IAC_DMA_IDX]);
    put_u16(&frame[28], (uint16_t)scale_i16(pfc_idc, 100.0f));
    put_u16(&frame[30], adc_value[ADC_PFC_IDC_DMA_IDX]);
    put_u16(&frame[32], (uint16_t)scale_i16(pfc_input_power_w, 10.0f));
    /* V4 additions: inverter link status + coordination flags */
    frame[34] = InverterLink_GetStatusByte();
    frame[35] = Control_GetInverterCoordByte();
    crc = crc16_ccitt(frame, TELEMETRY_FRAME_SIZE - 2U);
    put_u16(&frame[36], crc);
    s_head = next;
}

void Telemetry_Send(void)
{
    uint8_t tail;
    HAL_StatusTypeDef status;

    process_pending_command();
    if (s_tx_busy != 0U) {
        return;
    }

    if (s_ack_pending) {
        build_ack_frame();
        s_tx_kind = TX_KIND_ACK;
        s_tx_busy = 1U;
        status = HAL_UART_Transmit_DMA(&huart1, s_debug_frame, DEBUG_FRAME_SIZE);
        if (status != HAL_OK) {
            s_tx_busy = 0U;
            s_tx_kind = TX_KIND_NONE;
        }
        return;
    }

    if (s_dump_active) {
        if (s_dump_stage == 0U) {
            build_dump_header();
        } else if (s_dump_stage == 1U) {
            build_dump_sample(s_dump_index);
        } else {
            build_dump_end();
        }
        s_tx_kind = TX_KIND_DUMP;
        s_tx_busy = 1U;
        status = HAL_UART_Transmit_DMA(&huart1, s_debug_frame, DEBUG_FRAME_SIZE);
        if (status != HAL_OK) {
            s_tx_busy = 0U;
            s_tx_kind = TX_KIND_NONE;
        }
        return;
    }

    if (s_tail == s_head) {
        return;
    }
    tail = s_tail;
    s_tx_kind = TX_KIND_TELEMETRY;
    s_tx_busy = 1U;
    status = HAL_UART_Transmit_DMA(&huart1, s_frames[tail], TELEMETRY_FRAME_SIZE);
    if (status != HAL_OK) {
        s_tx_busy = 0U;
        s_tx_kind = TX_KIND_NONE;
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1) {
        command_parser_push(s_rx_byte);
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
    } else if (huart == &huart2) {
        InverterLink_OnRxComplete();
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    uint8_t tail;

    if (huart != &huart1) return;

    if (s_tx_kind == TX_KIND_TELEMETRY) {
        tail = s_tail;
        if (tail != s_head) {
            s_tail = (uint8_t)((tail + 1U) % TELEMETRY_BUF_DEPTH);
        }
    } else if (s_tx_kind == TX_KIND_ACK) {
        s_ack_pending = 0U;
    } else if (s_tx_kind == TX_KIND_DUMP) {
        if (s_dump_stage == 0U) {
            s_dump_stage = (DebugCapture_GetCount() > 0U) ? 1U : 2U;
        } else if (s_dump_stage == 1U) {
            s_dump_index++;
            if (s_dump_index >= DebugCapture_GetCount()) {
                s_dump_stage = 2U;
            }
        } else {
            s_dump_active = 0U;
            s_dump_stage = 0U;
            s_dump_index = 0U;
            s_tail = s_head;
        }
    }
    s_tx_kind = TX_KIND_NONE;
    s_tx_busy = 0U;
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1) {
        s_tx_kind = TX_KIND_NONE;
        s_tx_busy = 0U;
        s_command_index = 0U;
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
    }
}
