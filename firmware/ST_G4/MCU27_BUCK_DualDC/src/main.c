#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "stm32g474_regs.h"
#include "voltage_calibration.h"
#include "buck.h"
#include "oled.h"

/* ============================================================================
 * MCU-27-01 (STM32G474VET6) Buck 双模（开环/闭环）控制与双屏 OLED 控制台固件
 *
 * 硬件映射（严格对照 docs/boards/MCU-27_27电赛主控核心板/SCH_Schematic1_2026-12-08.pdf）：
 *   - ADC4  (CN17, PE14+/PE15-, ADC4_IN1/IN2  差分) : 输入电压 Vin
 *   - ADC10 (CN22, PD14+/PD8-,  ADC4_IN11/12  差分) : 输入电流 Iin
 *   - ADC8  (CN14, PD10+/PD11-, ADC4_IN7/IN8  差分) : 输出电压 Vout
 *   - ADC9  (CN18, PD12+/PD13-, ADC4_IN9/IN10 差分) : 输出电流 Iout（含 5A/7A 两档软件过流保护）
 *   - PWM1 (CN3)  : PA8 = HRTIM1_CHA1 (PH), PA9 = HRTIM1_CHA2 (PL), PD7 = PWM1_DIS (高有效关断)
 *   - LPUART1 (H6 无线 DAPLink) : PB10 RX / PB11 TX, 115200 8N1, BUCKCL5 协议兼容上位机
 *   - I2C1 双 OLED : PA15 SCL / PB9 SDA
 *       屏 1 (0x3C, 1.3" SH1106, col_offset=2) : 输入/输出电压电流实时监测
 *       屏 2 (0x3D, 0.96" SSD1306, col_offset=0): 控制菜单（开/闭环、目标值、步进、按键提示）
 *   - 4 按键 (低电平有效，PCB 丝印) :
 *       LEFT  (SW3/PE0) : 切换开环（停机时）
 *       RIGHT (SW6/PE6) : 切换闭环（停机时）
 *       UP    (SW4/PE2) : 启动输出 / 确认应用当前设定值
 *       DOWN  (SW5/PE1) : 紧急停机（最高优先级）/ 停机时复位故障
 *   - 旋钮编码器 SW7 : PB6/PB7 (TIM4 ×4) 左右旋转调占空比/电压；PD2 按下切换精调/粗调
 *   - 指示灯 (低有效) : PE5=RUN (2Hz), PE4=ALM (故障/窗口异常), PE3=COM (串口活动)
 *   - 蜂鸣器 (高有效) : PE7 (TMB12A05 5V 有源蜂鸣器)
 * ============================================================================ */

void *memset(void *dst, int c, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    while (n--) {
        *p++ = (uint8_t)c;
    }
    return dst;
}

/* ---------- 常量定义 ---------- */
#define WINDOW_SAMPLES        1000U
#define ADC_MID_CODE          32768U
#define UART_RX_BUF_SIZE      64U

#define BTN_UP_BIT            (1U << 0)  /* SW4 / PE2 */
#define BTN_DOWN_BIT          (1U << 1)  /* SW5 / PE1 */
#define BTN_LEFT_BIT          (1U << 2)  /* SW3 / PE0 */
#define BTN_RIGHT_BIT         (1U << 3)  /* SW6 / PE6 */
#define BTN_ENC_BIT           (1U << 4)  /* SW7 / PD2 */

/* ---------- 全局时钟与节拍 ---------- */
static uint32_t g_sysclk_hz = 16000000UL;
static volatile uint32_t g_ms_ticks = 0;
static volatile uint32_t g_isr_subtick = 0;
static volatile uint32_t g_run_led_ticks = 0;
static volatile uint8_t  g_run_led_state = 0;
static volatile bool     g_adc_ready = false;

/* ---------- 100 ms (1000点) 采样窗口快照 ---------- */
typedef struct {
    uint32_t seq;
    uint16_t samples;
    uint32_t vin_sum;
    uint16_t vin_min;
    uint16_t vin_max;
    uint32_t iin_sum;
    uint16_t iin_min;
    uint16_t iin_max;
    uint32_t vout_sum;
    uint16_t vout_min;
    uint16_t vout_max;
    uint32_t iout_sum;
    uint16_t iout_min;
    uint16_t iout_max;
} WindowSnapshot;

static uint32_t g_acc_seq = 0;
static uint16_t g_acc_samples = 0;
static uint32_t g_acc_vin_sum = 0;
static uint16_t g_acc_vin_min = 0xFFFFU;
static uint16_t g_acc_vin_max = 0U;
static uint32_t g_acc_iin_sum = 0;
static uint16_t g_acc_iin_min = 0xFFFFU;
static uint16_t g_acc_iin_max = 0U;
static uint32_t g_acc_vout_sum = 0;
static uint16_t g_acc_vout_min = 0xFFFFU;
static uint16_t g_acc_vout_max = 0U;
static uint32_t g_acc_iout_sum = 0;
static uint16_t g_acc_iout_min = 0xFFFFU;
static uint16_t g_acc_iout_max = 0U;

static volatile WindowSnapshot g_pub_win;
static volatile bool g_win_ready = false;

/* ---------- LPUART1 接收环形缓冲（由 10 kHz SysTick 抽干 FIFO，防 OLED 刷新丢字节） ---------- */
static volatile uint8_t g_rx_buf[UART_RX_BUF_SIZE];
static volatile uint8_t g_rx_head = 0;
static volatile uint8_t g_rx_tail = 0;
static volatile bool    g_rx_hw_err = false;

/* ---------- GPIO 辅助 ---------- */
static void gpio_set_mode(GPIO_TypeDef *port, uint32_t pin, uint32_t mode) {
    port->MODER = (port->MODER & ~(3UL << (pin * 2UL))) | ((mode & 3UL) << (pin * 2UL));
}

static void gpio_set_otype(GPIO_TypeDef *port, uint32_t pin, uint32_t od) {
    if (od) {
        port->OTYPER |= (1UL << pin);
    } else {
        port->OTYPER &= ~(1UL << pin);
    }
}

static void gpio_set_speed(GPIO_TypeDef *port, uint32_t pin, uint32_t spd) {
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << (pin * 2UL))) | ((spd & 3UL) << (pin * 2UL));
}

static void gpio_set_pupd(GPIO_TypeDef *port, uint32_t pin, uint32_t pupd) {
    port->PUPDR = (port->PUPDR & ~(3UL << (pin * 2UL))) | ((pupd & 3UL) << (pin * 2UL));
}

static void gpio_set_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af) {
    uint32_t idx = pin >> 3;
    uint32_t shift = (pin & 7UL) * 4UL;
    port->AFR[idx] = (port->AFR[idx] & ~(0xFUL << shift)) | ((af & 0xFUL) << shift);
}

static void busy_delay_cycles(uint32_t cycles) {
    while (cycles--) {
        __asm__ volatile ("nop");
    }
}

/* 仅用于初始化阶段（SysTick 尚未启动或处于启动早期） */
static void busy_delay_ms(uint32_t ms) {
    uint32_t loops_per_ms = g_sysclk_hz / 4000UL;
    while (ms--) {
        busy_delay_cycles(loops_per_ms);
    }
}

/* ---------- 板载 LED（低有效）与非阻塞蜂鸣器（PE7 高有效） ---------- */
static inline void led_run(uint32_t on) { GPIOE->BSRR = on ? (1UL << (5 + 16)) : (1UL << 5); }
static inline void led_alm(uint32_t on) { GPIOE->BSRR = on ? (1UL << (4 + 16)) : (1UL << 4); }
static inline void led_com(uint32_t on) { GPIOE->BSRR = on ? (1UL << (3 + 16)) : (1UL << 3); }
static inline void buzz_set(uint32_t on) { GPIOE->BSRR = on ? (1UL << 7) : (1UL << (7 + 16)); }

static uint32_t g_buzz_end_ms = 0;
static bool     g_buzz_active = false;
static uint8_t  g_buzz_repeat = 0;
static uint32_t g_buzz_next_ms = 0;
static uint32_t g_buzz_dur_ms = 0;

static void buzz_trigger(uint32_t dur_ms, uint8_t count) {
    uint32_t now = g_ms_ticks;
    g_buzz_dur_ms = dur_ms;
    g_buzz_repeat = (count > 1U) ? (uint8_t)(count - 1U) : 0U;
    g_buzz_end_ms = now + dur_ms;
    g_buzz_active = true;
    buzz_set(1);
}

static void buzz_poll(void) {
    uint32_t now = g_ms_ticks;
    if (g_buzz_active) {
        if ((int32_t)(now - g_buzz_end_ms) >= 0) {
            buzz_set(0);
            g_buzz_active = false;
            if (g_buzz_repeat > 0U) {
                g_buzz_next_ms = now + 45U;
            }
        }
    } else if (g_buzz_repeat > 0U) {
        if ((int32_t)(now - g_buzz_next_ms) >= 0) {
            g_buzz_repeat--;
            g_buzz_end_ms = now + g_buzz_dur_ms;
            g_buzz_active = true;
            buzz_set(1);
        }
    }
}

/* ---------- 轻量字符串格式化（零 libc 依赖） ---------- */
static char *str_append(char *p, const char *end, const char *s) {
    while (*s && p < end) {
        *p++ = *s++;
    }
    *p = '\0';
    return p;
}

static char *str_append_u32(char *p, const char *end, uint32_t v) {
    char buf[12];
    int i = 0;
    if (v == 0U) {
        if (p < end) *p++ = '0';
        *p = '\0';
        return p;
    }
    while (v > 0U && i < 11) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0 && p < end) {
        *p++ = buf[--i];
    }
    *p = '\0';
    return p;
}

static char *str_append_i32(char *p, const char *end, int32_t v) {
    if (v < 0) {
        if (p < end) *p++ = '-';
        /* 避免 INT32_MIN 溢出 */
        return str_append_u32(p, end, (uint32_t)(-(v + 1)) + 1U);
    }
    return str_append_u32(p, end, (uint32_t)v);
}

/* 简洁电压格式化（不显示正号；<100V 显示 2 位小数如 "24.05 V"，>=100V 自动 1 位小数如 "-152.7 V"） */
static char *str_append_v_clean(char *p, const char *end, int32_t uv) {
    int32_t cv = (uv >= 0) ? ((uv + 5000) / 10000) : ((uv - 5000) / 10000);
    if (cv < 0) {
        if (p < end) *p++ = '-';
        cv = -cv;
    }
    uint32_t ucv = (uint32_t)cv;
    if (ucv >= 10000U) {
        /* >= 100.00 V -> 1 位小数防大字超宽 */
        uint32_t dv = (ucv + 5U) / 10U;
        p = str_append_u32(p, end, dv / 10U);
        if (p < end) *p++ = '.';
        if (p < end) *p++ = (char)('0' + (dv % 10U));
    } else {
        uint32_t whole = ucv / 100U;
        uint32_t frac  = ucv % 100U;
        p = str_append_u32(p, end, whole);
        if (p < end) *p++ = '.';
        if (p < end) *p++ = (char)('0' + (frac / 10U));
        if (p < end) *p++ = (char)('0' + (frac % 10U));
    }
    p = str_append(p, end, " V");
    return p;
}

/* 简洁电流格式化（不显示正号，2 位小数如 "1.25 A" / "-0.02 A"） */
static char *str_append_a_clean(char *p, const char *end, int32_t ua) {
    int32_t ca = (ua >= 0) ? ((ua + 5000) / 10000) : ((ua - 5000) / 10000);
    if (ca < 0) {
        if (p < end) *p++ = '-';
        ca = -ca;
    }
    uint32_t uca = (uint32_t)ca;
    uint32_t whole = uca / 100U;
    uint32_t frac  = uca % 100U;
    p = str_append_u32(p, end, whole);
    if (p < end) *p++ = '.';
    if (p < end) *p++ = (char)('0' + (frac / 10U));
    if (p < end) *p++ = (char)('0' + (frac % 10U));
    p = str_append(p, end, " A");
    return p;
}

/* 格式化 0.1 单位（如 250 -> "25.0"，50 -> " 5.0"） */
static char *str_append_tenths(char *p, const char *end, uint32_t tenths, bool pad_tens) {
    uint32_t whole = tenths / 10U;
    uint32_t frac  = tenths % 10U;
    if (pad_tens && whole < 10U && p < end) *p++ = ' ';
    p = str_append_u32(p, end, whole);
    if (p < end) *p++ = '.';
    if (p < end) *p++ = (char)('0' + frac);
    *p = '\0';
    return p;
}

/* ---------- 10 路 PWM_DIS 安全上电拉高 ---------- */
typedef struct {
    GPIO_TypeDef *port;
    uint8_t pin;
} PinDef;

static const PinDef kPwmDisPins[10] = {
    { GPIOD,  3 }, { GPIOD,  4 }, { GPIOD,  5 }, { GPIOD,  6 }, { GPIOD,  7 },
    { GPIOD,  9 }, { GPIOD, 15 }, { GPIOF,  2 }, { GPIOF,  9 }, { GPIOF, 10 },
};

static void pwm_dis_all_high(void) {
    for (uint32_t i = 0; i < 10U; i++) {
        kPwmDisPins[i].port->BSRR = (1UL << kPwmDisPins[i].pin);
        gpio_set_otype(kPwmDisPins[i].port, kPwmDisPins[i].pin, 0);
        gpio_set_pupd(kPwmDisPins[i].port, kPwmDisPins[i].pin, 0);
        gpio_set_mode(kPwmDisPins[i].port, kPwmDisPins[i].pin, 1);
    }
}

/* ---------- 时钟配置：24 MHz 有源晶振 HSE Bypass -> 170 MHz PLL ---------- */
static int clock_init_hse_170m(void) {
    RCC->CR |= (1UL << 8); /* HSION */
    while ((RCC->CR & (1UL << 10)) == 0U) {}
    RCC->CFGR = (RCC->CFGR & ~0x3UL) | 0x1UL; /* SW = HSI16 */
    while (((RCC->CFGR >> 2) & 0x3UL) != 0x1UL) {}
    RCC->CFGR &= ~(0xFUL << 4);

    RCC->CR &= ~(1UL << 16);
    busy_delay_cycles(1000);
    RCC->CR |= (1UL << 18); /* HSEBYP */
    RCC->CR |= (1UL << 16); /* HSEON */

    uint32_t timeout = 400000UL;
    while (((RCC->CR & (1UL << 17)) == 0U) && timeout > 0U) {
        timeout--;
    }
    if ((RCC->CR & (1UL << 17)) == 0U) {
        RCC->CR &= ~((1UL << 16) | (1UL << 18));
        g_sysclk_hz = 16000000UL;
        return 0;
    }

    PWR->CR1 = (PWR->CR1 & ~(3UL << 9)) | (1UL << 9);
    while (PWR->SR2 & (1UL << 10)) {}
    PWR->CR5 &= ~(1UL << 8); /* Range 1 Boost */

    FLASH->ACR = (FLASH->ACR & ~0xFUL) | 4UL | (1UL << 8) | (1UL << 9) | (1UL << 10);
    while ((FLASH->ACR & 0xFUL) != 4UL) {}

    RCC->CR &= ~(1UL << 24);
    while (RCC->CR & (1UL << 25)) {}

    RCC->PLLCFGR = (3UL << 0)   /* HSE = 24 MHz */
                 | (5UL << 4)   /* PLLM = 6 -> 4 MHz */
                 | (85UL << 8)  /* PLLN = 85 -> 340 MHz */
                 | (1UL << 20)  /* PLLQEN */
                 | (0UL << 21)  /* PLLQ = 2 */
                 | (1UL << 24)  /* PLLREN */
                 | (0UL << 25); /* PLLR = 2 -> 170 MHz */

    RCC->CR |= (1UL << 24);
    timeout = 400000UL;
    while (((RCC->CR & (1UL << 25)) == 0U) && timeout > 0U) {
        timeout--;
    }
    if ((RCC->CR & (1UL << 25)) == 0U) {
        g_sysclk_hz = 16000000UL;
        return 0;
    }

    RCC->CFGR = (RCC->CFGR & ~(0xFUL << 4)) | (0x8UL << 4); /* HPRE=/2 */
    RCC->CFGR = (RCC->CFGR & ~0x3UL) | 0x3UL;               /* SW=PLL */
    while (((RCC->CFGR >> 2) & 0x3UL) != 0x3UL) {}
    busy_delay_cycles(500);
    RCC->CFGR &= ~(0xFUL << 4); /* HPRE=/1 -> 170 MHz */

    g_sysclk_hz = 170000000UL;
    return 1;
}

/* ---------- LPUART1（PB10 RX / PB11 TX，HSI16 115200 8N1，启用 8B 硬件 FIFO） ---------- */
static void lpuart1_init(void) {
    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 10)) | (2UL << 10); /* LPUART1SEL = HSI16 */
    RCC->APB1ENR2 |= (1UL << 0); /* LPUART1EN */

    gpio_set_af(GPIOB, 10, 8);
    gpio_set_af(GPIOB, 11, 8);
    gpio_set_otype(GPIOB, 10, 0);
    gpio_set_otype(GPIOB, 11, 0);
    gpio_set_speed(GPIOB, 10, 2);
    gpio_set_speed(GPIOB, 11, 2);
    gpio_set_pupd(GPIOB, 10, 1);
    gpio_set_pupd(GPIOB, 11, 1);
    gpio_set_mode(GPIOB, 10, 2);
    gpio_set_mode(GPIOB, 11, 2);

    LPUART1->CR1 = 0;
    LPUART1->CR2 = 0;
    LPUART1->CR3 = 0;
    LPUART1->PRESC = 0;
    LPUART1->BRR = 35556UL; /* 256 * 16,000,000 / 115200 */
    /* FIFOEN (bit29) | TE (bit3) | RE (bit2) | UE (bit0) */
    LPUART1->CR1 = (1UL << 29) | (1UL << 3) | (1UL << 2) | (1UL << 0);
}

static void uart_putc(char c) {
    while ((LPUART1->ISR & (1UL << 7)) == 0U) {} /* TXE / TXFNF */
    LPUART1->TDR = (uint8_t)c;
}

static void uart_puts(const char *s) {
    while (*s) {
        uart_putc(*s++);
    }
}

/* 在 10 kHz SysTick 中快速抽干 LPUART1 硬件 FIFO，避免 OLED 刷新期间发生 ORE */
static inline void lpuart1_drain_rx_isr(void) {
    uint32_t isr = LPUART1->ISR;
    if (isr & ((1UL << 3) | (1UL << 2) | (1UL << 1) | (1UL << 0))) {
        LPUART1->ICR = (1UL << 3) | (1UL << 2) | (1UL << 1) | (1UL << 0);
        g_rx_hw_err = true;
    }
    while (LPUART1->ISR & (1UL << 5)) { /* RXNE / RXFNE */
        uint8_t b = (uint8_t)(LPUART1->RDR & 0xFFU);
        uint8_t next = (uint8_t)((g_rx_head + 1U) & (UART_RX_BUF_SIZE - 1U));
        if (next != g_rx_tail) {
            g_rx_buf[g_rx_head] = b;
            g_rx_head = next;
        } else {
            g_rx_hw_err = true;
        }
    }
}

static int lpuart1_pop_rx(void) {
    if (g_rx_head == g_rx_tail) {
        return -1;
    }
    uint8_t b = g_rx_buf[g_rx_tail];
    g_rx_tail = (uint8_t)((g_rx_tail + 1U) & (UART_RX_BUF_SIZE - 1U));
    return (int)b;
}

/* ---------- ADC4 四路差分采样初始化（ADC4=Vin, ADC10=Iin, ADC8=Vout, ADC9=Iout） ---------- */
static bool adc4_init(void) {
    /* 1. 强制关闭内部 VREFBUF，保护外部 U2 REF2030 3.000 V 基准 */
    VREFBUF->CSR = 0x2UL; /* ENVR=0, HIZ=1 */

    /* 2. 配置 8 个差分模拟输入引脚（Analog, No Pull） */
    /* ADC4 (CN17) = Vin   : PE14 = ADC4_IN1 (+),  PE15 = ADC4_IN2 (-) */
    gpio_set_pupd(GPIOE, 14, 0); gpio_set_mode(GPIOE, 14, 3);
    gpio_set_pupd(GPIOE, 15, 0); gpio_set_mode(GPIOE, 15, 3);

    /* ADC10 (CN22) = Iin  : PD14 = ADC4_IN11 (+), PD8  = ADC4_IN12 (-) */
    gpio_set_pupd(GPIOD, 14, 0); gpio_set_mode(GPIOD, 14, 3);
    gpio_set_pupd(GPIOD,  8, 0); gpio_set_mode(GPIOD,  8, 3);

    /* ADC8 (CN14) = Vout  : PD10 = ADC4_IN7 (+),  PD11 = ADC4_IN8 (-) */
    gpio_set_pupd(GPIOD, 10, 0); gpio_set_mode(GPIOD, 10, 3);
    gpio_set_pupd(GPIOD, 11, 0); gpio_set_mode(GPIOD, 11, 3);

    /* ADC9 (CN18) = Iout  : PD12 = ADC4_IN9 (+),  PD13 = ADC4_IN10 (-) */
    gpio_set_pupd(GPIOD, 12, 0); gpio_set_mode(GPIOD, 12, 3);
    gpio_set_pupd(GPIOD, 13, 0); gpio_set_mode(GPIOD, 13, 3);

    /* 3. 开启 ADC345 时钟，同步时钟 HCLK/4 = 42.5 MHz */
    RCC->AHB2ENR |= (1UL << 14); /* ADC345EN */
    busy_delay_cycles(200);
    ADC345_COMMON->CCR = (3UL << 16); /* CKMODE = 11 -> HCLK/4 */

    /* 4. 退出深度休眠并上电内部稳压器 */
    ADC4->CR = 0;
    ADC4->CR = (1UL << 28); /* ADVREGEN = 1 */
    busy_delay_ms(2);

    /* 5. 在使能 ADC4 之前配置 CH1 / CH7 / CH9 / CH11 为差分模式 */
    ADC4->DIFSEL = (1UL << 1) | (1UL << 7) | (1UL << 9) | (1UL << 11);

    /* 6. 差分自校准（ADCALDIF=1, ADCAL=1） */
    ADC4->CR |= (1UL << 30); /* ADCALDIF = 1 */
    ADC4->CR |= (1UL << 31); /* ADCAL = 1 */
    uint32_t to = 500000UL;
    while ((ADC4->CR & (1UL << 31)) && to > 0U) {
        to--;
    }
    if (to == 0U) {
        return false;
    }

    /* 7. 采样时间：CH1/7/9/11 均设为 4 (47.5 ADC cycles ≈ 1.12 us，充分建立 1k+10nF 滤波) */
    ADC4->SMPR1 = (4UL << 3) | (4UL << 21) | (4UL << 27); /* SMP1, SMP7, SMP9 */
    ADC4->SMPR2 = (4UL << 3);                             /* SMP11 */

    /* 8. 规则序列：L=3 (4 通道)，SQ1=CH1(Vin), SQ2=CH11(Iin), SQ3=CH7(Vout), SQ4=CH9(Iout) */
    ADC4->SQR1 = (3UL << 0) | (1UL << 6) | (11UL << 12) | (7UL << 18) | (9UL << 24);

    /* 9. 单次软件触发 + OVRMOD + 硬件 4x 过采样（14-bit [0..16380]，左移 2 位即 16-bit） */
    ADC4->CFGR = (1UL << 12); /* OVRMOD = 1 */
    ADC4->CFGR2 = (1UL << 0) | (1UL << 2); /* ROVSE=1, OVSR=1 (4x), OVSS=0 */

    /* 10. 使能 ADC4 并等待 ADRDY */
    ADC4->ISR = (1UL << 0);
    ADC4->CR |= (1UL << 0);
    to = 500000UL;
    while (((ADC4->ISR & (1UL << 0)) == 0U) && to > 0U) {
        to--;
    }
    if (to == 0U) {
        return false;
    }

    /* 11. 写入锁定差分校准因子 CALFACT_D（RM0440 要求 ADEN=1 且 ADSTART=0），消除每次重启 ±1~2 LSB 零点漂移 */
    ADC4->CALFACT = (CAL_ADC4_CALFACT_D << 16);
    return true;
}

/* 在 10 kHz SysTick 中执行一次 4 通道 4x 过采样（实测约 22.6 us / 100 us） */
static inline bool adc4_sample_quad_isr(uint16_t *vin_code, uint16_t *iin_code,
                                        uint16_t *vout_code, uint16_t *iout_code) {
    if (!g_adc_ready) {
        return false;
    }
    ADC4->ISR = (1UL << 2) | (1UL << 3) | (1UL << 4); /* Clear EOC, EOS, OVR */
    ADC4->CR |= (1UL << 2); /* ADSTART */

    uint32_t raw[4];
    for (int i = 0; i < 4; i++) {
        uint32_t to = 4000UL;
        while (((ADC4->ISR & (1UL << 2)) == 0U) && to > 0U) {
            to--;
        }
        if (to == 0U) {
            return false;
        }
        raw[i] = ADC4->DR & 0xFFFFUL;
    }
    ADC4->ISR = (1UL << 3); /* Clear EOS */

    /* 4x 过采样范围 [0..16380] 中心 8192 -> 左移 2 位对齐 16-bit 中心 32768 */
    *vin_code  = (uint16_t)(raw[0] << 2);
    *iin_code  = (uint16_t)(raw[1] << 2);
    *vout_code = (uint16_t)(raw[2] << 2);
    *iout_code = (uint16_t)(raw[3] << 2);
    return true;
}

/* ---------- 10 kHz 主控制与采样节拍中断 ---------- */
void SysTick_Handler(void) {
    /* 1. 抽干 LPUART1 RX FIFO */
    lpuart1_drain_rx_isr();

    /* 2. 生成 1 kHz 毫秒时基与 2 Hz RUN 指示灯 */
    uint32_t sub = g_isr_subtick + 1U;
    if (sub >= 10U) {
        sub = 0U;
        g_ms_ticks++;
    }
    g_isr_subtick = sub;

    uint32_t rcnt = g_run_led_ticks + 1U;
    if (rcnt >= 2500U) { /* 10 kHz / 2500 = 4 Hz 翻转 = 2 Hz 闪烁 */
        rcnt = 0U;
        g_run_led_state ^= 1U;
        led_run(g_run_led_state);
    }
    g_run_led_ticks = rcnt;

    /* 3. ADC4 四通道同步采样 (Vin/Iin/Vout/Iout) 并推进 Buck 控制环 */
    uint16_t vin_code  = ADC_MID_CODE;
    uint16_t iin_code  = ADC_MID_CODE;
    uint16_t vout_code = ADC_MID_CODE;
    uint16_t iout_code = ADC_MID_CODE;
    bool valid = adc4_sample_quad_isr(&vin_code, &iin_code, &vout_code, &iout_code);

    Buck_tick(valid, vin_code, vout_code, iout_code);

    /* 4. 累加 100 ms (1000 点) 遥测窗口 */
    if (valid) {
        g_acc_vin_sum += vin_code;
        if (vin_code < g_acc_vin_min) g_acc_vin_min = vin_code;
        if (vin_code > g_acc_vin_max) g_acc_vin_max = vin_code;

        g_acc_iin_sum += iin_code;
        if (iin_code < g_acc_iin_min) g_acc_iin_min = iin_code;
        if (iin_code > g_acc_iin_max) g_acc_iin_max = iin_code;

        g_acc_vout_sum += vout_code;
        if (vout_code < g_acc_vout_min) g_acc_vout_min = vout_code;
        if (vout_code > g_acc_vout_max) g_acc_vout_max = vout_code;

        g_acc_iout_sum += iout_code;
        if (iout_code < g_acc_iout_min) g_acc_iout_min = iout_code;
        if (iout_code > g_acc_iout_max) g_acc_iout_max = iout_code;

        g_acc_samples++;
    }

    static uint16_t s_win_ticks = 0;
    s_win_ticks++;
    if (s_win_ticks >= WINDOW_SAMPLES) {
        bool complete = (g_acc_samples == WINDOW_SAMPLES);
        Buck_setWindowReady(complete);

        g_acc_seq++;
        g_pub_win.seq      = g_acc_seq;
        g_pub_win.samples  = g_acc_samples;
        g_pub_win.vin_sum  = g_acc_vin_sum;
        g_pub_win.vin_min  = (g_acc_samples > 0U) ? g_acc_vin_min : ADC_MID_CODE;
        g_pub_win.vin_max  = (g_acc_samples > 0U) ? g_acc_vin_max : ADC_MID_CODE;
        g_pub_win.iin_sum  = g_acc_iin_sum;
        g_pub_win.iin_min  = (g_acc_samples > 0U) ? g_acc_iin_min : ADC_MID_CODE;
        g_pub_win.iin_max  = (g_acc_samples > 0U) ? g_acc_iin_max : ADC_MID_CODE;
        g_pub_win.vout_sum = g_acc_vout_sum;
        g_pub_win.vout_min = (g_acc_samples > 0U) ? g_acc_vout_min : ADC_MID_CODE;
        g_pub_win.vout_max = (g_acc_samples > 0U) ? g_acc_vout_max : ADC_MID_CODE;
        g_pub_win.iout_sum = g_acc_iout_sum;
        g_pub_win.iout_min = (g_acc_samples > 0U) ? g_acc_iout_min : ADC_MID_CODE;
        g_pub_win.iout_max = (g_acc_samples > 0U) ? g_acc_iout_max : ADC_MID_CODE;
        g_win_ready = true;

        BuckStatus st = Buck_status();
        led_alm((!complete || st.faults != 0U) ? 1U : 0U);

        g_acc_samples  = 0U;
        g_acc_vin_sum  = 0U;
        g_acc_vin_min  = 0xFFFFU;
        g_acc_vin_max  = 0U;
        g_acc_iin_sum  = 0U;
        g_acc_iin_min  = 0xFFFFU;
        g_acc_iin_max  = 0U;
        g_acc_vout_sum = 0U;
        g_acc_vout_min = 0xFFFFU;
        g_acc_vout_max = 0U;
        g_acc_iout_sum = 0U;
        g_acc_iout_min = 0xFFFFU;
        g_acc_iout_max = 0U;
        s_win_ticks    = 0U;
    }
}

/* ---------- I2C1 双 OLED 检测与初始化 ---------- */
typedef struct {
    bool    has_scr1;   /* 0x3C: 1.3" SH1106 (col_offset=2) -> 输入/输出监测 */
    bool    has_scr2;   /* 0x3D: 0.96" SSD1306 (col_offset=0) -> 控制菜单 */
    uint8_t scr1_addr;
    uint8_t scr1_off;
    uint8_t scr2_addr;
    uint8_t scr2_off;
} OledBus;

static void i2c1_oled_init(OledBus *bus) {
    bus->has_scr1 = false;
    bus->has_scr2 = false;
    bus->scr1_addr = 0x3CU;
    bus->scr1_off  = OLED_OFFSET_SH1106;
    bus->scr2_addr = 0x3DU;
    bus->scr2_off  = OLED_OFFSET_SSD1306;

    /* 始终先执行 9-脉冲总线解锁 + 100 kHz DNF 初始化，防止复位卡在半字节导致 SDA 锁死 */
    oled_i2c1_init();

    if (oled_init(bus->scr1_addr, bus->scr1_off)) {
        bus->has_scr1 = true;
        oled_invalidate_slot(0U);
    }
    if (oled_init(bus->scr2_addr, bus->scr2_off)) {
        bus->has_scr2 = true;
        oled_invalidate_slot(1U);
    }
}

/* ---------- 4 按键 + 编码器 SW7 (TIM4) 初始化与读取 ---------- */
static uint8_t read_buttons_pressed_mask(void) {
    uint8_t m = 0;
    if ((GPIOE->IDR & (1UL << 2)) == 0U) m |= BTN_UP_BIT;
    if ((GPIOE->IDR & (1UL << 1)) == 0U) m |= BTN_DOWN_BIT;
    if ((GPIOE->IDR & (1UL << 0)) == 0U) m |= BTN_LEFT_BIT;
    if ((GPIOE->IDR & (1UL << 6)) == 0U) m |= BTN_RIGHT_BIT;
    if ((GPIOD->IDR & (1UL << 2)) == 0U) m |= BTN_ENC_BIT;
    return m;
}

static void inputs_and_encoder_init(void) {
    const uint8_t kpins[4] = {0, 1, 2, 6};
    for (int i = 0; i < 4; i++) {
        gpio_set_mode(GPIOE, kpins[i], 0);
        gpio_set_pupd(GPIOE, kpins[i], 1); /* 内部上拉，配 100nF 消抖电容 */
    }
    gpio_set_mode(GPIOB, 6, 0); gpio_set_pupd(GPIOB, 6, 0);
    gpio_set_mode(GPIOB, 7, 0); gpio_set_pupd(GPIOB, 7, 0);
    gpio_set_mode(GPIOD, 2, 0); gpio_set_pupd(GPIOD, 2, 0);
    busy_delay_ms(30); /* 等 C25~C28 100 nF 经 40 kΩ 内部上拉充满 */

    RCC->APB1ENR1 |= (1UL << 2); /* TIM4EN */
    gpio_set_af(GPIOB, 6, 2);
    gpio_set_af(GPIOB, 7, 2);
    gpio_set_mode(GPIOB, 6, 2);
    gpio_set_mode(GPIOB, 7, 2);

    TIM4->CR1 = 0;
    TIM4->SMCR = 3UL; /* Encoder mode 3: count on both TI1 & TI2 */
    TIM4->CCMR1 = (6UL << 4) | (1UL << 0) | (6UL << 12) | (1UL << 8);
    TIM4->CCER = 0;
    TIM4->ARR = 0xFFFFUL;
    TIM4->CNT = 0;
    TIM4->CR1 = 1UL;
}

/* ---------- 串口协议解析器（完全兼容 BUCKCL5 上位机命令集） ---------- */
typedef struct {
    char     cmd;
    uint16_t value;
    uint8_t  digits;
    bool     active;
    bool     invalid;
} SerialParser;

static void parser_reset(SerialParser *p) {
    p->cmd = 0;
    p->value = 0;
    p->digits = 0;
    p->active = false;
    p->invalid = false;
}

static void parser_feed(SerialParser *p, uint8_t ch) {
    if (ch == '\r' || ch == '\n') {
        if (p->active) {
            if (!p->invalid) {
                if ((p->cmd == 'V' || p->cmd == 'T' || p->cmd == 'A' || p->cmd == 'D') && p->digits > 0U) {
                    irq_disable();
                    Buck_command(p->cmd, p->value);
                    irq_enable();
                } else if ((p->cmd == 'K' || p->cmd == 'S' || p->cmd == 'R') && p->digits == 0U) {
                    irq_disable();
                    Buck_command(p->cmd, 0U);
                    irq_enable();
                } else {
                    irq_disable();
                    Buck_serialError();
                    irq_enable();
                }
            } else {
                irq_disable();
                Buck_serialError();
                irq_enable();
            }
        }
        parser_reset(p);
        return;
    }

    if (!p->active) {
        if (ch == ' ' || ch == '\t') {
            return;
        }
        if (ch >= 'a' && ch <= 'z') {
            ch = (uint8_t)(ch - ('a' - 'A'));
        }
        p->cmd = (char)ch;
        p->value = 0;
        p->digits = 0;
        p->active = true;
        p->invalid = !(p->cmd == 'V' || p->cmd == 'T' || p->cmd == 'A' ||
                       p->cmd == 'D' || p->cmd == 'K' || p->cmd == 'S' || p->cmd == 'R');
        return;
    }

    if (ch >= '0' && ch <= '9') {
        if (p->digits < 4U) {
            p->value = (uint16_t)(p->value * 10U + (uint16_t)(ch - '0'));
            p->digits++;
        } else {
            p->invalid = true;
        }
    } else if (ch != ' ' && ch != '\t') {
        p->invalid = true;
    }
}

/* ---------- 发送标准 BUCKCL5 遥测帧 ---------- */
static void send_buckcl5_frame(const WindowSnapshot *w, int32_t vin_uv, int32_t vout_uv, const BuckStatus *st) {
    char buf[220];
    char *p = buf;
    char *end = buf + sizeof(buf) - 1U;

    p = str_append(p, end, BUCK_FRAME_TAG ",");
    p = str_append_u32(p, end, w->seq);
    p = str_append(p, end, ",");
    p = str_append_u32(p, end, w->samples);
    /* Vin (v03 = ADC4) */
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vin_sum);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vin_min);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vin_max);
    /* Iin (i03 = ADC10) */
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iin_sum);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iin_min);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iin_max);
    /* Vout (v04 = ADC8) */
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vout_sum);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vout_min);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->vout_max);
    /* Iout (i04 = ADC9) */
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iout_sum);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iout_min);
    p = str_append(p, end, ","); p = str_append_u32(p, end, w->iout_max);
    /* Calibrated microvolts */
    p = str_append(p, end, ","); p = str_append_i32(p, end, vin_uv);
    p = str_append(p, end, ","); p = str_append_i32(p, end, vout_uv);
    /* Buck status */
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->running ? 1U : 0U);
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->target_permille);
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->applied_permille);
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->faults);
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->closed_loop ? st->target_decivolts : 0U);
    p = str_append(p, end, ","); p = str_append_u32(p, end, st->closed_loop ? st->reference_mv : 0U);
    p = str_append(p, end, "\r\n");

    led_com(1);
    uart_puts(buf);
    led_com(0);
}

/* ---------- 本地控制台 UI 状态 ---------- */
typedef struct {
    bool     closed_loop;       /* false=开环占空比, true=闭环稳压 */
    bool     step_coarse;       /* false=精调 (0.5% / 0.1V), true=粗调 (5.0% / 1.0V) */
    uint16_t open_duty_pm;      /* 50..800 (0.1%) */
    uint16_t closed_vset_dv;    /* 50..450 (0.1V) */
    char     toast[22];         /* 临时提示信息 */
    uint32_t toast_until_ms;
} UiState;

static void ui_set_toast(UiState *ui, const char *msg, uint32_t dur_ms) {
    char *p = ui->toast;
    char *end = ui->toast + 21;
    (void)str_append(p, end, msg);
    ui->toast_until_ms = g_ms_ticks + dur_ms;
}

static uint16_t ui_closed_max_dv(int32_t vin_uv) {
    /* 若输入电压有效（>= 6.7 V），按 Vin * 0.752 限制闭环上限；否则给满量程 45.0 V 便于预设定 */
    if (vin_uv >= 6700000) {
        int32_t max_dv = (int32_t)(((float)vin_uv * 0.000001f) * 7.52f);
        if (max_dv < (int32_t)BUCK_VTARGET_MIN_DV) max_dv = (int32_t)BUCK_VTARGET_MIN_DV;
        if (max_dv > (int32_t)BUCK_VTARGET_MAX_DV) max_dv = (int32_t)BUCK_VTARGET_MAX_DV;
        return (uint16_t)max_dv;
    }
    return BUCK_VTARGET_MAX_DV;
}

/* ---------- 屏 1 (0x3C SH1106)：极简仪表——大字输入/输出电压 + 小字电流 ---------- */
static int oled_render_screen1_monitor(uint8_t addr7, uint8_t col_offset,
                                       int32_t vin_uv, int32_t iin_ua,
                                       int32_t vout_uv, int32_t iout_ua,
                                       const BuckStatus *st, const UiState *ui,
                                       uint8_t force_full) {
    char buf[24];
    char *end = buf + 23;
    int w;
    (void)ui;

    oled_clear();

    /* === 上半栏：输入 IN (y = 0..30) === */
    oled_draw_pill(0, 4, 24, "IN");

    /* 输入电压：2x 大字右对齐，单位仅 "V" */
    (void)str_append_v_clean(buf, end, vin_uv);
    w = oled_measure_scaled(buf, 2U);
    oled_draw_scaled_px(126 - w, 2, buf, 2U, 0U);

    /* 输入电流：1x 小字右对齐，单位仅 "A" */
    (void)str_append_a_clean(buf, end, iin_ua);
    w = oled_measure_scaled(buf, 1U);
    oled_draw_scaled_px(126 - w, 20, buf, 1U, 0U);

    /* === 中间 1px 精致分割线 === */
    oled_draw_hline(0, 31, 128);

    /* === 下半栏：输出 OUT (y = 33..63) === */
    oled_draw_pill(0, 37, 24, "OUT");

    /* 输出电压：2x 大字右对齐，单位仅 "V" */
    (void)str_append_v_clean(buf, end, vout_uv);
    w = oled_measure_scaled(buf, 2U);
    oled_draw_scaled_px(126 - w, 35, buf, 2U, 0U);

    /* 左下角极简状态胶囊（与右侧电流对齐） */
    if (st->faults != 0U) {
        oled_draw_pill(0, 52, 30, "FLT");
    } else if (st->running) {
        oled_draw_pill(0, 52, 30, "RUN");
    } else {
        oled_draw_pill(0, 52, 30, "STOP");
    }

    /* 输出电流：1x 小字右对齐，单位仅 "A" */
    (void)str_append_a_clean(buf, end, iout_ua);
    w = oled_measure_scaled(buf, 1U);
    oled_draw_scaled_px(126 - w, 53, buf, 1U, 0U);

    return oled_flush_slot(0U, addr7, col_offset, force_full);
}

/* ---------- 屏 2 (0x3D SSD1306)：大字占空比 / 目标电压 + 极简菜单 ---------- */
static int oled_render_screen2_menu(uint8_t addr7, uint8_t col_offset,
                                    int32_t vin_uv, const BuckStatus *st,
                                    const UiState *ui, uint8_t force_full) {
    char buf[24];
    char *p;
    char *end = buf + 23;
    int w;
    bool active_closed = st->running ? st->closed_loop : ui->closed_loop;

    oled_clear();

    /* === 顶栏 (y = 1..9)：模式胶囊 | 步进值 | 状态胶囊 === */
    oled_draw_pill(0, 1, 34, active_closed ? "CLSD" : "OPEN");

    const char *step_str;
    if (active_closed) {
        step_str = ui->step_coarse ? "1.0V" : "0.1V";
    } else {
        step_str = ui->step_coarse ? "5.0%" : "0.5%";
    }
    w = oled_measure_scaled(step_str, 1U);
    oled_draw_scaled_px(36 + (60 - w) / 2, 2, step_str, 1U, 0U);

    if (st->faults != 0U) {
        oled_draw_pill(98, 1, 30, "FLT");
    } else if (st->running) {
        oled_draw_pill(98, 1, 30, "RUN");
    } else {
        oled_draw_pill(98, 1, 30, "STOP");
    }

    oled_draw_hline(0, 12, 128);

    /* === 中央 3x 超大号主数值 (21px 高，居中) === */
    p = buf;
    if (active_closed) {
        uint16_t v_dv = (st->running && !st->local_control) ? st->target_decivolts : ui->closed_vset_dv;
        p = str_append_tenths(p, end, v_dv, false);
        p = str_append(p, end, " V");
    } else {
        uint16_t d_pm = (st->running && !st->local_control) ? st->target_permille : ui->open_duty_pm;
        p = str_append_tenths(p, end, d_pm, false);
        p = str_append(p, end, " %");
    }
    w = oled_measure_scaled(buf, 3U);
    oled_draw_scaled_px((128 - w) / 2, 16, buf, 3U, 0U);

    /* === 次级信息 / Toast 提示条 (y = 41..49) === */
    if ((int32_t)(ui->toast_until_ms - g_ms_ticks) > 0 && ui->toast[0] != '\0') {
        oled_draw_pill(4, 41, 120, ui->toast);
    } else if (st->faults != 0U) {
        p = buf;
        p = str_append(p, end, "FLT:");
        p = str_append(p, end, Buck_faultShortName(st->faults));
        p = str_append(p, end, " D:RST");
        oled_draw_pill(4, 41, 120, buf);
    } else if (st->running && !st->local_control) {
        w = oled_measure_scaled("PC CONTROL", 1U);
        oled_draw_scaled_px((128 - w) / 2, 42, "PC CONTROL", 1U, 0U);
    } else if (active_closed) {
        p = buf;
        p = str_append(p, end, "MAX ");
        p = str_append_tenths(p, end, ui_closed_max_dv(vin_uv), false);
        p = str_append(p, end, " V");
        w = oled_measure_scaled(buf, 1U);
        oled_draw_scaled_px((128 - w) / 2, 42, buf, 1U, 0U);
    } else {
        uint16_t d_pm = (st->running && !st->local_control) ? st->target_permille : ui->open_duty_pm;
        p = buf;
        if (vin_uv >= 1000000) {
            int32_t est_dv = (int32_t)(((float)vin_uv * 0.000001f) * ((float)d_pm * 0.01f));
            if (est_dv < 0) est_dv = 0;
            p = str_append(p, end, "~");
            p = str_append_tenths(p, end, (uint32_t)est_dv, false);
            p = str_append(p, end, " V");
        } else {
            p = str_append(p, end, "5.0 - 80.0 %");
        }
        w = oled_measure_scaled(buf, 1U);
        oled_draw_scaled_px((128 - w) / 2, 42, buf, 1U, 0U);
    }

    oled_draw_hline(0, 53, 128);

    /* === 底栏极简按键提示 (y = 56..62) === */
    const char *hint;
    if (st->running) {
        hint = "ENC:ADJ       D:STOP";
    } else if (st->faults != 0U) {
        hint = "L/R:MOD        D:RST";
    } else {
        hint = "L/R:MOD  U:GO  D:STP";
    }
    w = oled_measure_scaled(hint, 1U);
    oled_draw_scaled_px((128 - w) / 2, 56, hint, 1U, 0U);

    return oled_flush_slot(1U, addr7, col_offset, force_full);
}

/* ---------- 按键与旋钮编码器处理 ---------- */
static bool handle_local_inputs(UiState *ui, int32_t vin_uv,
                                uint8_t *prev_stable_btns, uint8_t *last_raw_btns,
                                uint8_t *stable_cnt, int16_t *last_enc_cnt,
                                int32_t *enc_rem) {
    bool dirty = false;
    BuckStatus st = Buck_status();

    /* 1. 4 按键 + 编码器按键消抖（每 10 ms 调用一次，连续 3 次一致 = 30 ms 确认） */
    uint8_t raw = read_buttons_pressed_mask();
    if (raw == *last_raw_btns) {
        if (*stable_cnt < 3U) {
            (*stable_cnt)++;
        }
    } else {
        *last_raw_btns = raw;
        *stable_cnt = 0U;
    }

    if (*stable_cnt >= 3U) {
        uint8_t pressed = (uint8_t)(raw & (uint8_t)(~(*prev_stable_btns)));
        *prev_stable_btns = raw;

        /* DOWN (SW5/PE1): 最高优先级紧急停机 / 复位故障 */
        if (pressed & BTN_DOWN_BIT) {
            dirty = true;
            if (st.running) {
                irq_disable();
                Buck_stop();
                irq_enable();
                ui_set_toast(ui, "STOPPED", 1200U);
                buzz_trigger(80U, 1U);
            } else if (st.faults != 0U) {
                irq_disable();
                Buck_resetFaults();
                irq_enable();
                ui_set_toast(ui, "FAULTS CLEARED", 1000U);
                buzz_trigger(30U, 1U);
            } else {
                ui_set_toast(ui, "ALREADY STOPPED", 700U);
                buzz_trigger(15U, 1U);
            }
            st = Buck_status();
        }

        /* LEFT (SW3/PE0): 切换到开环占空比模式（仅停机允许） */
        if (pressed & BTN_LEFT_BIT) {
            dirty = true;
            if (st.running) {
                ui_set_toast(ui, "STOP FIRST!", 1400U);
                buzz_trigger(40U, 2U);
            } else {
                ui->closed_loop = false;
                ui_set_toast(ui, "MODE: OPEN", 900U);
                buzz_trigger(25U, 1U);
            }
        }

        /* RIGHT (SW6/PE6): 切换到闭环稳压模式（仅停机允许） */
        if (pressed & BTN_RIGHT_BIT) {
            dirty = true;
            if (st.running) {
                ui_set_toast(ui, "STOP FIRST!", 1400U);
                buzz_trigger(40U, 2U);
            } else {
                ui->closed_loop = true;
                ui_set_toast(ui, "MODE: CLOSED", 900U);
                buzz_trigger(25U, 1U);
            }
        }

        /* UP (SW4/PE2): 启动输出 / 运行中确认应用当前设定 */
        if (pressed & BTN_UP_BIT) {
            dirty = true;
            if (!st.running) {
                if (st.faults != 0U) {
                    ui_set_toast(ui, "PRESS D TO RST", 1400U);
                    buzz_trigger(45U, 2U);
                } else {
                    uint16_t req = ui->closed_loop ? ui->closed_vset_dv : ui->open_duty_pm;
                    irq_disable();
                    bool ok = Buck_startLocal(ui->closed_loop, req);
                    irq_enable();
                    if (ok) {
                        ui_set_toast(ui, ui->closed_loop ? "RUN [CLOSED]" : "RUN [OPEN]", 1000U);
                        buzz_trigger(55U, 1U);
                    } else {
                        ui_set_toast(ui, "START REJECTED", 1400U);
                        buzz_trigger(60U, 2U);
                    }
                }
            } else if (st.local_control) {
                uint16_t req = st.closed_loop ? ui->closed_vset_dv : ui->open_duty_pm;
                irq_disable();
                bool ok = Buck_updateLocal(req);
                irq_enable();
                if (ok) {
                    ui_set_toast(ui, "APPLIED", 800U);
                    buzz_trigger(25U, 1U);
                } else {
                    ui_set_toast(ui, "OUT OF LIMIT", 1200U);
                    buzz_trigger(45U, 2U);
                }
            } else {
                ui_set_toast(ui, "PC CTRL (D=STOP)", 1200U);
                buzz_trigger(40U, 2U);
            }
            st = Buck_status();
        }

        /* ENC_KEY (SW7/PD2): 切换精调 / 粗调步进 */
        if (pressed & BTN_ENC_BIT) {
            dirty = true;
            ui->step_coarse = !ui->step_coarse;
            ui_set_toast(ui, ui->step_coarse ? "STEP: COARSE" : "STEP: FINE", 800U);
            buzz_trigger(20U, 1U);
        }
    }

    /* 2. 旋转编码器 SW7 (TIM4 ×4，每定位格约 2 计数，保留余数避免丢步) */
    int16_t cur_enc = (int16_t)(TIM4->CNT & 0xFFFFUL);
    int16_t diff = (int16_t)(cur_enc - *last_enc_cnt);
    if (diff != 0) {
        *last_enc_cnt = cur_enc;
        *enc_rem += (int32_t)diff;
        int32_t detents = *enc_rem / 2;
        if (detents != 0) {
            *enc_rem -= detents * 2;
            dirty = true;

            if (st.running && !st.local_control) {
                ui_set_toast(ui, "PC CTRL (D=STOP)", 1000U);
                buzz_trigger(30U, 2U);
            } else {
                bool mode_closed = st.running ? st.closed_loop : ui->closed_loop;
                if (mode_closed) {
                    int32_t step = ui->step_coarse ? 10 : 1; /* 1.0 V or 0.1 V */
                    int32_t v = (int32_t)ui->closed_vset_dv + detents * step;
                    int32_t vmax = (int32_t)ui_closed_max_dv(vin_uv);
                    if (v < (int32_t)BUCK_VTARGET_MIN_DV) v = (int32_t)BUCK_VTARGET_MIN_DV;
                    if (v > vmax) v = vmax;
                    ui->closed_vset_dv = (uint16_t)v;

                    if (st.running && st.local_control) {
                        irq_disable();
                        (void)Buck_updateLocal(ui->closed_vset_dv);
                        irq_enable();
                    }
                } else {
                    int32_t step = ui->step_coarse ? 50 : 5; /* 5.0% or 0.5% */
                    int32_t d = (int32_t)ui->open_duty_pm + detents * step;
                    if (d < (int32_t)BUCK_DUTY_MIN_PERMILLE) d = (int32_t)BUCK_DUTY_MIN_PERMILLE;
                    if (d > (int32_t)BUCK_DUTY_MAX_PERMILLE) d = (int32_t)BUCK_DUTY_MAX_PERMILLE;
                    ui->open_duty_pm = (uint16_t)d;

                    if (st.running && st.local_control) {
                        irq_disable();
                        (void)Buck_updateLocal(ui->open_duty_pm);
                        irq_enable();
                    }
                }
                buzz_trigger(10U, 1U);
            }
        }
    }

    return dirty;
}

/* ============================================================================
 * main()
 * ============================================================================ */
int main(void) {
    /* 1. 开启 PWR 时钟并立刻解除 UCPD1_DBDIS 死电池下拉（保护 PA9/PB6） */
    RCC->APB1ENR1 |= (1UL << 28); /* PWREN */
    PWR->CR3 |= (1UL << 14);      /* UCPD1_DBDIS = 1 */

    /* 2. 关闭内部 VREFBUF（高阻），保护外部 U2 REF2030 3.000 V 基准 */
    VREFBUF->CSR = 0x2UL;

    /* 3. 使能 GPIOA~GPIOF 时钟 */
    RCC->AHB2ENR |= (1UL << 0) | (1UL << 1) | (1UL << 2)
                  | (1UL << 3) | (1UL << 4) | (1UL << 5);
    busy_delay_cycles(200);

    /* 4. 最高优先级安全动作：10 路 PWM_DIS 立即锁高，禁用所有功率级驱动 */
    pwm_dis_all_high();

    /* 5. 板载 LED (PE3/4/5) 与蜂鸣器 (PE7) 初始化 */
    GPIOE->BSRR = (1UL << 3) | (1UL << 4) | (1UL << 5) | (1UL << (7 + 16));
    gpio_set_mode(GPIOE, 3, 1);
    gpio_set_mode(GPIOE, 4, 1);
    gpio_set_mode(GPIOE, 5, 1);
    gpio_set_mode(GPIOE, 7, 1);

    /* 6. 切换至 170 MHz HSE PLL */
    (void)clock_init_hse_170m();

    /* 7. 初始化 LPUART1 (无线 DAPLink COM4, 115200 8N1) */
    lpuart1_init();

    /* 8. 初始化 Buck 控制器与 HRTIM1_TIMA (100 kHz, 500 ns 死区，默认完全关断) */
    Buck_init();

    /* 9. 初始化 ADC4 差分通道 (ADC4=Vin, ADC8=Vout, 8x 过采样) */
    g_adc_ready = adc4_init();

    /* 10. 初始化 I2C1 双 OLED (0x3C SH1106 + 0x3D SSD1306) */
    OledBus oled_bus;
    i2c1_oled_init(&oled_bus);

    /* 11. 初始化 4 按键与旋转编码器 SW7 (TIM4) */
    inputs_and_encoder_init();

    /* 12. 启动 10 kHz SysTick 主采样与控制节拍 */
    SysTick->LOAD = (g_sysclk_hz / BUCK_SAMPLE_HZ) - 1UL;
    SysTick->VAL  = 0;
    SysTick->CTRL = 0x7UL; /* CLKSOURCE=HCLK | TICKINT | ENABLE */

    /* 本地 UI 初始状态（默认开环 20.0%，闭环 12.0 V，精调模式，上电默认停机） */
    UiState ui;
    ui.closed_loop    = false;
    ui.step_coarse    = false;
    ui.open_duty_pm   = 200U;  /* 20.0% */
    ui.closed_vset_dv = 120U;  /* 12.0 V */
    ui.toast[0]       = '\0';
    ui.toast_until_ms = 0U;

    SerialParser parser;
    parser_reset(&parser);

    /* 开机短鸣 1 声提示就绪 */
    buzz_trigger(35U, 1U);

    int32_t latest_vin_uv  = 0;
    int32_t latest_iin_ua  = 0;
    int32_t latest_vout_uv = 0;
    int32_t latest_iout_ua = 0;

    uint8_t prev_btns = read_buttons_pressed_mask();
    uint8_t last_raw  = prev_btns;
    uint8_t stable_cnt = 3U;
    int16_t last_enc  = (int16_t)(TIM4->CNT & 0xFFFFUL);
    int32_t enc_rem   = 0;

    uint32_t next_input_ms = g_ms_ticks + 10U;
    uint32_t next_oled_ms  = g_ms_ticks;
    uint32_t next_full_ms  = g_ms_ticks + 2000U;
    uint32_t next_heal_ms  = g_ms_ticks + 1000U;
    bool     oled_dirty    = true;

    while (1) {
        /* 1. 非阻塞蜂鸣器状态机 */
        buzz_poll();

        /* 2. 处理 LPUART1 上位机命令（BUCKCL5 协议） */
        if (g_rx_hw_err) {
            g_rx_hw_err = false;
            irq_disable();
            Buck_serialError();
            irq_enable();
        }
        int ch;
        while ((ch = lpuart1_pop_rx()) >= 0) {
            parser_feed(&parser, (uint8_t)ch);
            oled_dirty = true;
        }

        /* 3. 处理 100 ms 窗口快照并输出 BUCKCL5 遥测帧 */
        if (g_win_ready) {
            WindowSnapshot snap;
            irq_disable();
            snap = g_pub_win;
            g_win_ready = false;
            irq_enable();

            if (snap.samples > 0U) {
                float inv_n    = 1.0f / (float)snap.samples;
                latest_vin_uv  = VoltageCal_microvolts(&CAL_VIN_ADC4,   (float)snap.vin_sum  * inv_n);
                latest_iin_ua  = CurrentCal_microamps(&CAL_IIN_ADC10,   (float)snap.iin_sum  * inv_n);
                latest_vout_uv = VoltageCal_microvolts(&CAL_VOUT_ADC8,  (float)snap.vout_sum * inv_n);
                latest_iout_ua = CurrentCal_microamps(&CAL_IOUT_ADC9,   (float)snap.iout_sum * inv_n);
            } else {
                latest_vin_uv  = 0;
                latest_iin_ua  = 0;
                latest_vout_uv = 0;
                latest_iout_ua = 0;
            }

            BuckStatus st = Buck_status();
            send_buckcl5_frame(&snap, latest_vin_uv, latest_vout_uv, &st);
        }

        /* 4. 每 10 ms 扫描 4 按键与旋钮编码器 */
        uint32_t now = g_ms_ticks;
        if ((int32_t)(now - next_input_ms) >= 0) {
            next_input_ms = now + 10U;
            if (handle_local_inputs(&ui, latest_vin_uv,
                                    &prev_btns, &last_raw, &stable_cnt,
                                    &last_enc, &enc_rem)) {
                oled_dirty = true;
            }
        }

        /* 5. 每 150 ms 或按键/旋钮变更时差分刷新双 OLED；故障/掉线自动 9 脉冲解锁并重初始化自愈 */
        now = g_ms_ticks;
        if ((!oled_bus.has_scr1 || !oled_bus.has_scr2) && (int32_t)(now - next_heal_ms) >= 0) {
            next_heal_ms = now + 1000U;
            if (!oled_bus.has_scr1 && oled_init(oled_bus.scr1_addr, oled_bus.scr1_off)) {
                oled_bus.has_scr1 = true;
                oled_invalidate_slot(0U);
                oled_dirty = true;
            }
            if (!oled_bus.has_scr2 && oled_init(oled_bus.scr2_addr, oled_bus.scr2_off)) {
                oled_bus.has_scr2 = true;
                oled_invalidate_slot(1U);
                oled_dirty = true;
            }
        }

        if (oled_dirty || (int32_t)(now - next_oled_ms) >= 0) {
            next_oled_ms = now + 150U;
            oled_dirty = false;

            uint8_t force_full = 0U;
            if ((int32_t)(now - next_full_ms) >= 0) {
                next_full_ms = now + 2000U;
                force_full = 1U;
            }

            BuckStatus st = Buck_status();
            if (oled_bus.has_scr1) {
                if (!oled_render_screen1_monitor(oled_bus.scr1_addr, oled_bus.scr1_off,
                                                 latest_vin_uv, latest_iin_ua,
                                                 latest_vout_uv, latest_iout_ua,
                                                 &st, &ui, force_full)) {
                    oled_bus.has_scr1 = false;
                    next_heal_ms = now + 300U;
                }
            }
            if (oled_bus.has_scr2) {
                if (!oled_render_screen2_menu(oled_bus.scr2_addr, oled_bus.scr2_off,
                                              latest_vin_uv, &st, &ui, force_full)) {
                    oled_bus.has_scr2 = false;
                    next_heal_ms = now + 300U;
                }
            }
        }
    }
}
