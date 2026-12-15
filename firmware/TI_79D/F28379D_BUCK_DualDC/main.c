#include <stdbool.h>
#include <stdint.h>

#include "buck.h"
#include "device.h"
#include "driverlib.h"
#include "voltage_calibration.h"

#if !defined(_LAUNCHXL_F28379D) || (DEVICE_SYSCLK_FREQ != 200000000UL)
#error "Select the LAUNCHXL-F28379D CPU1 flash configuration."
#endif

#define SAMPLE_HZ     BUCK_SAMPLE_HZ
#define WINDOW_TICKS  1000U
#define ADC_ACQ_CYCLES 512U
#define WARMUP_TICKS  8U
#define SCI_BAUD      115200UL
#define RUN_LED_PIN   31U  /* D10 blue, active low */
#define FAULT_LED_PIN 34U  /* D9 red, active low */
#define RUN_LED_HZ    2UL
#define RUN_LED_HALF_PERIOD_TICKS (SAMPLE_HZ / (2UL * RUN_LED_HZ))

#if (SAMPLE_HZ % (2UL * RUN_LED_HZ)) != 0UL
#error "The sample timer must provide an integer number of ticks per LED half period."
#endif

typedef enum
{
    VOLTAGE_03,
    CURRENT_03,
    VOLTAGE_04,
    CURRENT_04,
    CHANNEL_COUNT
} Channel;

typedef struct
{
    uint32_t sum;
    uint16_t min_code;
    uint16_t max_code;
} ChannelStats;

typedef struct
{
    uint32_t sequence;
    uint16_t samples;
    ChannelStats channel[CHANNEL_COUNT];
} Window;

static Window active_window;
static uint16_t window_ticks;
static uint16_t run_led_ticks;
#if !defined(BUCK_PWM_ONLY)
static uint16_t warmup_ticks = WARMUP_TICKS;
#endif
static uint32_t sequence;
static volatile Window published_window;
static volatile bool window_ready;

static void led_init(void)
{
    GPIO_setMasterCore(RUN_LED_PIN, GPIO_CORE_CPU1);
    GPIO_setMasterCore(FAULT_LED_PIN, GPIO_CORE_CPU1);
    GPIO_setPinConfig(GPIO_31_GPIO31);
    GPIO_setPinConfig(GPIO_34_GPIO34);
    GPIO_setPadConfig(RUN_LED_PIN, GPIO_PIN_TYPE_STD);
    GPIO_setPadConfig(FAULT_LED_PIN, GPIO_PIN_TYPE_STD);

    // Preload the inactive levels before enabling either output driver.
    GPIO_writePin(RUN_LED_PIN, 1U);
    GPIO_writePin(FAULT_LED_PIN, 1U);
    GPIO_setDirectionMode(RUN_LED_PIN, GPIO_DIR_MODE_OUT);
    GPIO_setDirectionMode(FAULT_LED_PIN, GPIO_DIR_MODE_OUT);
}

static void reset_window(void)
{
    uint16_t channel;
    active_window.samples = 0U;
    for (channel = 0U; channel < CHANNEL_COUNT; ++channel)
    {
        active_window.channel[channel].sum = 0UL;
        active_window.channel[channel].min_code = UINT16_MAX;
        active_window.channel[channel].max_code = 0U;
    }
}

#if !defined(BUCK_PWM_ONLY)
static inline void add_code(Channel channel, uint16_t code)
{
    ChannelStats *stats = &active_window.channel[channel];
    stats->sum += code;
    if (code < stats->min_code)
    {
        stats->min_code = code;
    }
    if (code > stats->max_code)
    {
        stats->max_code = code;
    }
}

static void configure_converter(uint32_t base)
{
    ADC_setPrescaler(base, ADC_CLK_DIV_4_0);
    ADC_setMode(base, ADC_RESOLUTION_16BIT, ADC_MODE_DIFFERENTIAL);
    ADC_setSOCPriority(base, ADC_PRI_ALL_HIPRI);
    ADC_setInterruptPulseMode(base, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(base);
}

static void configure_pair(uint32_t base, ADC_SOCNumber precharge,
                           ADC_SOCNumber result, ADC_Channel input)
{
    ADC_setupSOC(base, precharge, ADC_TRIGGER_SW_ONLY, input, ADC_ACQ_CYCLES);
    ADC_setupSOC(base, result, ADC_TRIGGER_SW_ONLY, input, ADC_ACQ_CYCLES);
}

static void configure_completion_flag(uint32_t base, ADC_SOCNumber last_soc)
{
    ADC_setInterruptSource(base, ADC_INT_NUMBER1, last_soc);
    ADC_clearInterruptStatus(base, ADC_INT_NUMBER1);
    ADC_enableInterrupt(base, ADC_INT_NUMBER1);
}

static void adc_init(void)
{
    configure_converter(ADCA_BASE);
    configure_converter(ADCB_BASE);
    configure_converter(ADCD_BASE);
    DEVICE_DELAY_US(1000U);

    // SMP-27AD-03, ADCD: J21-1/3 voltage and J21-5/7 current.
    configure_pair(ADCD_BASE, ADC_SOC_NUMBER0, ADC_SOC_NUMBER1, ADC_CH_ADCIN0_ADCIN1);
    configure_pair(ADCD_BASE, ADC_SOC_NUMBER2, ADC_SOC_NUMBER3, ADC_CH_ADCIN2_ADCIN3);
    // SMP-27AD-04, J3 positions 9/6 voltage (ADCA) and 8/5 current (ADCB).
    configure_pair(ADCA_BASE, ADC_SOC_NUMBER0, ADC_SOC_NUMBER1, ADC_CH_ADCIN2_ADCIN3);
    configure_pair(ADCB_BASE, ADC_SOC_NUMBER0, ADC_SOC_NUMBER1, ADC_CH_ADCIN2_ADCIN3);

    // Poll these EOC flags in the timer ISR. No ADC CPU interrupt is enabled.
    configure_completion_flag(ADCA_BASE, ADC_SOC_NUMBER1);
    configure_completion_flag(ADCB_BASE, ADC_SOC_NUMBER1);
    configure_completion_flag(ADCD_BASE, ADC_SOC_NUMBER3);
}

static inline void start_conversions(void)
{
    ADC_forceMultipleSOC(ADCA_BASE, ADC_FORCE_SOC0 | ADC_FORCE_SOC1);
    ADC_forceMultipleSOC(ADCB_BASE, ADC_FORCE_SOC0 | ADC_FORCE_SOC1);
    ADC_forceMultipleSOC(ADCD_BASE, ADC_FORCE_SOC0 | ADC_FORCE_SOC1 |
                         ADC_FORCE_SOC2 | ADC_FORCE_SOC3);
}
#endif

__interrupt void sample_tick(void)
{
    CPUTimer_clearOverflowFlag(CPUTIMER1_BASE);
    if (++run_led_ticks == RUN_LED_HALF_PERIOD_TICKS)
    {
        run_led_ticks = 0U;
        GPIO_togglePin(RUN_LED_PIN);
    }

#if defined(BUCK_PWM_ONLY)
    // Run the same slew and link watchdog without reading floating ADC pins.
    Buck_tick();
#else
    bool complete = ADC_getInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1) &&
                    ADC_getInterruptStatus(ADCB_BASE, ADC_INT_NUMBER1) &&
                    ADC_getInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);
    if (complete)
    {
        // Take the second conversion of each pair and discard the precharge result.
        uint16_t v03 = ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER1);
        uint16_t i03 = ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER3);
        uint16_t v04 = ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER1);
        uint16_t i04 = ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER1);

        ADC_clearInterruptStatus(ADCA_BASE, ADC_INT_NUMBER1);
        ADC_clearInterruptStatus(ADCB_BASE, ADC_INT_NUMBER1);
        ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);
        start_conversions();

        if (warmup_ticks == 0U)
        {
            Buck_tick(true, v03, v04, i04);
            add_code(VOLTAGE_03, v03);
            add_code(CURRENT_03, i03);
            add_code(VOLTAGE_04, v04);
            add_code(CURRENT_04, i04);
            ++active_window.samples;
        }
    }
    else if (warmup_ticks == 0U)
    {
        Buck_tick(false, 0U, 0U, 0U);
    }

    if (warmup_ticks != 0U)
    {
        --warmup_ticks;
        return;
    }
#endif

    if (++window_ticks == WINDOW_TICKS)
    {
#if defined(BUCK_PWM_ONLY)
        // Only this profile publishes a healthy timer window with zero ADC samples.
        bool complete_window = true;
#else
        bool complete_window = active_window.samples == WINDOW_TICKS;
#endif
        Buck_setWindowReady(complete_window);
        GPIO_writePin(FAULT_LED_PIN, complete_window && Buck_status().faults == 0U ? 1U : 0U);
        // Publish even empty windows so faults and run state remain observable.
        active_window.sequence = ++sequence;
        published_window = active_window;
        window_ready = true;
        window_ticks = 0U;
        reset_window();
    }
}

static void timer_init(void)
{
    CPUTimer_stopTimer(CPUTIMER1_BASE);
    CPUTimer_setPeriod(CPUTIMER1_BASE, DEVICE_SYSCLK_FREQ / SAMPLE_HZ - 1UL);
    CPUTimer_setPreScaler(CPUTIMER1_BASE, 0U);
    CPUTimer_reloadTimerCounter(CPUTIMER1_BASE);
    CPUTimer_setEmulationMode(CPUTIMER1_BASE, CPUTIMER_EMULATIONMODE_STOPAFTERNEXTDECREMENT);
    CPUTimer_clearOverflowFlag(CPUTIMER1_BASE);
    Interrupt_register(INT_TIMER1, &sample_tick);
    Interrupt_enable(INT_TIMER1);
    CPUTimer_enableInterrupt(CPUTIMER1_BASE);
    CPUTimer_startTimer(CPUTIMER1_BASE);
}

static void serial_init(void)
{
    // XDS100v2 backchannel: SCIA TX on GPIO42 and RX on GPIO43.
    GPIO_setMasterCore(42U, GPIO_CORE_CPU1);
    GPIO_setPinConfig(GPIO_42_SCITXDA);
    GPIO_setPadConfig(42U, GPIO_PIN_TYPE_STD);
    GPIO_setDirectionMode(42U, GPIO_DIR_MODE_OUT);
    GPIO_setMasterCore(43U, GPIO_CORE_CPU1);
    GPIO_setPinConfig(GPIO_43_SCIRXDA);
    GPIO_setPadConfig(43U, GPIO_PIN_TYPE_PULLUP);
    GPIO_setQualificationMode(43U, GPIO_QUAL_ASYNC);

    SCI_performSoftwareReset(SCIA_BASE);
    SCI_setConfig(SCIA_BASE, DEVICE_LSPCLK_FREQ, SCI_BAUD,
                  SCI_CONFIG_WLEN_8 | SCI_CONFIG_STOP_ONE | SCI_CONFIG_PAR_NONE);
    SCI_resetChannels(SCIA_BASE);
    SCI_resetRxFIFO(SCIA_BASE);
    SCI_resetTxFIFO(SCIA_BASE);
    SCI_enableFIFO(SCIA_BASE);
    SCI_enableModule(SCIA_BASE);
    SCI_performSoftwareReset(SCIA_BASE);
}

static bool is_request_command(char command)
{
    if (command == BUCK_START_COMMAND || command == BUCK_UPDATE_COMMAND)
    {
        return true;
    }
#if defined(BUCK_VOLTAGE_LOOP)
    if (command == BUCK_OPEN_START_COMMAND || command == BUCK_OPEN_UPDATE_COMMAND)
    {
        return true;
    }
#endif
    return false;
}

static void apply_buck_line(const char *line, uint16_t length)
{
    uint16_t request = 0U;
    uint16_t index;
    if (length == 4U && is_request_command(line[0]))
    {
        for (index = 1U; index < length; ++index)
        {
            if (line[index] < '0' || line[index] > '9')
            {
                return;
            }
            request = request * 10U + (uint16_t)(line[index] - '0');
        }
    }
    else if (length != 1U || (line[0] != 'S' && line[0] != 'R' && line[0] != 'K'))
    {
        return;
    }

    DINT;
    Buck_command(line[0], request);
    EINT;
}

static void poll_serial(void)
{
    static char command[4];
    static uint16_t length;
    static bool discard;
    uint16_t remaining = 16U;

    while (remaining-- != 0U)
    {
        if (SCI_getOverflowStatus(SCIA_BASE) ||
            (SCI_getRxStatus(SCIA_BASE) & SCI_RXSTATUS_ERROR) != 0U)
        {
            DINT;
            Buck_serialError();
            EINT;
            SCI_performSoftwareReset(SCIA_BASE);
            SCI_resetRxFIFO(SCIA_BASE);
            SCI_clearOverflowStatus(SCIA_BASE);
            length = 0U;
            discard = true;
            return;
        }
        if (SCI_getRxFIFOStatus(SCIA_BASE) == SCI_FIFO_RX0)
        {
            return;
        }

        char byte = (char)(SCI_readCharNonBlocking(SCIA_BASE) & 0xFFU);
        if (byte == '\n')
        {
            if (!discard)
            {
                apply_buck_line(command, length);
            }
            length = 0U;
            discard = false;
        }
        else if (!discard && length < 4U)
        {
            command[length++] = byte;
        }
        else
        {
            discard = true;
        }
    }
}

static void send_text(const char *text)
{
    for (; *text != '\0'; ++text)
    {
        SCI_writeCharBlockingFIFO(SCIA_BASE, (uint16_t)*text);
    }
}

static void send_decimal(uint32_t value)
{
    uint16_t digits[10];
    uint16_t count = 0U;
    do
    {
        digits[count++] = (uint16_t)('0' + value % 10UL);
        value /= 10UL;
    } while (value != 0UL);

    while (count != 0U)
    {
        SCI_writeCharBlockingFIFO(SCIA_BASE, digits[--count]);
    }
}

static void send_number(uint32_t value)
{
    SCI_writeCharBlockingFIFO(SCIA_BASE, ',');
    send_decimal(value);
}

static void send_voltage(const Window *window, Channel channel,
                         const VoltageCalibration *calibration)
{
    int32_t rounded_uv = 0L;

    if (window->samples != 0U)
    {
        float average = (float)window->channel[channel].sum / (float)window->samples;
        float voltage_uv = (average - CALIBRATION_CODE_CENTER) * calibration->slope_uv_per_code
                           + calibration->offset_uv;
        rounded_uv = (int32_t)(voltage_uv + (voltage_uv < 0.0f ? -0.5f : 0.5f));
    }

    SCI_writeCharBlockingFIFO(SCIA_BASE, ',');
    if (rounded_uv < 0L)
    {
        SCI_writeCharBlockingFIFO(SCIA_BASE, '-');
        send_decimal(0UL - (uint32_t)rounded_uv);
    }
    else
    {
        send_decimal((uint32_t)rounded_uv);
    }
}

static void send_window(const Window *window, const BuckStatus *buck)
{
    uint16_t channel;
    send_text(BUCK_FRAME_TAG);
    send_number(window->sequence);
    send_number(window->samples);
    for (channel = 0U; channel < CHANNEL_COUNT; ++channel)
    {
        const ChannelStats *stats = &window->channel[channel];
        send_number(stats->sum);
        send_number(window->samples == 0U ? 0U : stats->min_code);
        send_number(stats->max_code);
    }
    send_voltage(window, VOLTAGE_03, &CAL_03_J21);
    send_voltage(window, VOLTAGE_04, &CAL_04_J3);
    send_number(buck->running ? 1U : 0U);
    send_number(buck->target_permille);
    send_number(buck->applied_permille);
    send_number(buck->faults);
#if defined(BUCK_VOLTAGE_LOOP)
    send_number(buck->target_decivolts);
    send_number(buck->reference_mv);
#endif
    send_text("\r\n");
}

int main(void)
{
    Device_init();
    Device_initGPIO();
    Buck_init();
    Interrupt_initModule();
    Interrupt_initVectorTable();

    led_init();
    serial_init();
#if !defined(BUCK_PWM_ONLY)
    adc_init();
#endif
    reset_window();
#if !defined(BUCK_PWM_ONLY)
    start_conversions();
#endif
    timer_init();
    EINT;
    ERTM;

    for (;;)
    {
        poll_serial();
        if (window_ready)
        {
            Window window;
            BuckStatus buck;
            DINT;
            window = published_window;
            buck = Buck_status();
            window_ready = false;
            EINT;
            send_window(&window, &buck);
        }
    }
}
