#include "serial_debug.h"
#include "uart3.h"
#include "OLED.h"
#include "voltage_control.h"
#include "voltage_sampling.h"
#include "relay.h"
#include "gate_driver.h"
#include <math.h>
#include <string.h>

#define SERIAL_RX_LINE_SIZE              48U
#define SERIAL_RMS_WINDOW_SAMPLES       400U
#define SERIAL_CONTROL_SAMPLES_PER_MS    20U
#define SERIAL_DEFAULT_REPORT_MS        100U
#define SERIAL_MIN_REPORT_MS            100U
#define SERIAL_MAX_REPORT_MS           5000U
#define LINE_RMS_TO_PHASE_PEAK       0.81649658f

volatile float serial_output_frequency_hz = SERIAL_DEBUG_DEFAULT_FREQ_HZ;
volatile float serial_phase_peak_reference_v =
    SERIAL_DEBUG_DEFAULT_LINE_REF_V * LINE_RMS_TO_PHASE_PEAK;

static volatile float rms_u1_square_sum = 0.0f;
static volatile float rms_u1_square_ready = 0.0f;
static volatile u16 rms_sample_count = 0U;
static volatile u8 rms_block_ready = 0U;

static volatile u32 report_sample_count = 0U;
static volatile u32 report_reload_samples =
    SERIAL_DEFAULT_REPORT_MS * SERIAL_CONTROL_SAMPLES_PER_MS;
static volatile u8 report_due = 0U;

static float line_voltage_reference_v = SERIAL_DEBUG_DEFAULT_LINE_REF_V;
static float measured_line_voltage_rms_v = 0.0f;
static float no_load_voltage_v = 0.0f;
static float full_load_voltage_v = 0.0f;
static u8 rms_valid = 0U;
static u8 no_load_valid = 0U;
static u8 full_load_valid = 0U;
static u8 stream_enabled = 0U;
static u8 manual_status_requested = 0U;
static volatile u8 run_request_pending = 0U;
static volatile u8 run_request_value = 0U;
static volatile u8 key_request_pending = 0U;
static volatile u8 key_request_value = 0U;
static char rx_line[SERIAL_RX_LINE_SIZE];
static u8 rx_line_length = 0U;

static void Debug_Write(const char *text)
{
    UART3_WriteString(text);
}

static void Debug_WriteUnsigned(u32 value)
{
    char digits[11];
    u8 count = 0U;

    do
    {
        digits[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while ((value != 0U) && (count < (u8)sizeof(digits)));

    while (count != 0U)
    {
        UART3_SendByte((u8)digits[--count]);
    }
}

static void Debug_WriteFixed(float value, u8 decimals)
{
    u32 scale = 1U;
    u32 scaled;
    u32 integer_part;
    u32 fraction_part;
    u8 index;

    if (value < 0.0f)
    {
        UART3_SendByte((u8)'-');
        value = -value;
    }

    for (index = 0U; index < decimals; index++) scale *= 10U;
    scaled = (u32)(value * (float)scale + 0.5f);
    integer_part = scaled / scale;
    fraction_part = scaled % scale;
    Debug_WriteUnsigned(integer_part);

    if (decimals != 0U)
    {
        UART3_SendByte((u8)'.');
        for (index = decimals; index > 1U; index--)
        {
            u32 divisor = 1U;
            u8 power;
            for (power = 1U; power < index; power++) divisor *= 10U;
            UART3_SendByte((u8)('0' + ((fraction_part / divisor) % 10U)));
        }
        UART3_SendByte((u8)('0' + (fraction_part % 10U)));
    }
}

static u8 Debug_ParseFloat(const char *text, float *value)
{
    float result = 0.0f;
    float fraction_scale = 0.1f;
    u8 has_digit = 0U;
    u8 after_dot = 0U;
    u8 negative = 0U;

    if ((text == 0) || (value == 0)) return 0U;
    if (*text == '-')
    {
        negative = 1U;
        text++;
    }

    while (*text != '\0')
    {
        if ((*text >= '0') && (*text <= '9'))
        {
            has_digit = 1U;
            if (after_dot == 0U)
                result = result * 10.0f + (float)(*text - '0');
            else
            {
                result += (float)(*text - '0') * fraction_scale;
                fraction_scale *= 0.1f;
            }
        }
        else if ((*text == '.') && (after_dot == 0U))
        {
            after_dot = 1U;
        }
        else
        {
            return 0U;
        }
        text++;
    }

    if (has_digit == 0U) return 0U;
    *value = (negative != 0U) ? -result : result;
    return 1U;
}

static void Debug_UpdateRMS(void)
{
    float voltage_square;
    u32 primask;

    if (rms_block_ready == 0U) return;

    primask = __get_PRIMASK();
    __disable_irq();
    voltage_square = rms_u1_square_ready;
    rms_block_ready = 0U;
    if (primask == 0U) __enable_irq();

    measured_line_voltage_rms_v = sqrtf(voltage_square);
    rms_valid = 1U;
}

static void Debug_SendComma(void)
{
    UART3_SendByte((u8)',');
}

static void Debug_SendStatus(u8 inverter_running)
{
    UART3_SendByte((u8)'$');
    Debug_Write(inverter_running != 0U ? "1" : "0");              Debug_SendComma();
    Debug_Write(Relay_Get() != 0U ? "1" : "0");                  Debug_SendComma();
    Debug_Write(VoltageControl_GetClosedLoop() != 0U ? "1" : "0"); Debug_SendComma();
    Debug_WriteFixed(serial_output_frequency_hz, 0U);            Debug_SendComma();
    Debug_WriteFixed(line_voltage_reference_v, 2U);               Debug_SendComma();
    Debug_WriteFixed(measured_line_voltage_rms_v, 2U);            Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetRmsUV(), 2U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetRmsVW(), 2U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetRmsUW(), 2U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetAmplitude(), 4U);          Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetGainU(), 4U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetGainV(), 4U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetGainW(), 4U);              Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetAmplitudeTest(), 3U);      Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetLoadTestGain(), 4U);       Debug_SendComma();
    Debug_WriteUnsigned(VoltageControl_GetCcrU());                Debug_SendComma();
    Debug_WriteUnsigned(VoltageControl_GetCcrV());                Debug_SendComma();
    Debug_WriteUnsigned(VoltageControl_GetCcrW());                Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetPiCompensation(), 4U);     Debug_SendComma();
    Debug_WriteFixed(VoltageControl_GetIntegral(), 4U);           Debug_SendComma();
    Debug_WriteFixed(VoltageSampling_GetOffsetCh1(), 4U);         Debug_SendComma();
    Debug_WriteFixed(VoltageSampling_GetOffsetCh2(), 4U);         Debug_SendComma();
    Debug_WriteFixed(VoltageSampling_GetGainCh1(), 4U);           Debug_SendComma();
    Debug_WriteFixed(VoltageSampling_GetGainCh2(), 4U);           Debug_SendComma();
    Debug_WriteFixed(VoltageSampling_GetAdcVref(), 4U);           Debug_SendComma();
    Debug_Write(VoltageSampling_OffsetsReady() != 0U ? "1" : "0"); Debug_SendComma();
    Debug_WriteUnsigned(VoltageSampling_GetRawMinCh1());          Debug_SendComma();
    Debug_WriteUnsigned(VoltageSampling_GetRawMaxCh1());          Debug_SendComma();
    Debug_WriteUnsigned(VoltageSampling_GetRawMinCh2());          Debug_SendComma();
    Debug_WriteUnsigned(VoltageSampling_GetRawMaxCh2());
    Debug_Write("\r\n");
}

static void Debug_SendRegulation(void)
{
    float regulation;

    if ((no_load_valid == 0U) || (full_load_valid == 0U))
    {
        Debug_Write("ERR: send mark0 at 0A, then mark2 at 2A\r\n");
        return;
    }

    regulation = full_load_voltage_v - no_load_voltage_v;
    if (regulation < 0.0f) regulation = -regulation;
    regulation = regulation / 32.0f * 100.0f;
    Debug_Write("U11=");
    Debug_WriteFixed(no_load_voltage_v, 2U);
    Debug_Write("V U12=");
    Debug_WriteFixed(full_load_voltage_v, 2U);
    Debug_Write("V S11=");
    Debug_WriteFixed(regulation, 3U);
    Debug_Write("% ");
    Debug_Write(regulation <= 0.3f ? "PASS\r\n" : "FAIL\r\n");
}

static void Debug_SendHelp(void)
{
    Debug_Write("Commands:\r\n");
    Debug_Write(" start | stop | reset | status | help\r\n");
    Debug_Write(" relay=0/1 (PD15 low=open, high=connected)\r\n");
    Debug_Write(" freq=20..100 (1Hz step)\r\n");
    Debug_Write(" volt=5..35 (line RMS target)\r\n");
    Debug_Write(" stream=0/1 | period=100..5000 ms\r\n");
    Debug_Write(" mark0 | mark2 | regulation\r\n");
    Debug_Write(" key1 | key2 | key3 | key4 | key5 | key6\r\n");
    Debug_Write(" key1=cursor down/+  key2=cursor up/-\r\n");
    Debug_Write(" key3=frequency lock/unlock\r\n");
    Debug_Write(" key4=run/stop  key5=enter  key6=back\r\n");
    Debug_Write(" reset=software reset of the MCU\r\n");
    Debug_Write(" amptest=0.80..1.05 (use 0.95 for path test)\r\n");
    Debug_Write(" loadtest=1.000..1.030 (use 1.0115 under fixed load)\r\n");
    Debug_Write(" vloop=0/1 (default 0 until ADC is calibrated)\r\n");
    Debug_Write(" vgain1=1..100 | vgain2=1..100 (new modules default 33.3333)\r\n");
    Debug_Write(" adcvref=2.8..3.6\r\n");
    Debug_Write(" voltage ADC: PC0/PA1; current ADC PC2/PC3 disabled\r\n");
}

static void Debug_HandleCommand(char *command)
{
    float parsed;
    u32 integer_value;
    char *cursor;

    for (cursor = command; *cursor != '\0'; cursor++)
    {
        if ((*cursor >= 'A') && (*cursor <= 'Z')) *cursor += (char)('a' - 'A');
    }

    if (strcmp(command, "help") == 0)
    {
        Debug_SendHelp();
    }
    else if (strcmp(command, "status") == 0)
    {
        manual_status_requested = 1U;
    }
    else if (strcmp(command, "start") == 0)
    {
        run_request_value = 1U;
        run_request_pending = 1U;
        Debug_Write("OK: inverter start requested\r\n");
    }
    else if (strcmp(command, "stop") == 0)
    {
        run_request_value = 0U;
        run_request_pending = 1U;
        Debug_Write("OK: inverter stop requested\r\n");
    }
    else if ((strcmp(command, "relay=0") == 0) ||
             (strcmp(command, "relay=1") == 0))
    {
        Relay_Set((command[6] == '1') ? 1U : 0U);
        Debug_Write(command[6] == '1' ?
                    "OK: relay connected (PD15=1)\r\n" :
                    "OK: relay disconnected (PD15=0)\r\n");
        manual_status_requested = 1U;
    }
    else if (strcmp(command, "reset") == 0)
    {
        GateDriver_SetDisabled(1U);
        Relay_Set(0U);
        Debug_Write("OK: resetting MCU\r\n");
        while (USART_GetFlagStatus(USART3, USART_FLAG_TC) == RESET) {}
        NVIC_SystemReset();
    }
    else if ((strlen(command) == 4U) &&
             (command[0] == 'k') && (command[1] == 'e') &&
             (command[2] == 'y') &&
             (command[3] >= '1') && (command[3] <= '6'))
    {
        key_request_value = (u8)(command[3] - '0');
        key_request_pending = 1U;
        Debug_Write("OK: KEY");
        UART3_SendByte((u8)command[3]);
        if (command[3] == '1') Debug_Write(" menu down / parameter +\r\n");
        else if (command[3] == '2') Debug_Write(" menu up / parameter -\r\n");
        else if (command[3] == '3') Debug_Write(" frequency lock/unlock toggle\r\n");
        else if (command[3] == '4') Debug_Write(" inverter run/stop toggle\r\n");
        else if (command[3] == '5') Debug_Write(" enter submenu\r\n");
        else Debug_Write(" back to main menu\r\n");
    }
    else if (strncmp(command, "freq=", 5U) == 0)
    {
        if ((Debug_ParseFloat(command + 5, &parsed) == 0U) ||
            (parsed < SERIAL_DEBUG_MIN_FREQ_HZ) ||
            (parsed > SERIAL_DEBUG_MAX_FREQ_HZ))
        {
            Debug_Write("ERR: freq range is 20..100Hz\r\n");
        }
        else
        {
            integer_value = (u32)(parsed + 0.5f);
            serial_output_frequency_hz = (float)integer_value;
            Debug_Write("OK: F=");
            Debug_WriteUnsigned(integer_value);
            Debug_Write("Hz\r\n");
        }
    }
    else if (strncmp(command, "volt=", 5U) == 0)
    {
        if ((Debug_ParseFloat(command + 5, &parsed) == 0U) ||
            (parsed < SERIAL_DEBUG_MIN_LINE_REF_V) ||
            (parsed > SERIAL_DEBUG_MAX_LINE_REF_V))
        {
            Debug_Write("ERR: volt range is 5..35V RMS\r\n");
        }
        else
        {
            line_voltage_reference_v = parsed;
            serial_phase_peak_reference_v = parsed * LINE_RMS_TO_PHASE_PEAK;
            Debug_Write("OK: REF=");
            Debug_WriteFixed(parsed, 2U);
            Debug_Write("V\r\n");
        }
    }
    else if (strncmp(command, "amptest=", 8U) == 0)
    {
        if ((Debug_ParseFloat(command + 8, &parsed) == 0U) ||
            (parsed < 0.80f) || (parsed > 1.05f))
        {
            Debug_Write("ERR: amptest range is 0.80..1.05\r\n");
        }
        else
        {
            VoltageControl_SetAmplitudeTest(parsed);
            Debug_Write("OK: AMPTEST=");
            Debug_WriteFixed(parsed, 3U);
            Debug_Write("\r\n");
        }
    }
    else if (strncmp(command, "loadtest=", 9U) == 0)
    {
        if ((Debug_ParseFloat(command + 9, &parsed) == 0U) ||
            (parsed < 1.0f) || (parsed > 1.03f))
        {
            Debug_Write("ERR: loadtest range is 1.000..1.030\r\n");
        }
        else
        {
            VoltageControl_SetLoadTestGain(parsed);
            Debug_Write("OK: LOADTEST=");
            Debug_WriteFixed(parsed, 4U);
            Debug_Write("\r\n");
        }
    }
    else if ((strcmp(command, "vloop=0") == 0) ||
             (strcmp(command, "vloop=1") == 0))
    {
        VoltageControl_SetClosedLoop((command[6] == '1') ? 1U : 0U);
        Debug_Write(command[6] == '1' ?
                    "OK: voltage PI enabled\r\n" :
                    "OK: voltage PI disabled\r\n");
    }
    else if (strncmp(command, "vgain1=", 7U) == 0)
    {
        if ((Debug_ParseFloat(command + 7, &parsed) == 0U) ||
            (parsed < 1.0f) || (parsed > 100.0f))
            Debug_Write("ERR: vgain1 range is 1..100\r\n");
        else
        {
            VoltageSampling_SetGainCh1(parsed);
            Debug_Write("OK: GAIN1=");
            Debug_WriteFixed(parsed, 4U);
            Debug_Write("\r\n");
        }
    }
    else if (strncmp(command, "vgain2=", 7U) == 0)
    {
        if ((Debug_ParseFloat(command + 7, &parsed) == 0U) ||
            (parsed < 1.0f) || (parsed > 100.0f))
            Debug_Write("ERR: vgain2 range is 1..100\r\n");
        else
        {
            VoltageSampling_SetGainCh2(parsed);
            Debug_Write("OK: GAIN2=");
            Debug_WriteFixed(parsed, 4U);
            Debug_Write("\r\n");
        }
    }
    else if (strncmp(command, "adcvref=", 8U) == 0)
    {
        if ((Debug_ParseFloat(command + 8, &parsed) == 0U) ||
            (parsed < 2.8f) || (parsed > 3.6f))
            Debug_Write("ERR: adcvref range is 2.8..3.6V\r\n");
        else
        {
            VoltageSampling_SetAdcVref(parsed);
            Debug_Write("OK: ADCVREF=");
            Debug_WriteFixed(parsed, 4U);
            Debug_Write("V\r\n");
        }
    }
    else if ((strcmp(command, "stream=0") == 0) ||
             (strcmp(command, "stream=1") == 0))
    {
        stream_enabled = (command[7] == '1') ? 1U : 0U;
        Debug_Write(stream_enabled != 0U ?
                    "OK: stream on\r\n" : "OK: stream off\r\n");
    }
    else if (strncmp(command, "period=", 7U) == 0)
    {
        if ((Debug_ParseFloat(command + 7, &parsed) == 0U) ||
            (parsed < (float)SERIAL_MIN_REPORT_MS) ||
            (parsed > (float)SERIAL_MAX_REPORT_MS))
        {
            Debug_Write("ERR: period range is 100..5000ms\r\n");
        }
        else
        {
            integer_value = (u32)(parsed + 0.5f);
            report_reload_samples = integer_value * SERIAL_CONTROL_SAMPLES_PER_MS;
            Debug_Write("OK: period=");
            Debug_WriteUnsigned(integer_value);
            Debug_Write("ms\r\n");
        }
    }
    else if (strcmp(command, "mark0") == 0)
    {
        if (rms_valid == 0U) Debug_Write("ERR: RMS data not ready\r\n");
        else
        {
            no_load_voltage_v = measured_line_voltage_rms_v;
            no_load_valid = 1U;
            Debug_Write("OK: U11 saved\r\n");
        }
    }
    else if (strcmp(command, "mark2") == 0)
    {
        if (rms_valid == 0U) Debug_Write("ERR: RMS data not ready\r\n");
        else
        {
            full_load_voltage_v = measured_line_voltage_rms_v;
            full_load_valid = 1U;
            Debug_Write("OK: U12 saved\r\n");
        }
    }
    else if (strcmp(command, "regulation") == 0)
    {
        Debug_SendRegulation();
    }
    else if (command[0] != '\0')
    {
        Debug_Write("ERR: unknown command, send help\r\n");
    }
}

void SerialDebug_Init(void)
{
    serial_output_frequency_hz = SERIAL_DEBUG_DEFAULT_FREQ_HZ;
    line_voltage_reference_v = SERIAL_DEBUG_DEFAULT_LINE_REF_V;
    serial_phase_peak_reference_v =
        SERIAL_DEBUG_DEFAULT_LINE_REF_V * LINE_RMS_TO_PHASE_PEAK;
    Debug_Write("2025 A Power Inverter Debug, USART3 PB10/PB11 115200 8N1\r\n");
    Debug_Write("Default: 50Hz, line RMS reference 32.00V, PWM OFF\r\n");
    Debug_Write("Relay: PD15 active high, default disconnected\r\n");
    Debug_Write("ADC: new voltage modules PC0/PA1, base 1.4990/1.5000V, auto-offset; current sampling OFF\r\n");
    Debug_Write(OLED_CheckConnection() != 0U ?
                "OLED ACK=OK (PB3=SCL PB5=SDA)\r\n" :
                "OLED ACK=FAIL (check PB3/PB5/address/power)\r\n");
    Debug_Write("Send help for commands\r\n");
}

void SerialDebug_SampleISR(float uab, float ubc)
{
    float uca = -uab - ubc;

    rms_u1_square_sum += (uab * uab + ubc * ubc + uca * uca) / 3.0f;
    rms_sample_count++;

    if (rms_sample_count >= SERIAL_RMS_WINDOW_SAMPLES)
    {
        rms_u1_square_ready =
            rms_u1_square_sum / (float)SERIAL_RMS_WINDOW_SAMPLES;
        rms_u1_square_sum = 0.0f;
        rms_sample_count = 0U;
        rms_block_ready = 1U;
    }

    report_sample_count++;
    if (report_sample_count >= report_reload_samples)
    {
        report_sample_count = 0U;
        report_due = 1U;
    }
}

void SerialDebug_Process(u8 inverter_running)
{
    u8 received;

    Debug_UpdateRMS();
    while (UART3_ReadByte(&received) != 0U)
    {
        if ((received == (u8)'\r') || (received == (u8)'\n'))
        {
            if (rx_line_length != 0U)
            {
                rx_line[rx_line_length] = '\0';
                Debug_HandleCommand(rx_line);
                rx_line_length = 0U;
            }
        }
        else if ((received == 8U) || (received == 127U))
        {
            if (rx_line_length != 0U) rx_line_length--;
        }
        else if (rx_line_length < (SERIAL_RX_LINE_SIZE - 1U))
        {
            rx_line[rx_line_length++] = (char)received;

            /* Allow key1..key6 to work in serial tools that do not append CR/LF. */
            if ((rx_line_length == 4U) &&
                ((rx_line[0] == 'k') || (rx_line[0] == 'K')) &&
                ((rx_line[1] == 'e') || (rx_line[1] == 'E')) &&
                ((rx_line[2] == 'y') || (rx_line[2] == 'Y')) &&
                (rx_line[3] >= '1') && (rx_line[3] <= '6'))
            {
                rx_line[rx_line_length] = '\0';
                Debug_HandleCommand(rx_line);
                rx_line_length = 0U;
            }
        }
        else
        {
            rx_line_length = 0U;
            Debug_Write("ERR: command too long\r\n");
        }
    }

    if (manual_status_requested != 0U)
    {
        manual_status_requested = 0U;
        Debug_SendStatus(inverter_running);
    }

    if (report_due != 0U)
    {
        report_due = 0U;
        if (stream_enabled != 0U) Debug_SendStatus(inverter_running);
    }
}

u8 SerialDebug_TakeRunRequest(u8 *run)
{
    if ((run == 0) || (run_request_pending == 0U)) return 0U;
    *run = run_request_value;
    run_request_pending = 0U;
    return 1U;
}

u8 SerialDebug_TakeKeyRequest(u8 *key)
{
    if ((key == 0) || (key_request_pending == 0U)) return 0U;
    *key = key_request_value;
    key_request_pending = 0U;
    return 1U;
}
