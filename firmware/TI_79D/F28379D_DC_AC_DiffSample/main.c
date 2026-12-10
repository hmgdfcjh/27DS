/*
 * main.c
 * LAUNCHXL-F28379D 交直流双板 16-bit 差分同步采样、波形诊断与校准工程
 *
 * 系统时钟: 板载 10 MHz XTAL (_LAUNCHXL_F28379D) -> 200 MHz SYSCLK, 50 MHz LSPCLK
 * 采样节拍: CPUTimer1 硬件中断精确 10.000 kHz (100 us), 每窗口 1000 点 = 100.0 ms
 *           (恰好覆盖 5 个 50 Hz 完整工频周期 / 6 个 60 Hz 周期, 无频谱泄漏)
 *
 * 硬件接线 (对应更新后的 接线.txt):
 *   1. 采样板 1 (DC, ADCD 16-bit 差分, 双 SOC 512 周期预充电):
 *      - J21 Pin1 = ADCIND0 <-> 采样板1 电压+
 *      - J21 Pin3 = ADCIND1 <-> 采样板1 电压-
 *      - J21 Pin5 = ADCIND2 <-> 采样板1 电流+
 *      - J21 Pin7 = ADCIND3 <-> 采样板1 电流-
 *   2. 采样板 2 (AC, ADCA+ADCB 16-bit 差分同步采样):
 *      - J3  Pin9 = ADCINA2 <-> 采样板2 电压+ (ADCA CH2-CH3)
 *      - J3  Pin6 = ADCINA3 <-> 采样板2 电压-
 *      - J3  Pin8 = ADCINB2 <-> 采样板2 电流+ (ADCB CH2-CH3)
 *      - J3  Pin5 = ADCINB3 <-> 采样板2 电流-
 *   3. SSD1306 OLED (80P J1): Pin9=GPIO105(SCL), Pin10=GPIO104(SDA), 0x7A/0x78
 *   4. 外置 4 按键 (80P J2, 内部上拉低有效):
 *      - K1 = 80P Pin15 (GPIO58 / PD7): 切换界面 (0:总览, 1:DC, 2:AC, 3:RAW, 4:SE+按键)
 *      - K2 = 80P Pin17 (GPIO122/ PD4): DC 电流去皮归零
 *      - K3 = 80P Pin18 (GPIO123/ PD0): 冻结/恢复显示
 *      - K4 = 80P Pin19 (GPIO61 / PD1): 清除去皮
 *   5. 串口遥测 SCIA (XDS100v2 COM18, 115200 8N1, GPIO42=TX, GPIO43=RX):
 *      - '?' : 系统信息与当前 DC/AC 校准参数
 *      - 'R' : 读取最新 100ms(1000点) 完整 DC+AC 测量结果
 *      - 'S' : 8 脚 12-bit 单端对地电压诊断 (D0..D3, A2, A3, B2, B3)
 *      - 'W' : 抓取 1 个完整 50Hz 周期 (200 点 @ 10kHz) AC 电压/电流原始波形
 *      - 'A' : 开关 250ms 自动串口数据流
 *      - 'P' : 远程切换 OLED 页面
 */

#include "device.h"
#include "driverlib.h"
#include "calibration.h"
#include "oled_ssd1306.h"
#include <stdint.h>
#include <math.h>

#if !defined(_LAUNCHXL_F28379D)
#error "Must define _LAUNCHXL_F28379D for 10 MHz XTAL -> 200 MHz SYSCLK!"
#endif
#if (DEVICE_OSCSRC_FREQ != 10000000U) || (DEVICE_SYSCLK_FREQ != 200000000U)
#error "Unexpected clock config: expected 10 MHz XTAL -> 200 MHz SYSCLK!"
#endif

/* ---------------- 引脚与采样参数 ---------------- */
#define LED_BLUE_PIN    31U   /* D10 蓝灯 (低有效) */
#define LED_RED_PIN     34U   /* D9  红灯 (低有效) */

#define KEY1_PIN        58U   /* 80P Pin15 -> PD7 */
#define KEY2_PIN        122U  /* 80P Pin17 -> PD4 */
#define KEY3_PIN        123U  /* 80P Pin18 -> PD0 */
#define KEY4_PIN        61U   /* 80P Pin19 -> PD1 */
#define RELAY_PIN       95U   /* 80P Pin42 (J5 Pin42) -> 隔离交流负载继电器 (1=接通, 0=关断) */

#define SAMPLE_FS_HZ    10000UL  /* 精确 10 kHz 同步采样 */
#define WIN_SAMPLES     1000U    /* 100.0 ms = 5 个 50 Hz 周期 / 6 个 60 Hz 周期 */
#define WAVE_LEN        200U     /* 20.0 ms = 1 个 50 Hz 完整周期 */

/* ---------------- 100 ms 窗口累加器与快照 ---------------- */
typedef struct {
    uint32_t dc_v_sum;
    uint32_t dc_i_sum;
    uint16_t dc_v_min, dc_v_max;
    uint16_t dc_i_min, dc_i_max;

    float    ac_v_sum;      /* sum(v_s), v_s = raw - 32768 */
    float    ac_v_sq_sum;   /* sum(v_s^2) */
    float    ac_v_pos_sq;   /* sum((v_s - v0)^2 for v_s > v0) 正半周有效值, 免疫 AMC1311 负半周 -429mV 削顶 */
    float    ac_i_sum;      /* sum(i_s), i_s = raw - 32768 */
    float    ac_i_sq_sum;   /* sum(i_s^2) */
    float    ac_vi_sum;     /* sum(v_s * i_s) */
    int32_t  ac_v_min, ac_v_max;
    int32_t  ac_i_min, ac_i_max;

    uint16_t zc_count;      /* 上升过零次数 */
    uint16_t zc_first_idx;  /* 首次上升过零采样点序号 */
    uint16_t zc_last_idx;   /* 末次上升过零采样点序号 */
    uint16_t count;
} AccWindow;

typedef struct {
    /* DC 通道结果 */
    float    dc_v_raw;
    float    dc_i_raw;
    uint16_t dc_v_pp;
    uint16_t dc_i_pp;
    float    dc_v_diff_mv;
    float    dc_i_diff_mv;
    float    dc_v_cal;
    float    dc_i_cal;
    float    dc_p_cal;

    /* AC 通道结果 */
    float    ac_v_mean_mv;    /* 直流均值 (mV) */
    float    ac_v_rms_ac_mv;  /* 去直流全波有效值 (mV) */
    float    ac_v_rms_pos_mv; /* 正半周有效值 sqrt(2/N * sum_{v>v0} v^2) (mV, 免疫负半周削顶) */
    float    ac_v_min_mv;
    float    ac_v_max_mv;
    float    ac_i_mean_mv;
    float    ac_i_rms_ac_mv;
    float    ac_i_min_mv;
    float    ac_i_max_mv;
    float    ac_v_cal_rms;    /* 校准后 AC 电压有效值 (Vrms) */
    float    ac_i_cal_rms;    /* 校准后 AC 电流有效值 (Arms) */
    float    ac_p_active;     /* 有功功率 (W) */
    float    ac_freq_hz;      /* 实测工频 (Hz) */
} DualResult;

static volatile AccWindow g_acc;
static volatile AccWindow g_snap;
static volatile uint16_t  g_snap_ready = 0U;
static volatile float     g_ac_v_mid_est = 0.0f; /* 上一窗口中点估计, 用于滞回过零检测 */
static volatile uint16_t  g_zc_armed = 0U;

/* 3点中值预滤波状态 (10 kHz 实时剔除单拍脉冲尖峰, 对 50Hz 基波零失真) */
static uint16_t g_m_acv[2] = {32768U, 32768U};
static uint16_t g_m_aci[2] = {32768U, 32768U};
static uint16_t g_m_dcv[2] = {32768U, 32768U};
static uint16_t g_m_dci[2] = {32768U, 32768U};

static inline uint16_t median3_u16(uint16_t a, uint16_t b, uint16_t c)
{
    if (a > b) { uint16_t t = a; a = b; b = t; }
    if (b > c) { b = c; }
    if (a > b) { b = a; }
    return b;
}

/* 波形抓包缓冲 (200 点 = 1 个 50Hz 周期) */
static volatile uint16_t  g_wave_state = 0U; /* 0=idle, 1=capturing, 2=ready */
static volatile uint16_t  g_wave_idx   = 0U;
static uint16_t           g_wave_v[WAVE_LEN];
static uint16_t           g_wave_i[WAVE_LEN];

static DualResult g_res;
static float      g_se_mv[8]   = {0}; /* 0..3: D0..D3, 4: A2, 5: A3, 6: B2, 7: B3 */
static float      g_dc_i_tare  = 0.0f;
static uint16_t   g_page       = 0U;  /* 0=ALL, 1=DC, 2=AC, 3=RAW, 4=SE+KEYS */
static uint16_t   g_hold       = 0U;
static uint16_t   g_relay_on   = 0U;  /* 80P Pin42 (GPIO95) 继电器状态: 上电默认 0 (关断) */
static uint16_t   g_auto_stream= 1U;
static uint16_t   g_key_cnt[4] = {0, 0, 0, 0};
static uint16_t   g_key_prev   = 0x0FU;

/* ---------------- 字符串与定点格式化 ---------------- */
static void fmt_int(char *buf, int32_t val, int *pos)
{
    char tmp[14];
    int n = 0;
    uint32_t u;
    if (val < 0)
    {
        buf[(*pos)++] = '-';
        u = (uint32_t)(-val);
    }
    else
    {
        u = (uint32_t)val;
    }
    if (u == 0UL) { buf[(*pos)++] = '0'; return; }
    while (u > 0UL && n < 12) { tmp[n++] = (char)('0' + (u % 10UL)); u /= 10UL; }
    while (n > 0) { buf[(*pos)++] = tmp[--n]; }
}

static void fmt_fixed(char *buf, float val, uint16_t dec, int show_plus)
{
    int pos = 0;
    float scale = 1.0f;
    uint16_t i;
    int32_t scaled;
    uint32_t u, ip, fp, div = 1UL;

    for (i = 0U; i < dec; i++) { scale *= 10.0f; div *= 10UL; }

    if (val < 0.0f)      { buf[pos++] = '-'; val = -val; }
    else if (show_plus)  { buf[pos++] = '+'; }

    if (val > 200000.0f) val = 200000.0f;
    scaled = (int32_t)(val * scale + 0.5f);
    if (scaled < 0) scaled = 0;
    u  = (uint32_t)scaled;
    ip = u / div;
    fp = u % div;

    fmt_int(buf, (int32_t)ip, &pos);
    if (dec > 0U)
    {
        uint32_t d = div / 10UL;
        buf[pos++] = '.';
        while (d > 0UL)
        {
            buf[pos++] = (char)('0' + ((fp / d) % 10UL));
            d /= 10UL;
        }
    }
    buf[pos] = '\0';
}

static void fmt_hex2(char *buf, uint16_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    buf[0] = hex[(v >> 4) & 0x0FU];
    buf[1] = hex[v & 0x0FU];
    buf[2] = '\0';
}

/* ---------------- SCIA 串口 (COM18, 115200 8N1) ---------------- */
static void scia_init(void)
{
    GPIO_setMasterCore(42U, GPIO_CORE_CPU1);
    GPIO_setMasterCore(43U, GPIO_CORE_CPU1);

    GPIO_setPinConfig(GPIO_43_SCIRXDA);
    GPIO_setDirectionMode(43U, GPIO_DIR_MODE_IN);
    GPIO_setPadConfig(43U, GPIO_PIN_TYPE_PULLUP);
    GPIO_setQualificationMode(43U, GPIO_QUAL_ASYNC);

    GPIO_setPinConfig(GPIO_42_SCITXDA);
    GPIO_setDirectionMode(42U, GPIO_DIR_MODE_OUT);
    GPIO_setPadConfig(42U, GPIO_PIN_TYPE_STD);
    GPIO_setQualificationMode(42U, GPIO_QUAL_ASYNC);

    SCI_performSoftwareReset(SCIA_BASE);
    SCI_setConfig(SCIA_BASE, DEVICE_LSPCLK_FREQ, 115200UL,
                  (SCI_CONFIG_WLEN_8 | SCI_CONFIG_STOP_ONE | SCI_CONFIG_PAR_NONE));
    SCI_resetChannels(SCIA_BASE);
    SCI_resetRxFIFO(SCIA_BASE);
    SCI_resetTxFIFO(SCIA_BASE);
    SCI_enableFIFO(SCIA_BASE);
    SCI_enableModule(SCIA_BASE);
    SCI_performSoftwareReset(SCIA_BASE);
}

static void sci_puts(const char *s)
{
    while (*s) { SCI_writeCharBlockingFIFO(SCIA_BASE, (uint16_t)(*s++)); }
}

static void sci_put_int(int32_t v)
{
    char b[16]; int p = 0; fmt_int(b, v, &p); b[p] = '\0'; sci_puts(b);
}

static void sci_put_fixed(float v, uint16_t dec)
{
    char b[24]; fmt_fixed(b, v, dec, 0); sci_puts(b);
}

/* ---------------- CPUTimer0 (毫秒计时) ---------------- */
static void timer0_init(void)
{
    CPUTimer_stopTimer(CPUTIMER0_BASE);
    CPUTimer_setPeriod(CPUTIMER0_BASE, 0xFFFFFFFFUL);
    CPUTimer_setPreScaler(CPUTIMER0_BASE, 0U);
    CPUTimer_reloadTimerCounter(CPUTIMER0_BASE);
    CPUTimer_startTimer(CPUTIMER0_BASE);
}

static inline uint32_t tick_now(void) { return CPUTimer_getTimerCount(CPUTIMER0_BASE); }
static inline uint32_t tick_elapsed_ms(uint32_t t0)
{
    return (t0 - tick_now()) / (DEVICE_SYSCLK_FREQ / 1000UL);
}

/* ---------------- LED 与外置 4 按键 ---------------- */
static void gpio_io_init(void)
{
    static const uint16_t kpins[4] = { KEY1_PIN, KEY2_PIN, KEY3_PIN, KEY4_PIN };
    uint16_t i;

    GPIO_setMasterCore(LED_BLUE_PIN, GPIO_CORE_CPU1);
    GPIO_setMasterCore(LED_RED_PIN,  GPIO_CORE_CPU1);
    GPIO_setPadConfig(LED_BLUE_PIN, GPIO_PIN_TYPE_STD);
    GPIO_setPadConfig(LED_RED_PIN,  GPIO_PIN_TYPE_STD);
    GPIO_setDirectionMode(LED_BLUE_PIN, GPIO_DIR_MODE_OUT);
    GPIO_setDirectionMode(LED_RED_PIN,  GPIO_DIR_MODE_OUT);
    GPIO_writePin(LED_BLUE_PIN, 1U);
    GPIO_writePin(LED_RED_PIN,  1U);

    GPIO_setPinConfig(GPIO_58_GPIO58);
    GPIO_setPinConfig(GPIO_122_GPIO122);
    GPIO_setPinConfig(GPIO_123_GPIO123);
    GPIO_setPinConfig(GPIO_61_GPIO61);

    for (i = 0U; i < 4U; i++)
    {
        GPIO_setMasterCore(kpins[i], GPIO_CORE_CPU1);
        GPIO_setDirectionMode(kpins[i], GPIO_DIR_MODE_IN);
        GPIO_setPadConfig(kpins[i], GPIO_PIN_TYPE_PULLUP);
        GPIO_setQualificationMode(kpins[i], GPIO_QUAL_6SAMPLE);
    }

    /* 80P Pin42 = GPIO95: 先写低电平再设输出, 杜绝上电毛刺误吸合 */
    GPIO_setMasterCore(RELAY_PIN, GPIO_CORE_CPU1);
    GPIO_setPinConfig(GPIO_95_GPIO95);
    GPIO_setPadConfig(RELAY_PIN, GPIO_PIN_TYPE_STD);
    GPIO_writePin(RELAY_PIN, 0U);
    GPIO_setDirectionMode(RELAY_PIN, GPIO_DIR_MODE_OUT);
    g_relay_on = 0U;
}

static void relay_set(uint16_t on)
{
    g_relay_on = on ? 1U : 0U;
    GPIO_writePin(RELAY_PIN, g_relay_on);
    sci_puts(g_relay_on ? "RELAY=1\r\n" : "RELAY=0\r\n");
}

static uint16_t keys_read_mask(void)
{
    uint16_t m = 0U;
    if (GPIO_readPin(KEY1_PIN)) m |= 0x01U;
    if (GPIO_readPin(KEY2_PIN)) m |= 0x02U;
    if (GPIO_readPin(KEY3_PIN)) m |= 0x04U;
    if (GPIO_readPin(KEY4_PIN)) m |= 0x08U;
    return m;
}

static void keys_poll(void)
{
    uint16_t now = keys_read_mask();
    uint16_t falling = (uint16_t)(g_key_prev & (uint16_t)(~now));
    g_key_prev = now;

    if (falling & 0x01U) { g_key_cnt[0]++; g_page = (g_page + 1U) % 5U; }
    if (falling & 0x02U) { g_key_cnt[1]++; g_dc_i_tare = g_res.dc_i_cal + g_dc_i_tare; }
    if (falling & 0x04U) { g_key_cnt[2]++; g_hold ^= 1U; }
    if (falling & 0x08U) { g_key_cnt[3]++; g_dc_i_tare = 0.0f; }
}

/* ---------------- 三路 ADC (ADCA + ADCB + ADCD) 16-bit 差分配置 ---------------- */
static void adc_reset_acc(volatile AccWindow *a)
{
    a->dc_v_sum = 0UL; a->dc_i_sum = 0UL;
    a->dc_v_min = 65535U; a->dc_v_max = 0U;
    a->dc_i_min = 65535U; a->dc_i_max = 0U;
    a->ac_v_sum = 0.0f; a->ac_v_sq_sum = 0.0f; a->ac_v_pos_sq = 0.0f;
    a->ac_i_sum = 0.0f; a->ac_i_sq_sum = 0.0f;
    a->ac_vi_sum = 0.0f;
    a->ac_v_min = 65535L; a->ac_v_max = -65535L;
    a->ac_i_min = 65535L; a->ac_i_max = -65535L;
    a->zc_count = 0U; a->zc_first_idx = 0U; a->zc_last_idx = 0U;
    a->count = 0U;
}

static inline void adc_trigger_all(void)
{
    /* 同时触发 ADCA (AC V2) 与 ADCB (AC I2) 实现零相位差同步采样, 以及 ADCD (DC V1/I1) */
    ADC_forceSOC(ADCA_BASE, ADC_SOC_NUMBER0);
    ADC_forceSOC(ADCB_BASE, ADC_SOC_NUMBER0);
    ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER0);
    ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER1);
    ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER2);
    ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER3);
}

static void adc_init_all_diff16(void)
{
    uint16_t d;

    /* ADCA: 采样板2 AC 电压 (J3 Pin9=ADCINA2 V2+, Pin6=ADCINA3 V2-) */
    ADC_setPrescaler(ADCA_BASE, ADC_CLK_DIV_4_0);
    ADC_setMode(ADCA_BASE, ADC_RESOLUTION_16BIT, ADC_MODE_DIFFERENTIAL);
    ADC_setInterruptPulseMode(ADCA_BASE, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(ADCA_BASE);

    /* ADCB: 采样板2 AC 电流 (J3 Pin8=ADCINB2 I2+, Pin5=ADCINB3 I2-) */
    ADC_setPrescaler(ADCB_BASE, ADC_CLK_DIV_4_0);
    ADC_setMode(ADCB_BASE, ADC_RESOLUTION_16BIT, ADC_MODE_DIFFERENTIAL);
    ADC_setInterruptPulseMode(ADCB_BASE, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(ADCB_BASE);

    /* ADCD: 采样板1 DC 电压/电流 (J21 Pin1/3 & Pin5/7) */
    ADC_setPrescaler(ADCD_BASE, ADC_CLK_DIV_4_0);
    ADC_setMode(ADCD_BASE, ADC_RESOLUTION_16BIT, ADC_MODE_DIFFERENTIAL);
    ADC_setInterruptPulseMode(ADCD_BASE, ADC_PULSE_END_OF_CONV);
    ADC_enableConverter(ADCD_BASE);

    DEVICE_DELAY_US(1000U);

    /* AC 通道独立模块单通道, 256 周期 (1.28 us) 充裕稳定且零串扰 */
    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2_ADCIN3, 256U);
    ADC_setupSOC(ADCB_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2_ADCIN3, 256U);

    /* DC 通道沿用 512 周期 + 双 SOC 预充电, 彻底消除通道间采保串扰 */
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN0_ADCIN1, 512U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN0_ADCIN1, 512U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER2, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2_ADCIN3, 512U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER3, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2_ADCIN3, 512U);

    ADC_setInterruptSource(ADCD_BASE, ADC_INT_NUMBER1, ADC_SOC_NUMBER3);
    ADC_enableInterrupt(ADCD_BASE, ADC_INT_NUMBER1);
    ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);

    /* 丢弃前 8 次转换以稳定采保电容 */
    for (d = 0U; d < 8U; d++)
    {
        adc_trigger_all();
        while (!ADC_getInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1)) { }
        ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);
    }
    /* 启动一次预采样, 供第一个 10 kHz ISR 读取 */
    adc_trigger_all();
}

/* ---------------- 10.000 kHz 同步采样 ISR (CPUTimer1) ---------------- */
__interrupt void timer1_sample_isr(void)
{
    uint16_t ac_vr_raw = ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER0);
    uint16_t ac_ir_raw = ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER0);
    uint16_t dc_vr_raw = ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER1);
    uint16_t dc_ir_raw = ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER3);
    uint16_t ac_vr, ac_ir, dc_vr, dc_ir;

    /* 立刻触发下一拍同步采样 (零等待、零抖动) */
    ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);
    adc_trigger_all();

    /* 3点中值滤除单点开关毛刺 */
    ac_vr = median3_u16(g_m_acv[0], g_m_acv[1], ac_vr_raw); g_m_acv[0] = g_m_acv[1]; g_m_acv[1] = ac_vr_raw;
    ac_ir = median3_u16(g_m_aci[0], g_m_aci[1], ac_ir_raw); g_m_aci[0] = g_m_aci[1]; g_m_aci[1] = ac_ir_raw;
    dc_vr = median3_u16(g_m_dcv[0], g_m_dcv[1], dc_vr_raw); g_m_dcv[0] = g_m_dcv[1]; g_m_dcv[1] = dc_vr_raw;
    dc_ir = median3_u16(g_m_dci[0], g_m_dci[1], dc_ir_raw); g_m_dci[0] = g_m_dci[1]; g_m_dci[1] = dc_ir_raw;

    /* 波形抓包 (200 点 = 1 个 50 Hz 周期) */
    if (g_wave_state == 1U)
    {
        uint16_t wi = g_wave_idx;
        g_wave_v[wi] = ac_vr;
        g_wave_i[wi] = ac_ir;
        wi++;
        if (wi >= WAVE_LEN)
        {
            g_wave_idx   = WAVE_LEN;
            g_wave_state = 2U;
        }
        else
        {
            g_wave_idx = wi;
        }
    }

    /* DC 通道累加 */
    g_acc.dc_v_sum += dc_vr;
    g_acc.dc_i_sum += dc_ir;
    if (dc_vr < g_acc.dc_v_min) g_acc.dc_v_min = dc_vr;
    if (dc_vr > g_acc.dc_v_max) g_acc.dc_v_max = dc_vr;
    if (dc_ir < g_acc.dc_i_min) g_acc.dc_i_min = dc_ir;
    if (dc_ir > g_acc.dc_i_max) g_acc.dc_i_max = dc_ir;

    /* AC 通道累加 (以 32768 为中心避免浮点大数抵消) */
    {
        int32_t vs_i = (int32_t)ac_vr - 32768L;
        int32_t is_i = (int32_t)ac_ir - 32768L;
        float vs = (float)vs_i;
        float is = (float)is_i;
        float mid = g_ac_v_mid_est;

        float vp = vs - (CAL_AC_V_ZERO_CODE - 32768.0f);
        g_acc.ac_v_sum    += vs;
        g_acc.ac_v_sq_sum += vs * vs;
        if (vp > 0.0f) g_acc.ac_v_pos_sq += vp * vp;
        g_acc.ac_i_sum    += is;
        g_acc.ac_i_sq_sum += is * is;
        g_acc.ac_vi_sum   += vs * is;

        if (vs_i < g_acc.ac_v_min) g_acc.ac_v_min = vs_i;
        if (vs_i > g_acc.ac_v_max) g_acc.ac_v_max = vs_i;
        if (is_i < g_acc.ac_i_min) g_acc.ac_i_min = is_i;
        if (is_i > g_acc.ac_i_max) g_acc.ac_i_max = is_i;

        /* 滞回上升过零检测 (滞回 +-60 LSB ≈ +-5.5 mV) */
        if (!g_zc_armed)
        {
            if (vs < (mid - 60.0f)) g_zc_armed = 1U;
        }
        else
        {
            if (vs > (mid + 60.0f))
            {
                g_zc_armed = 0U;
                if (g_acc.zc_count == 0U) g_acc.zc_first_idx = g_acc.count;
                g_acc.zc_last_idx = g_acc.count;
                g_acc.zc_count++;
            }
        }
    }

    g_acc.count++;
    if (g_acc.count >= WIN_SAMPLES)
    {
        /* 窗口完成: 更新中点估计并提交快照 */
        g_ac_v_mid_est = 0.5f * ((float)g_acc.ac_v_min + (float)g_acc.ac_v_max);
        g_snap = g_acc;
        g_snap_ready = 1U;
        adc_reset_acc(&g_acc);
    }
}

static void timer1_init_10khz(void)
{
    CPUTimer_stopTimer(CPUTIMER1_BASE);
    CPUTimer_setPeriod(CPUTIMER1_BASE, (DEVICE_SYSCLK_FREQ / SAMPLE_FS_HZ) - 1UL);
    CPUTimer_setPreScaler(CPUTIMER1_BASE, 0U);
    CPUTimer_reloadTimerCounter(CPUTIMER1_BASE);
    CPUTimer_setEmulationMode(CPUTIMER1_BASE, CPUTIMER_EMULATIONMODE_STOPAFTERNEXTDECREMENT);
    CPUTimer_enableInterrupt(CPUTIMER1_BASE);

    Interrupt_register(INT_TIMER1, &timer1_sample_isr);
    Interrupt_enable(INT_TIMER1);
    CPUTimer_startTimer(CPUTIMER1_BASE);
}

/* ---------------- 8 脚 12-bit 单端诊断 (暂停 Timer1 -> 测完恢复) ---------------- */
static void adc_diag_single_ended_all(float out_mv[8])
{
    uint32_t sd[4] = {0,0,0,0}, sa[2] = {0,0}, sb[2] = {0,0};
    uint16_t k;

    CPUTimer_stopTimer(CPUTIMER1_BASE);
    DEVICE_DELAY_US(100U);

    ADC_setMode(ADCD_BASE, ADC_RESOLUTION_12BIT, ADC_MODE_SINGLE_ENDED);
    ADC_setMode(ADCA_BASE, ADC_RESOLUTION_12BIT, ADC_MODE_SINGLE_ENDED);
    ADC_setMode(ADCB_BASE, ADC_RESOLUTION_12BIT, ADC_MODE_SINGLE_ENDED);
    DEVICE_DELAY_US(500U);

    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN0, 64U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN1, 64U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER2, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2, 64U);
    ADC_setupSOC(ADCD_BASE, ADC_SOC_NUMBER3, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN3, 64U);
    ADC_setInterruptSource(ADCD_BASE, ADC_INT_NUMBER1, ADC_SOC_NUMBER3);
    ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);

    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2, 64U);
    ADC_setupSOC(ADCA_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN3, 64U);
    ADC_setupSOC(ADCB_BASE, ADC_SOC_NUMBER0, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN2, 64U);
    ADC_setupSOC(ADCB_BASE, ADC_SOC_NUMBER1, ADC_TRIGGER_SW_ONLY, ADC_CH_ADCIN3, 64U);

    for (k = 0U; k < 72U; k++)
    {
        ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER0);
        ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER1);
        ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER2);
        ADC_forceSOC(ADCD_BASE, ADC_SOC_NUMBER3);
        ADC_forceSOC(ADCA_BASE, ADC_SOC_NUMBER0);
        ADC_forceSOC(ADCA_BASE, ADC_SOC_NUMBER1);
        ADC_forceSOC(ADCB_BASE, ADC_SOC_NUMBER0);
        ADC_forceSOC(ADCB_BASE, ADC_SOC_NUMBER1);
        while (!ADC_getInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1)) { }
        ADC_clearInterruptStatus(ADCD_BASE, ADC_INT_NUMBER1);

        if (k >= 8U)
        {
            sd[0] += ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER0);
            sd[1] += ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER1);
            sd[2] += ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER2);
            sd[3] += ADC_readResult(ADCDRESULT_BASE, ADC_SOC_NUMBER3);
            sa[0] += ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER0);
            sa[1] += ADC_readResult(ADCARESULT_BASE, ADC_SOC_NUMBER1);
            sb[0] += ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER0);
            sb[1] += ADC_readResult(ADCBRESULT_BASE, ADC_SOC_NUMBER1);
        }
    }

    {
        float k_mv = (ADC_VREFHI_V * 1000.0f) / (4096.0f * 64.0f);
        out_mv[0] = (float)sd[0] * k_mv; /* D0: DC V+ */
        out_mv[1] = (float)sd[1] * k_mv; /* D1: DC V- */
        out_mv[2] = (float)sd[2] * k_mv; /* D2: DC I+ */
        out_mv[3] = (float)sd[3] * k_mv; /* D3: DC I- */
        out_mv[4] = (float)sa[0] * k_mv; /* A2: AC V+ */
        out_mv[5] = (float)sa[1] * k_mv; /* A3: AC V- */
        out_mv[6] = (float)sb[0] * k_mv; /* B2: AC I+ */
        out_mv[7] = (float)sb[1] * k_mv; /* B3: AC I- */
    }

    /* 恢复三路 16-bit 差分并重启 10 kHz 采样 */
    adc_reset_acc(&g_acc);
    adc_init_all_diff16();
    CPUTimer_startTimer(CPUTIMER1_BASE);
}

/* ---------------- 从 100 ms 快照解算 DC + AC 物理量 ---------------- */
static void compute_dual_result(const AccWindow *s, DualResult *r)
{
    float inv_n = 1.0f / (float)WIN_SAMPLES;
    float lsb_mv = ADC_DIFF_LSB_V * 1000.0f;

    /* ---- DC 板解算 ---- */
    r->dc_v_raw     = (float)s->dc_v_sum * inv_n;
    r->dc_i_raw     = (float)s->dc_i_sum * inv_n;
    r->dc_v_pp      = (uint16_t)(s->dc_v_max - s->dc_v_min);
    r->dc_i_pp      = (uint16_t)(s->dc_i_max - s->dc_i_min);
    r->dc_v_diff_mv = (r->dc_v_raw - 32768.0f) * lsb_mv;
    r->dc_i_diff_mv = (r->dc_i_raw - 32768.0f) * lsb_mv;
    r->dc_v_cal     = CAL_DC_V_SLOPE * (r->dc_v_raw - CAL_DC_V_ZERO_CODE) + CAL_DC_V_OFFSET;
    r->dc_i_cal     = CAL_DC_I_SLOPE * (r->dc_i_raw - CAL_DC_I_ZERO_CODE) + CAL_DC_I_OFFSET - g_dc_i_tare;
    r->dc_p_cal     = r->dc_v_cal * r->dc_i_cal;

    /* ---- AC 板解算 ---- */
    {
        float v_mean = s->ac_v_sum * inv_n;
        float v_ms   = s->ac_v_sq_sum * inv_n;
        float v_var  = v_ms - (v_mean * v_mean);
        float v_pos_ms = 2.0f * s->ac_v_pos_sq * inv_n;

        float i_mean = s->ac_i_sum * inv_n;
        float i_ms   = s->ac_i_sq_sum * inv_n;
        float i_var  = i_ms - (i_mean * i_mean);

        float vi_cov = (s->ac_vi_sum * inv_n) - (v_mean * i_mean);

        float v_rms_ac_lsb  = (v_var  > 0.0f) ? sqrtf(v_var)  : 0.0f;
        float v_rms_pos_lsb = (v_pos_ms > 0.0f) ? sqrtf(v_pos_ms) : 0.0f;
        float i_rms_ac_lsb  = (i_var  > 0.0f) ? sqrtf(i_var)  : 0.0f;

        r->ac_v_mean_mv    = v_mean * lsb_mv;
        r->ac_v_rms_ac_mv  = v_rms_ac_lsb * lsb_mv;
        r->ac_v_rms_pos_mv = v_rms_pos_lsb * lsb_mv;
        r->ac_v_min_mv     = (float)s->ac_v_min * lsb_mv;
        r->ac_v_max_mv     = (float)s->ac_v_max * lsb_mv;

        r->ac_i_mean_mv    = i_mean * lsb_mv;
        r->ac_i_rms_ac_mv  = i_rms_ac_lsb * lsb_mv;
        r->ac_i_min_mv     = (float)s->ac_i_min * lsb_mv;
        r->ac_i_max_mv     = (float)s->ac_i_max * lsb_mv;

#if (CAL_AC_V_HALF_WAVE_MODE != 0U)
        /* 正半周 RMS 模式: 彻底免疫 AMC1311 负半周 -429 mV 削顶, 0~200 Vrms 全程线性 */
        r->ac_v_cal_rms = v_rms_pos_lsb * CAL_AC_V_SLOPE * CAL_AC_V_GAIN_CORR + CAL_AC_V_OFFSET;
        if (r->ac_v_cal_rms < 0.0f) r->ac_v_cal_rms = 0.0f;
#else
        /* 全波交流耦合 RMS 模式 */
        r->ac_v_cal_rms = v_rms_ac_lsb * CAL_AC_V_SLOPE * CAL_AC_V_GAIN_CORR + CAL_AC_V_OFFSET;
        if (r->ac_v_cal_rms < 0.0f) r->ac_v_cal_rms = 0.0f;
#endif
        r->ac_i_cal_rms = i_rms_ac_lsb * CAL_AC_I_SLOPE * CAL_AC_I_GAIN_CORR;
        r->ac_p_active  = vi_cov * (CAL_AC_V_SLOPE * CAL_AC_V_GAIN_CORR) *
                                   (CAL_AC_I_SLOPE * CAL_AC_I_GAIN_CORR);

        /* 工频估算: (过零间隔周期数) * Fs / (末次索引 - 首次索引) */
        if (s->zc_count >= 2U && s->zc_last_idx > s->zc_first_idx && (s->ac_v_max - s->ac_v_min) > 200L)
        {
            r->ac_freq_hz = (float)(s->zc_count - 1U) * (float)SAMPLE_FS_HZ /
                            (float)(s->zc_last_idx - s->zc_first_idx);
        }
        else
        {
            r->ac_freq_hz = 0.0f;
        }
    }
}

/* ---------------- 串口遥测输出 ---------------- */
static void sci_send_info(void)
{
    char hx[4];
    fmt_hex2(hx, oled_get_addr_w());
    sci_puts("INFO,F28379D_DC_AC_DiffSample,SYSCLK=200MHz,XTAL=10MHz,Fs=10kHz,OLED=");
    sci_puts(oled_is_found() ? "OK(0x" : "NONE(0x");
    sci_puts(hx);
    sci_puts("),DC_CAL="); sci_put_int((int32_t)CAL_DC_IS_CALIBRATED);
    sci_puts(",AC_CAL=");  sci_put_int((int32_t)CAL_AC_IS_CALIBRATED);
    sci_puts(",AC_HW=");   sci_put_int((int32_t)CAL_AC_V_HALF_WAVE_MODE);
    sci_puts(",AC_DIV=");  sci_put_fixed(CAL_AC_V_DIV_RATIO, 3U);
    sci_puts(",AC_G=");    sci_put_fixed(CAL_AC_V_GAIN_CORR, 6U);
    sci_puts("\r\n");
}

static void sci_send_result(const char *tag, const DualResult *r)
{
    char hx[4];
    fmt_hex2(hx, keys_read_mask());
    sci_puts(tag);
    sci_puts(",DCV=");      sci_put_fixed(r->dc_v_cal, 4U);
    sci_puts(",DCI=");      sci_put_fixed(r->dc_i_cal, 4U);
    sci_puts(",DCVd_mV=");  sci_put_fixed(r->dc_v_diff_mv, 2U);
    sci_puts(",DCVpp=");    sci_put_int((int32_t)r->dc_v_pp);
    sci_puts(",ACV=");      sci_put_fixed(r->ac_v_cal_rms, 3U);
    sci_puts(",ACI=");      sci_put_fixed(r->ac_i_cal_rms, 4U);
    sci_puts(",ACVrmsAC_mV=");  sci_put_fixed(r->ac_v_rms_ac_mv, 3U);
    sci_puts(",ACVrmsPOS_mV="); sci_put_fixed(r->ac_v_rms_pos_mv, 3U);
    sci_puts(",ACVmean_mV=");   sci_put_fixed(r->ac_v_mean_mv, 2U);
    sci_puts(",ACVmin_mV=");    sci_put_fixed(r->ac_v_min_mv, 2U);
    sci_puts(",ACVmax_mV=");    sci_put_fixed(r->ac_v_max_mv, 2U);
    sci_puts(",ACIrms_mV=");    sci_put_fixed(r->ac_i_rms_ac_mv, 3U);
    sci_puts(",F=");        sci_put_fixed(r->ac_freq_hz, 2U);
    sci_puts(",KEYS=0x");   sci_puts(hx);
    sci_puts(",RLY=");      sci_put_int((int32_t)g_relay_on);
    sci_puts("\r\n");
}

static void sci_send_se(void)
{
    adc_diag_single_ended_all(g_se_mv);
    sci_puts("SE_DC,D0_Vp="); sci_put_fixed(g_se_mv[0], 1U);
    sci_puts(",D1_Vn=");      sci_put_fixed(g_se_mv[1], 1U);
    sci_puts(",D2_Ip=");      sci_put_fixed(g_se_mv[2], 1U);
    sci_puts(",D3_In=");      sci_put_fixed(g_se_mv[3], 1U);
    sci_puts(" | SE_AC,A2_Vp="); sci_put_fixed(g_se_mv[4], 1U);
    sci_puts(",A3_Vn=");         sci_put_fixed(g_se_mv[5], 1U);
    sci_puts(",B2_Ip=");         sci_put_fixed(g_se_mv[6], 1U);
    sci_puts(",B3_In=");         sci_put_fixed(g_se_mv[7], 1U);
    sci_puts("\r\n");
}

static void sci_send_wave(void)
{
    uint16_t i;
    uint32_t t0 = tick_now();
    g_wave_idx   = 0U;
    g_wave_state = 1U;
    while (g_wave_state != 2U && tick_elapsed_ms(t0) < 100UL) { }

    sci_puts("WAVE_BEGIN,N=200,Fs=10000\r\n");
    for (i = 0U; i < WAVE_LEN; i++)
    {
        float v_mv = ((float)g_wave_v[i] - 32768.0f) * (ADC_DIFF_LSB_V * 1000.0f);
        float i_mv = ((float)g_wave_i[i] - 32768.0f) * (ADC_DIFF_LSB_V * 1000.0f);
        sci_put_int((int32_t)i);
        sci_puts(","); sci_put_int((int32_t)g_wave_v[i]);
        sci_puts(","); sci_put_fixed(v_mv, 2U);
        sci_puts(","); sci_put_int((int32_t)g_wave_i[i]);
        sci_puts(","); sci_put_fixed(i_mv, 2U);
        sci_puts("\r\n");
    }
    sci_puts("WAVE_END\r\n");
    g_wave_state = 0U;
}

static void scia_handle_rx(void)
{
    while (SCI_getRxFIFOStatus(SCIA_BASE) != SCI_FIFO_RX0)
    {
        uint16_t ch = SCI_readCharNonBlocking(SCIA_BASE) & 0xFFU;
        if (ch == '?' || ch == 'i' || ch == 'I')      { sci_send_info(); }
        else if (ch == 'S' || ch == 's')              { sci_send_se(); }
        else if (ch == 'R' || ch == 'r')              { sci_send_result("SNAP", &g_res); }
        else if (ch == 'W' || ch == 'w')              { sci_send_wave(); }
        else if (ch == 'A' || ch == 'a')
        {
            g_auto_stream ^= 1U;
            sci_puts(g_auto_stream ? "AUTO=ON\r\n" : "AUTO=OFF\r\n");
        }
        else if (ch == 'P' || ch == 'p')
        {
            g_page = (g_page + 1U) % 5U;
            sci_puts("PAGE="); sci_put_int((int32_t)g_page); sci_puts("\r\n");
        }
        else if (ch == '1' || ch == 'H' || ch == 'h')
        {
            relay_set(1U);
        }
        else if (ch == '0' || ch == 'L' || ch == 'l')
        {
            relay_set(0U);
        }
    }
}

/* ---------------- OLED 5 页 UI ---------------- */
static void oled_draw_ui(void)
{
    char b[24];
    oled_clear();

    oled_fill(0, 0, 127, 9, 1);
    if (g_page == 0U)      oled_str(2, 1, "DC+AC DIFF METER 1/5", 1);
    else if (g_page == 1U) oled_str(2, 1, "DC CHANNEL [CAL] 2/5", 1);
    else if (g_page == 2U) oled_str(2, 1, CAL_AC_IS_CALIBRATED ? "AC CHANNEL [CAL] 3/5" : "AC CHANNEL [RAW] 3/5", 1);
    else if (g_page == 3U) oled_str(2, 1, "ADCD/A/B 16b RAW 4/5", 1);
    else                   oled_str(2, 1, "8-PIN SE & KEYS  5/5", 1);

    if (g_page == 0U)
    {
        /* 总览页: 同屏显示 DC 与 AC */
        oled_str(2, 13, "DC V:", 0); fmt_fixed(b, g_res.dc_v_cal, 3U, 0); oled_str(36, 13, b, 0); oled_str(84, 13, "V", 0);
        oled_str(2, 23, "DC I:", 0); fmt_fixed(b, g_res.dc_i_cal, 3U, 0); oled_str(36, 23, b, 0); oled_str(84, 23, "A", 0);
        oled_hline(0, 127, 33, 1);
        oled_str(2, 37, "AC V:", 0); fmt_fixed(b, g_res.ac_v_cal_rms, 2U, 0); oled_str(36, 37, b, 0); oled_str(84, 37, "Vrms", 0);
        oled_str(2, 47, "AC I:", 0); fmt_fixed(b, g_res.ac_i_cal_rms, 3U, 0); oled_str(36, 47, b, 0); oled_str(84, 47, "Arms", 0);
        oled_str(2, 56, "F:", 0);    fmt_fixed(b, g_res.ac_freq_hz, 1U, 0);   oled_str(16, 56, b, 0); oled_str(50, 56, "Hz", 0);
        oled_str(74, 56, g_hold ? "[HOLD]" : (g_relay_on ? "RLY:ON " : "RLY:OFF"), 0);
    }
    else if (g_page == 1U)
    {
        oled_str(2, 16, "V:", 0); fmt_fixed(b, g_res.dc_v_cal, 3U, 0); oled_str2x(16, 13, b); oled_str(116, 20, "V", 0);
        oled_hline(0, 127, 30, 1);
        oled_str(2, 36, "I:", 0); fmt_fixed(b, g_res.dc_i_cal, 3U, 0); oled_str2x(16, 33, b); oled_str(116, 40, "A", 0);
        oled_hline(0, 127, 51, 1);
        oled_str(2, 55, "P:", 0); fmt_fixed(b, g_res.dc_p_cal, 2U, 0); oled_str(16, 55, b, 0); oled_str(64, 55, "W", 0);
        oled_str(86, 55, g_hold ? "[HOLD]" : "DC16b", 0);
    }
    else if (g_page == 2U)
    {
        oled_str(2, 16, "V:", 0); fmt_fixed(b, g_res.ac_v_cal_rms, 2U, 0); oled_str2x(16, 13, b); oled_str(108, 20, "Vr", 0);
        oled_hline(0, 127, 30, 1);
        oled_str(2, 36, "I:", 0); fmt_fixed(b, g_res.ac_i_cal_rms, 3U, 0); oled_str2x(16, 33, b); oled_str(108, 40, "Ar", 0);
        oled_hline(0, 127, 51, 1);
        oled_str(2, 55, "F:", 0); fmt_fixed(b, g_res.ac_freq_hz, 2U, 0); oled_str(16, 55, b, 0); oled_str(56, 55, "Hz", 0);
        oled_str(80, 55, g_relay_on ? "RLY:ON " : "RLY:OFF", 0);
    }
    else if (g_page == 3U)
    {
        oled_str(2, 13, "DCVd:", 0); fmt_fixed(b, g_res.dc_v_diff_mv, 2U, 1); oled_str(34, 13, b, 0); oled_str(106, 13, "mV", 0);
        oled_str(2, 23, "ACVr:", 0); fmt_fixed(b, g_res.ac_v_rms_ac_mv, 2U, 0); oled_str(34, 23, b, 0); oled_str(106, 23, "mV", 0);
        oled_str(2, 33, "ACMn:", 0); fmt_fixed(b, g_res.ac_v_mean_mv, 1U, 1); oled_str(34, 33, b, 0); oled_str(106, 33, "mV", 0);
        oled_str(2, 43, "Vpk+:", 0); fmt_fixed(b, g_res.ac_v_max_mv, 1U, 1); oled_str(34, 43, b, 0); oled_str(106, 43, "mV", 0);
        oled_str(2, 53, "Vpk-:", 0); fmt_fixed(b, g_res.ac_v_min_mv, 1U, 1); oled_str(34, 53, b, 0); oled_str(106, 53, "mV", 0);
    }
    else
    {
        uint16_t km = keys_read_mask();
        oled_str(2, 13, "D0/1:", 0); fmt_fixed(b, g_se_mv[0], 0U, 0); oled_str(34, 13, b, 0);
        oled_str(64, 13, "/", 0);    fmt_fixed(b, g_se_mv[1], 0U, 0); oled_str(72, 13, b, 0);
        oled_str(2, 23, "A2/3:", 0); fmt_fixed(b, g_se_mv[4], 0U, 0); oled_str(34, 23, b, 0);
        oled_str(64, 23, "/", 0);    fmt_fixed(b, g_se_mv[5], 0U, 0); oled_str(72, 23, b, 0);
        oled_str(2, 33, "B2/3:", 0); fmt_fixed(b, g_se_mv[6], 0U, 0); oled_str(34, 33, b, 0);
        oled_str(64, 33, "/", 0);    fmt_fixed(b, g_se_mv[7], 0U, 0); oled_str(72, 33, b, 0);
        oled_hline(0, 127, 43, 1);
        oled_str(2, 47, "K1-4:", 0);
        b[0] = (km & 1U) ? '1' : '0';
        b[1] = (km & 2U) ? '1' : '0';
        b[2] = (km & 4U) ? '1' : '0';
        b[3] = (km & 8U) ? '1' : '0';
        b[4] = '\0';
        oled_str(36, 47, b, 0);
        oled_str(70, 47, "OLED:", 0);
        fmt_hex2(b, oled_get_addr_w());
        oled_str(102, 47, b, 0);
    }

    oled_flush();
}

int main(void)
{
    uint32_t t_ui, t_led, t_sci;
    uint16_t blue_state = 1U;

    Device_init();      /* 10 MHz XTAL * 40 / 2 = 200 MHz SYSCLK */
    Device_initGPIO();
    Interrupt_initModule();
    Interrupt_initVectorTable();

    timer0_init();
    gpio_io_init();
    scia_init();

    oled_setup();
    if (oled_is_found())
    {
        GPIO_writePin(LED_RED_PIN, 0U);
    }

    adc_reset_acc(&g_acc);
    adc_init_all_diff16();
    timer1_init_10khz();

    EINT;
    ERTM;

    /* 开机测一次 8 脚单端对地电压 */
    adc_diag_single_ended_all(g_se_mv);

    sci_puts("\r\n=== F28379D DC + AC Dual Diff Sample Boot ===\r\n");
    sci_send_info();
    sci_send_se();

    t_ui = t_led = t_sci = tick_now();

    for (;;)
    {
        scia_handle_rx();
        keys_poll();

        if (g_snap_ready)
        {
            AccWindow local_snap;
            DINT;
            local_snap   = g_snap;
            g_snap_ready = 0U;
            EINT;

            if (!g_hold)
            {
                compute_dual_result(&local_snap, &g_res);
            }
        }

        if (tick_elapsed_ms(t_ui) >= 150UL)
        {
            t_ui = tick_now();
            oled_draw_ui();
        }

        if (g_auto_stream && tick_elapsed_ms(t_sci) >= 250UL)
        {
            t_sci = tick_now();
            sci_send_result("DATA", &g_res);
        }

        if (tick_elapsed_ms(t_led) >= 500UL)
        {
            t_led = tick_now();
            blue_state ^= 1U;
            GPIO_writePin(LED_BLUE_PIN, blue_state);
            if (!oled_is_found())
            {
                GPIO_writePin(LED_RED_PIN, blue_state);
            }
        }
    }
}
