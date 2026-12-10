#include "system.h"
#include "serial_debug.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RX_LINE_SIZE       96U
#define TARGET_MIN_V       5.0f
#define TARGET_MAX_V       68.0f

static volatile char s_rx_line[RX_LINE_SIZE];
static volatile uint8_t s_rx_len;
static volatile uint8_t s_line_ready;
static uint8_t s_fault_reported;

extern u8 start_m;
extern u8 start_fi;

static void output_stop(void)
{
    Protection_ForceStop();
}

static uint8_t command_is_immediate(const volatile char *text, uint8_t length)
{
    static const char *const commands[] = {
        "?", "help", "status", "adc", "pwm", "start", "stop", "clear"
    };
    uint32_t i;
    uint32_t j;

    for (i = 0U; i < (sizeof(commands) / sizeof(commands[0])); ++i)
    {
        const char *command = commands[i];
        for (j = 0U; command[j] != '\0' && j < length; ++j)
        {
            if ((char)tolower((unsigned char)text[j]) != command[j])
            {
                break;
            }
        }
        if ((j == length) && (command[j] == '\0'))
        {
            return 1U;
        }
    }
    return 0U;
}

static void print_help(void)
{
    printf("\r\nCommands (115200 8N1):\r\n");
    printf("  help | ?             show this list\r\n");
    printf("  status               controller and feedback status\r\n");
    printf("  adc                  ADC raw, pin voltage and calculated value\r\n");
    printf("  pwm                  TIM1 PWM register status\r\n");
    printf("  start | stop         enable/disable power PWM output\r\n");
    printf("  target <5..68>       set DC voltage target, unit V\r\n");
    printf("  pf on|off            enable/disable power-factor loop\r\n");
    printf("  protect on|off       software voltage/ADC protection\r\n");
    printf("  relay on|off         PD2 relay (start-button controlled)\r\n");
    printf("  relay ac1 on|off     AC1 relay group (CH1+CH2)\r\n");
    printf("  relay ac2 on|off     AC2 relay group (CH3+CH4)\r\n");
    printf("  relay <1-4> on|off   PC0-PC3 relay channel control\r\n");
    printf("  relay all on|off     all PC0-PC3 relays\r\n");
    printf("  relay status         show all relay states\r\n");
    printf("  clear                 clear fault while output is stopped\r\n");
    printf("  reset                 reset the MCU\r\n");
    printf("End a command with CR, LF or ';'. Simple commands also work directly.\r\n");
}

static void print_status(void)
{
    const uint32_t pwm_enabled = ((TIM1->BDTR & TIM_BDTR_MOE) != 0U) ? 1U : 0U;
    const uint8_t fault = Protection_GetFault();

    printf("\r\n[STATUS] output=%s pwm=%s protect=%s fault=%u pf=%s\r\n",
           (start_m != 0U) ? "RUN" : "STOP",
           (pwm_enabled != 0U) ? "ON" : "OFF",
           (Protection_SoftwareEnabled() != 0U) ? "ON" : "OFF",
           (unsigned int)fault,
           (start_fi != 0U) ? "ON" : "OFF");
    printf("fault_text=%s, relay=%s state=%u\r\n",
           Protection_FaultText(fault),
           (Protection_RelayEnabled() != 0U) ? "ON" : "OFF",
           (unsigned int)Protection_StartState());
    printf("PD0_START=%s, PD1_PWM_SD=%s\r\n",
           (GPIO_ReadInputDataBit(GPIOD, GPIO_Pin_0) == Bit_RESET) ? "PRESSED" : "RELEASED",
           (GPIO_ReadOutputDataBit(GPIOD, GPIO_Pin_1) == Bit_SET) ? "ENABLED" : "SHUTDOWN");
    printf("target=%.3fV feedback=%.3fV modulation=%.4f\r\n",
           (double)Tar_Ua, (double)v3, m);
    printf("v1=%.3f v2=%.3f v3=%.3f v4=%.3f\r\n",
           (double)v1, (double)v2, (double)v3, (double)v4);
    printf("oled=AC:%.2f DC:%.2f ST:%u FL:0x%02X\r\n",
           (double)A_RMS, (double)v3,
           Protection_GetFault() ? 3U : Protection_StartState(),
           (unsigned int)Protection_GetFault());
}

static void print_adc(void)
{
    uint32_t i;

    printf("\r\n[ADC]\r\n");
    for (i = 0U; i < ADC_NUM; ++i)
    {
        const float pin_voltage =
            (float)ADC_RAW_12BIT(ADCValue[i]) * ADC_REFERENCE_VOLTAGE /
            (float)ADC_FULL_SCALE_COUNTS;
        printf("CH%lu raw=%u pin=%.4fV\r\n",
               (unsigned long)i,
               (unsigned int)ADCValue[i],
               (double)pin_voltage);
    }
    printf("calculated: v1=%.3f v2=%.3f v3=%.3f v4=%.3f\r\n",
           (double)v1, (double)v2, (double)v3, (double)v4);
}

static void print_pwm(void)
{
    printf("\r\n[PWM] MOE=%u ARR=%lu CCR1=%lu CCR2=%lu CCR3=%lu m=%.4f\r\n",
           ((TIM1->BDTR & TIM_BDTR_MOE) != 0U) ? 1U : 0U,
           (unsigned long)TIM1->ARR,
           (unsigned long)TIM1->CCR1,
           (unsigned long)TIM1->CCR2,
           (unsigned long)TIM1->CCR3,
           m);
}

static char *skip_spaces(char *text)
{
    while ((*text == ' ') || (*text == '\t'))
    {
        ++text;
    }
    return text;
}

static void lowercase(char *text)
{
    while (*text != '\0')
    {
        *text = (char)tolower((unsigned char)*text);
        ++text;
    }
}

static void execute_command(char *line)
{
    char *argument;
    char *end_pointer;
    float value;
    size_t length;

    line = skip_spaces(line);
    length = strlen(line);
    while ((length > 0U) && ((line[length - 1U] == ' ') || (line[length - 1U] == '\t')))
    {
        line[--length] = '\0';
    }
    lowercase(line);

    if (line[0] == '\0')
    {
        return;
    }
    if ((strcmp(line, "help") == 0) || (strcmp(line, "?") == 0))
    {
        print_help();
    }
    else if (strcmp(line, "status") == 0)
    {
        print_status();
    }
    else if (strcmp(line, "adc") == 0)
    {
        print_adc();
    }
    else if (strcmp(line, "pwm") == 0)
    {
        print_pwm();
    }
    else if (strcmp(line, "stop") == 0)
    {
        output_stop();
        printf("\r\nOK: output stopped\r\n");
    }
    else if (strcmp(line, "start") == 0)
    {
        if (Protection_StartOutput() == 0U)
        {
            output_stop();
            printf("\r\nDENIED: fault=0x%02X %s; check hardware then clear\r\n",
                   (unsigned int)Protection_GetFault(),
                   Protection_FaultText(Protection_GetFault()));
        }
        else
        {
            printf("\r\nOK: output started, target=%.3fV\r\n", (double)Tar_Ua);
        }
    }
    else if (strncmp(line, "target", 6U) == 0)
    {
        argument = skip_spaces(line + 6);
        value = strtof(argument, &end_pointer);
        end_pointer = skip_spaces(end_pointer);
        if ((argument == end_pointer) || (*end_pointer != '\0') ||
            (value < TARGET_MIN_V) || (value > TARGET_MAX_V))
        {
            printf("\r\nERR: use target <%.0f..%.0f>\r\n",
                   (double)TARGET_MIN_V, (double)TARGET_MAX_V);
        }
        else
        {
            Tar_Ua = value;
            printf("\r\nOK: target=%.3fV\r\n", (double)Tar_Ua);
        }
    }
    else if (strncmp(line, "pf", 2U) == 0)
    {
        argument = skip_spaces(line + 2);
        if (strcmp(argument, "on") == 0)
        {
            start_fi = 1U;
            printf("\r\nOK: PF loop on\r\n");
        }
        else if (strcmp(argument, "off") == 0)
        {
            start_fi = 0U;
            printf("\r\nOK: PF loop off\r\n");
        }
        else
        {
            printf("\r\nERR: use pf on or pf off\r\n");
        }
    }
    else if (strncmp(line, "protect", 7U) == 0)
    {
        argument = skip_spaces(line + 7);
        if (strcmp(argument, "on") == 0)
        {
            Protection_SetSoftwareEnabled(1U);
            printf("\r\nOK: software voltage/ADC protection on\r\n");
        }
        else if (strcmp(argument, "off") == 0)
        {
            Protection_SetSoftwareEnabled(0U);
            printf("\r\nWARNING: software voltage/ADC protection OFF; PD2 remains active\r\n");
        }
        else
        {
            printf("\r\nERR: use protect on or protect off\r\n");
        }
    }
    else if (strncmp(line, "relay", 5U) == 0)
    {
        argument = skip_spaces(line + 5);
        if (strcmp(argument, "on") == 0)
        {
            Protection_RelayOn();
            printf("\r\nOK: PD2 relay on\r\n");
        }
        else if (strcmp(argument, "off") == 0)
        {
            Protection_RelayOff();
            printf("\r\nOK: PD2 relay off\r\n");
        }
        else if (strcmp(argument, "ac1 on") == 0)
        {
            Relay_AC1_On();
            printf("\r\nOK: AC1 relay group (CH1+CH2) on\r\n");
        }
        else if (strcmp(argument, "ac1 off") == 0)
        {
            Relay_AC1_Off();
            printf("\r\nOK: AC1 relay group (CH1+CH2) off\r\n");
        }
        else if (strcmp(argument, "ac2 on") == 0)
        {
            Relay_AC2_On();
            printf("\r\nOK: AC2 relay group (CH3+CH4) on\r\n");
        }
        else if (strcmp(argument, "ac2 off") == 0)
        {
            Relay_AC2_Off();
            printf("\r\nOK: AC2 relay group (CH3+CH4) off\r\n");
        }
        else if (strcmp(argument, "all on") == 0)
        {
            Relay_AllOn();
            printf("\r\nOK: all PC relays on\r\n");
        }
        else if (strcmp(argument, "all off") == 0)
        {
            Relay_AllOff();
            printf("\r\nOK: all PC relays off\r\n");
        }
        else if (strcmp(argument, "status") == 0)
        {
            uint8_t i;
            printf("\r\n[RELAY] PD2=%s", (Protection_RelayEnabled() != 0U) ? "ON" : "OFF");
            for (i = 1U; i <= RELAY_CH_COUNT; i++)
            {
                printf(" CH%u=%s", i, (Relay_GetState(i) != 0U) ? "ON" : "OFF");
            }
            printf("\r\n");
        }
        else if ((argument[0] >= '1') && (argument[0] <= '4'))
        {
            uint8_t ch = (uint8_t)(argument[0] - '0');
            char *action = skip_spaces(argument + 1);
            if (strcmp(action, "on") == 0)
            {
                Relay_On(ch);
                printf("\r\nOK: relay CH%u on\r\n", ch);
            }
            else if (strcmp(action, "off") == 0)
            {
                Relay_Off(ch);
                printf("\r\nOK: relay CH%u off\r\n", ch);
            }
            else
            {
                printf("\r\nERR: use relay <1-4> on|off\r\n");
            }
        }
        else
        {
            printf("\r\nERR: use relay on|off, relay <1-4> on|off, relay all on|off, relay status\r\n");
        }
    }
    else if (strcmp(line, "clear") == 0)
    {
        if ((start_m != 0U) || ((TIM1->BDTR & TIM_BDTR_MOE) != 0U))
        {
            printf("\r\nDENIED: send stop before clear\r\n");
        }
        else
        {
            if (Protection_Clear() != 0U)
            {
                s_fault_reported = 0U;
                printf("\r\nOK: fault cleared\r\n");
            }
            else
            {
                printf("\r\nDENIED: PD2 protect is active or PWM is not fully stopped\r\n");
            }
        }
    }
    else if (strcmp(line, "reset") == 0)
    {
        printf("\r\nRESET: MCU will reboot now...\r\n");
        while ((USART1->SR & USART_FLAG_TC) == 0U) {}
        NVIC_SystemReset();
        while (1) {}
    }
    else
    {
        printf("\r\nERR: unknown command '%s' (send help)\r\n", line);
    }
    printf("> ");
}

void SerialDebug_Init(void)
{
    output_stop();
    s_rx_len = 0U;
    s_line_ready = 0U;
    s_fault_reported = 0U;

    printf("\r\nSingle-phase rectifier serial debugger\r\n");
    printf("PA9=USART1_TX, PA10=USART1_RX, 115200 8N1\r\n");
    printf("Power PWM is OFF after reset. Send help for commands.\r\n> ");
}

void SerialDebug_Process(void)
{
    char local_line[RX_LINE_SIZE];
    uint8_t i;
    uint8_t length;

    if (Protection_GetFault() != 0U)
    {
        output_stop();
        if (s_fault_reported == 0U)
        {
            s_fault_reported = 1U;
            printf("\r\nFAULT: PWM stopped, code=0x%02X %s\r\n> ",
                   (unsigned int)Protection_GetFault(),
                   Protection_FaultText(Protection_GetFault()));
        }
    }

    if (s_line_ready == 0U)
    {
        return;
    }

    USART_ITConfig(USART1, USART_IT_RXNE, DISABLE);
    length = s_rx_len;
    for (i = 0U; (i < length) && (i < (RX_LINE_SIZE - 1U)); ++i)
    {
        local_line[i] = s_rx_line[i];
    }
    local_line[i] = '\0';
    s_rx_len = 0U;
    s_line_ready = 0U;
    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

    execute_command(local_line);
}

void USART1_IRQHandler(void)
{
    char received;

    if (USART_GetITStatus(USART1, USART_IT_RXNE) == RESET)
    {
        return;
    }

    received = (char)(USART_ReceiveData(USART1) & 0x00FFU);
    if (s_line_ready != 0U)
    {
        return;
    }

    if ((received == '\r') || (received == '\n') || (received == ';'))
    {
        if (s_rx_len != 0U)
        {
            s_line_ready = 1U;
        }
    }
    else if ((received == '\b') || (received == 0x7FU))
    {
        if (s_rx_len != 0U)
        {
            --s_rx_len;
        }
    }
    else if ((received >= 0x20) && (received <= 0x7E))
    {
        if (s_rx_len < (RX_LINE_SIZE - 1U))
        {
            s_rx_line[s_rx_len++] = received;
            if (command_is_immediate(s_rx_line, s_rx_len) != 0U)
            {
                s_line_ready = 1U;
            }
        }
        else
        {
            s_rx_len = 0U;
        }
    }
}
