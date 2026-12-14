#include <stddef.h>
#include <stdint.h>
#include "stm32g474_regs.h"
#include "oled.h"

void *memset(void *dst, int c, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    while (n--) {
        *p++ = (uint8_t)c;
    }
    return dst;
}

/* ============================================================================
 * MCU-27 (27电赛 STM32G474VET6 主控核心板 V1.0) 首板外设自检固件（含 OLED + 按键蜂鸣）
 * 引脚严格对照 docs/boards/MCU-27_27电赛主控核心板/SCH_Schematic1_2026-12-08.pdf
 * ============================================================================ */

static volatile uint32_t g_ms_ticks = 0;
static uint32_t g_sysclk_hz = 16000000UL;
static uint32_t g_rcc_csr_boot = 0;

void SysTick_Handler(void) {
    g_ms_ticks++;
}

static void delay_ms(uint32_t ms) {
    uint32_t start = g_ms_ticks;
    while ((uint32_t)(g_ms_ticks - start) < ms) {
        __asm__ volatile ("nop");
    }
}

static void busy_delay_cycles(uint32_t cycles) {
    while (cycles--) {
        __asm__ volatile ("nop");
    }
}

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

/* ---------- 板载 LED（低电平点亮）与蜂鸣器（PE7 高电平经 Q3 驱动） ---------- */
static inline void led_run(uint32_t on) { GPIOE->BSRR = on ? (1UL << (5 + 16)) : (1UL << 5); }
static inline void led_alm(uint32_t on) { GPIOE->BSRR = on ? (1UL << (4 + 16)) : (1UL << 4); }
static inline void led_com(uint32_t on) { GPIOE->BSRR = on ? (1UL << (3 + 16)) : (1UL << 3); }
static inline void buzz_set(uint32_t on) { GPIOE->BSRR = on ? (1UL << 7) : (1UL << (7 + 16)); }

/* 有源蜂鸣器 TMB12A05 (5V 2.4kHz, PE7 高电平经 Q3 S8050 驱动) */
static void buzz_beep_ms(uint32_t ms) {
    buzz_set(1);
    delay_ms(ms);
    buzz_set(0);
}

/* ---------- 轻量字符串格式化（用于 OLED 显示，零 libc 依赖） ---------- */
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
        return str_append_u32(p, end, (uint32_t)(-v));
    }
    return str_append_u32(p, end, (uint32_t)v);
}

static char *str_append_hex(char *p, const char *end, uint32_t v, int digits) {
    static const char hex[] = "0123456789ABCDEF";
    for (int i = digits - 1; i >= 0 && p < end; i--) {
        *p++ = hex[(v >> (i * 4)) & 0xFUL];
    }
    *p = '\0';
    return p;
}

/* ---------- LPUART1（无线 DAPLink COM4：PB10 RX / PB11 TX，HSI16 115200 8N1） ---------- */
static void lpuart1_init(void) {
    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 10)) | (2UL << 10);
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
    LPUART1->CR1 = (1UL << 3) | (1UL << 2) | (1UL << 0);
}

static void uart_putc(char c) {
    while ((LPUART1->ISR & (1UL << 7)) == 0U) {}
    LPUART1->TDR = (uint8_t)c;
}

static void uart_puts(const char *s) {
    led_com(1);
    while (*s) {
        if (*s == '\n') uart_putc('\r');
        uart_putc(*s++);
    }
    while ((LPUART1->ISR & (1UL << 6)) == 0U) {}
    led_com(0);
}

static void uart_put_u32(uint32_t v) {
    char buf[12];
    str_append_u32(buf, buf + 11, v);
    uart_puts(buf);
}

static void uart_put_i32(int32_t v) {
    char buf[14];
    str_append_i32(buf, buf + 13, v);
    uart_puts(buf);
}

static void uart_put_hex(uint32_t v, int digits) {
    char buf[12];
    str_append_hex(buf, buf + 11, v, digits);
    uart_puts(buf);
}

static int uart_getc_nonblock(void) {
    if (LPUART1->ISR & (1UL << 3)) {
        LPUART1->ICR = (1UL << 3);
    }
    if (LPUART1->ISR & (1UL << 5)) {
        return (int)(LPUART1->RDR & 0xFFU);
    }
    return -1;
}

/* ---------- 时钟配置：尝试 24 MHz HSE Bypass → 170 MHz PLL ---------- */
static int clock_init_hse_170m(void) {
    g_rcc_csr_boot = RCC->CSR;
    RCC->CSR |= (1UL << 23); /* RMVF */

    RCC->CR |= (1UL << 8); /* HSION = 1 */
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

    RCC->PLLCFGR = (3UL << 0)   /* HSE */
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

/* ---------- 10 路 PWM_DIS 安全高电平初始化与回读 ---------- */
typedef struct {
    GPIO_TypeDef *port;
    uint8_t pin;
} PinDef;

static const PinDef kPwmDisPins[10] = {
    { GPIOD,  3 }, { GPIOD,  4 }, { GPIOD,  5 }, { GPIOD,  6 }, { GPIOD,  7 },
    { GPIOD,  9 }, { GPIOD, 15 }, { GPIOF,  2 }, { GPIOF,  9 }, { GPIOF, 10 },
};

static uint32_t pwm_dis_init_and_check(void) {
    for (uint32_t i = 0; i < 10U; i++) {
        kPwmDisPins[i].port->BSRR = (1UL << kPwmDisPins[i].pin);
        gpio_set_otype(kPwmDisPins[i].port, kPwmDisPins[i].pin, 0);
        gpio_set_pupd(kPwmDisPins[i].port, kPwmDisPins[i].pin, 0);
        gpio_set_mode(kPwmDisPins[i].port, kPwmDisPins[i].pin, 1);
    }
    busy_delay_cycles(2000);
    uint32_t mask = 0;
    for (uint32_t i = 0; i < 10U; i++) {
        if (kPwmDisPins[i].port->IDR & (1UL << kPwmDisPins[i].pin)) {
            mask |= (1UL << i);
        }
    }
    return mask;
}

/* ---------- ADC1 内部通道自检：VREFINT (CH18)、VSENSE (CH16)、VBAT/3 (CH17) ---------- */
typedef struct {
    uint32_t adc_ok;
    uint32_t vrefbuf_csr;
    uint32_t vrefint_raw;
    uint32_t vrefint_cal;
    uint32_t vref_plus_mv;
    uint32_t vbat_raw;
    uint32_t vdd_3v3_mv;
    uint32_t ts_raw;
    uint32_t ts_cal1;
    uint32_t ts_cal2;
    int32_t  temp_c_x10;
} AnalogResult;

static uint32_t adc1_read_ch_avg16(uint32_t ch) {
    uint32_t sum = 0;
    ADC1->SQR1 = (ch & 0x1FUL) << 6;
    for (int i = 0; i < 16; i++) {
        ADC1->ISR = (1UL << 2) | (1UL << 3);
        ADC1->CR |= (1UL << 2);
        uint32_t to = 200000UL;
        while (((ADC1->ISR & (1UL << 2)) == 0U) && to > 0U) to--;
        sum += (ADC1->DR & 0xFFFUL);
    }
    return (sum + 8U) / 16U;
}

static void adc1_selftest(AnalogResult *r) {
    VREFBUF->CSR = 0x2UL; /* ENVR=0, HIZ=1 */
    r->vrefbuf_csr = VREFBUF->CSR;

    RCC->AHB2ENR |= (1UL << 13);
    busy_delay_cycles(200);

    if ((ADC1->CR & (1UL << 0)) == 0U) {
        ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22) | (1UL << 23);
        ADC1->CR = 0;
        ADC1->CR = (1UL << 28);
        delay_ms(2);

        ADC1->CR |= (1UL << 31);
        uint32_t to = 500000UL;
        while ((ADC1->CR & (1UL << 31)) && to > 0U) to--;
        if (to == 0U) { r->adc_ok = 0; return; }

        ADC1->SMPR2 = (7UL << 18) | (7UL << 21) | (7UL << 24);
        ADC1->CFGR = 0;
        ADC1->CFGR2 = 0;

        ADC1->ISR = (1UL << 0);
        ADC1->CR |= (1UL << 0);
        to = 500000UL;
        while (((ADC1->ISR & (1UL << 0)) == 0U) && to > 0U) to--;
        if (to == 0U) { r->adc_ok = 0; return; }
    } else {
        ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22) | (1UL << 23);
    }
    delay_ms(2);

    (void)adc1_read_ch_avg16(18);
    r->vrefint_raw = adc1_read_ch_avg16(18);
    r->ts_raw      = adc1_read_ch_avg16(16);

    ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22) | (1UL << 24);
    delay_ms(1);
    (void)adc1_read_ch_avg16(17);
    r->vbat_raw = adc1_read_ch_avg16(17);
    ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22);

    r->vrefint_cal = *VREFINT_CAL_ADDR;
    r->ts_cal1     = *TS_CAL1_ADDR;
    r->ts_cal2     = *TS_CAL2_ADDR;

    if (r->vrefint_raw > 100U) {
        r->vref_plus_mv = (3000UL * r->vrefint_cal) / r->vrefint_raw;
        r->vdd_3v3_mv   = (3UL * r->vbat_raw * r->vref_plus_mv) / 4095UL;
        if (r->ts_cal2 > r->ts_cal1) {
            int32_t ts_at_3v = (int32_t)((r->ts_raw * r->vref_plus_mv) / 3000UL);
            r->temp_c_x10 = 300 + (1000 * (ts_at_3v - (int32_t)r->ts_cal1)) / (int32_t)(r->ts_cal2 - r->ts_cal1);
        }
        r->adc_ok = 1;
    } else {
        r->adc_ok = 0;
    }
}

/* ---------- SPI1 + W25Q128JVSIQ ---------- */
typedef struct {
    uint8_t jedec[3];
    uint8_t uid[8];
    uint8_t sr1;
    uint8_t ok;
} FlashResult;

static inline void flash_cs(uint32_t low) {
    GPIOA->BSRR = low ? (1UL << (4 + 16)) : (1UL << 4);
}

static uint8_t spi1_xfer(uint8_t tx) {
    while ((SPI1->SR & (1UL << 1)) == 0U) {}
    SPI1_DR8 = tx;
    while ((SPI1->SR & (1UL << 0)) == 0U) {}
    return SPI1_DR8;
}

static void spi1_flash_selftest(FlashResult *f) {
    RCC->APB2ENR |= (1UL << 12);

    flash_cs(0);
    gpio_set_otype(GPIOA, 4, 0);
    gpio_set_speed(GPIOA, 4, 2);
    gpio_set_pupd(GPIOA, 4, 0);
    gpio_set_mode(GPIOA, 4, 1);

    gpio_set_af(GPIOA, 5, 5);
    gpio_set_af(GPIOB, 4, 5);
    gpio_set_af(GPIOB, 5, 5);
    gpio_set_otype(GPIOA, 5, 0);
    gpio_set_otype(GPIOB, 4, 0);
    gpio_set_otype(GPIOB, 5, 0);
    gpio_set_speed(GPIOA, 5, 2);
    gpio_set_speed(GPIOB, 4, 2);
    gpio_set_speed(GPIOB, 5, 2);
    gpio_set_pupd(GPIOA, 5, 0);
    gpio_set_pupd(GPIOB, 4, 1);
    gpio_set_pupd(GPIOB, 5, 0);
    gpio_set_mode(GPIOA, 5, 2);
    gpio_set_mode(GPIOB, 4, 2);
    gpio_set_mode(GPIOB, 5, 2);

    SPI1->CR1 = 0;
    SPI1->CR1 = (1UL << 9) | (1UL << 8) | (5UL << 3) | (1UL << 2);
    SPI1->CR2 = (1UL << 12) | (7UL << 8);
    SPI1->CR1 |= (1UL << 6);

    delay_ms(1);

    flash_cs(1); (void)spi1_xfer(0xAB); flash_cs(0);
    delay_ms(1);

    flash_cs(1);
    (void)spi1_xfer(0x9F);
    f->jedec[0] = spi1_xfer(0xFF);
    f->jedec[1] = spi1_xfer(0xFF);
    f->jedec[2] = spi1_xfer(0xFF);
    flash_cs(0);

    flash_cs(1);
    (void)spi1_xfer(0x05);
    f->sr1 = spi1_xfer(0xFF);
    flash_cs(0);

    flash_cs(1);
    (void)spi1_xfer(0x4B);
    for (int i = 0; i < 4; i++) (void)spi1_xfer(0xFF);
    for (int i = 0; i < 8; i++) f->uid[i] = spi1_xfer(0xFF);
    flash_cs(0);

    f->ok = (f->jedec[0] == 0xEFU && f->jedec[1] == 0x40U && f->jedec[2] == 0x18U) ? 1U : 0U;
}

/* ---------- I2C1 上拉检测、总线扫描与 OLED 自动点亮 ----------
 * 实物双屏驱动配置：
 *   0x3C (8位 0x78) = 1.3寸 SH1106  -> 列偏移 col_offset = 2 (132列显存，可视区 2..129)
 *   0x3D (8位 0x7A) = 0.96寸 SSD1306 -> 列偏移 col_offset = 0 (128列显存，可视区 0..127)
 */
static uint8_t oled_col_offset_for_addr(uint8_t addr7) {
    return (addr7 == 0x3CU) ? OLED_OFFSET_SH1106 : OLED_OFFSET_SSD1306;
}

typedef struct {
    uint8_t idle_scl;
    uint8_t idle_sda;
    uint8_t found_count;
    uint8_t found_addrs[16];
    uint8_t oled_count;
    uint8_t oled_addrs[2];
    uint8_t oled_offsets[2];
} I2cResult;

static void i2c1_selftest_and_oled_init(I2cResult *r) {
    I2C1->CR1 = 0;
    gpio_set_pupd(GPIOA, 15, 0);
    gpio_set_pupd(GPIOB,  9, 0);
    gpio_set_mode(GPIOA, 15, 0);
    gpio_set_mode(GPIOB,  9, 0);
    busy_delay_cycles(2000);
    r->idle_scl = (GPIOA->IDR & (1UL << 15)) ? 1U : 0U;
    r->idle_sda = (GPIOB->IDR & (1UL << 9))  ? 1U : 0U;
    r->found_count = 0;
    r->oled_count = 0;

    if (!r->idle_scl || !r->idle_sda) {
        return;
    }

    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 12)) | (2UL << 12); /* HSI16 */
    RCC->APB1ENR1 |= (1UL << 21); /* I2C1EN */

    gpio_set_af(GPIOA, 15, 4);
    gpio_set_af(GPIOB,  9, 4);
    gpio_set_otype(GPIOA, 15, 1);
    gpio_set_otype(GPIOB,  9, 1);
    gpio_set_speed(GPIOA, 15, 1);
    gpio_set_speed(GPIOB,  9, 1);
    gpio_set_mode(GPIOA, 15, 2);
    gpio_set_mode(GPIOB,  9, 2);

    /* 200 kHz @ 16 MHz HSI16 (PRESC=1, SCLDEL=3, SDADEL=1, SCLH=14, SCLL=21) */
    I2C1->CR1 = 0;
    I2C1->TIMINGR = 0x10310E15UL;
    I2C1->CR1 = (1UL << 0);

    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        I2C1->ICR = 0x3F38UL;
        I2C1->CR2 = ((uint32_t)addr << 1) | (1UL << 25) | (1UL << 13);
        uint32_t to = 50000UL;
        while (((I2C1->ISR & (1UL << 5)) == 0U) && to > 0U) to--;
        if (to > 0U && ((I2C1->ISR & (1UL << 4)) == 0U) && ((I2C1->ISR & (1UL << 8)) == 0U)) {
            if (r->found_count < 16U) {
                r->found_addrs[r->found_count++] = addr;
            }
            if ((addr == 0x3CU || addr == 0x3DU) && r->oled_count < 2U) {
                uint8_t off = oled_col_offset_for_addr(addr);
                if (oled_init(addr, off)) {
                    r->oled_addrs[r->oled_count] = addr;
                    r->oled_offsets[r->oled_count] = off;
                    r->oled_count++;
                }
            }
        }
        I2C1->ICR = 0x3F38UL;
    }
}

/* ---------- 按键 UP/DOWN/LEFT/RIGHT（对照 PCB 丝印）与编码器 SW7 (TIM4) ----------
 * bit0 = UP    (SW4 / KEY2 / PE2)
 * bit1 = DOWN  (SW5 / KEY3 / PE1)
 * bit2 = LEFT  (SW3 / KEY1 / PE0)
 * bit3 = RIGHT (SW6 / KEY4 / PE6)
 */
#define BTN_UP_BIT     (1U << 0)
#define BTN_DOWN_BIT   (1U << 1)
#define BTN_LEFT_BIT   (1U << 2)
#define BTN_RIGHT_BIT  (1U << 3)

typedef struct {
    uint8_t key_idle_mask;
    uint8_t enc_a_idle;
    uint8_t enc_b_idle;
    uint8_t enc_key_idle;
} InputResult;

static uint8_t read_keys_raw(void) {
    uint8_t m = 0;
    if (GPIOE->IDR & (1UL << 2)) m |= BTN_UP_BIT;    /* UP:    SW4 / PE2 */
    if (GPIOE->IDR & (1UL << 1)) m |= BTN_DOWN_BIT;  /* DOWN:  SW5 / PE1 */
    if (GPIOE->IDR & (1UL << 0)) m |= BTN_LEFT_BIT;  /* LEFT:  SW3 / PE0 */
    if (GPIOE->IDR & (1UL << 6)) m |= BTN_RIGHT_BIT; /* RIGHT: SW6 / PE6 */
    return m;
}

static void inputs_and_encoder_init(InputResult *r) {
    const uint8_t kpins[4] = {0, 2, 1, 6};
    for (int i = 0; i < 4; i++) {
        gpio_set_mode(GPIOE, kpins[i], 0);
        gpio_set_pupd(GPIOE, kpins[i], 1);
    }
    gpio_set_mode(GPIOB, 6, 0); gpio_set_pupd(GPIOB, 6, 0);
    gpio_set_mode(GPIOB, 7, 0); gpio_set_pupd(GPIOB, 7, 0);
    gpio_set_mode(GPIOD, 2, 0); gpio_set_pupd(GPIOD, 2, 0);
    delay_ms(30); /* 等 C25~C28 100nF 经片内 40kΩ 充满 */

    r->key_idle_mask = read_keys_raw();
    r->enc_a_idle    = (GPIOB->IDR & (1UL << 6)) ? 1U : 0U;
    r->enc_b_idle    = (GPIOB->IDR & (1UL << 7)) ? 1U : 0U;
    r->enc_key_idle  = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;

    RCC->APB1ENR1 |= (1UL << 2); /* TIM4EN */
    gpio_set_af(GPIOB, 6, 2);
    gpio_set_af(GPIOB, 7, 2);
    gpio_set_mode(GPIOB, 6, 2);
    gpio_set_mode(GPIOB, 7, 2);

    TIM4->CR1 = 0;
    TIM4->SMCR = 3UL;
    TIM4->CCMR1 = (6UL << 4) | (1UL << 0) | (6UL << 12) | (1UL << 8);
    TIM4->CCER = 0;
    TIM4->ARR = 0xFFFFUL;
    TIM4->CNT = 0;
    TIM4->CR1 = 1UL;
}

/* ---------- 刷新 OLED 面板（双屏分屏 / 单屏自动回退） ---------- */
static void oled_render_screen1_hw(uint8_t addr7, uint8_t col_offset, int hse_ok, uint32_t dis_mask,
                                   const AnalogResult *an, const FlashResult *fl,
                                   const I2cResult *i2c, int all_pass) {
    char line[24];
    char *p;
    char *end = line + 21;
    const uint32_t *uid = (const uint32_t *)UID_BASE_ADDR;

    oled_clear();

    /* Row 0: 屏 1 标题 + PASS/WARN 反白徽章 */
    p = line;
    p = str_append(p, end, "OLED1 0x");
    p = str_append_hex(p, end, addr7, 2);
    oled_draw_str(0, 0, line);
    oled_draw_str_inv(0, 15, all_pass ? " PASS " : " WARN ");

    /* Row 1: 分隔线 */
    oled_draw_str(1, 0, "---------------------");

    /* Row 2: 时钟 + 芯片温度 */
    p = line;
    p = str_append(p, end, "CLK:");
    p = str_append_u32(p, end, g_sysclk_hz / 1000000UL);
    p = str_append(p, end, hse_ok ? "MHz  T:" : "M*   T:");
    p = str_append_i32(p, end, an->temp_c_x10 / 10);
    p = str_append(p, end, ".");
    p = str_append_u32(p, end, (uint32_t)((an->temp_c_x10 < 0 ? -an->temp_c_x10 : an->temp_c_x10) % 10));
    p = str_append(p, end, "C");
    oled_draw_str(2, 0, line);

    /* Row 3: 外部基准 REF2030 + 3.3V 轨压 */
    p = line;
    p = str_append(p, end, "REF:");
    p = str_append_u32(p, end, an->vref_plus_mv);
    p = str_append(p, end, "mV 3V3:");
    p = str_append_u32(p, end, an->vdd_3v3_mv);
    oled_draw_str(3, 0, line);

    /* Row 4: 10路 DIS 状态 */
    p = line;
    p = str_append(p, end, "DIS:0x");
    p = str_append_hex(p, end, dis_mask, 3);
    p = str_append(p, end, dis_mask == 0x3FFU ? " (10/10 HI)" : " (ERR!)");
    oled_draw_str(4, 0, line);

    /* Row 5: W25Q128 Flash JEDEC */
    p = line;
    p = str_append(p, end, "W25Q:");
    p = str_append_hex(p, end, fl->jedec[0], 2);
    p = str_append_hex(p, end, fl->jedec[1], 2);
    p = str_append_hex(p, end, fl->jedec[2], 2);
    p = str_append(p, end, fl->ok ? " [OK]" : " [ERR]");
    oled_draw_str(5, 0, line);

    /* Row 6: 芯片 UID 前 8 位（便于区分 01/02/03 板） */
    p = line;
    p = str_append(p, end, "UID:");
    p = str_append_hex(p, end, uid[0], 8);
    p = str_append(p, end, "  G474");
    oled_draw_str(6, 0, line);

    /* Row 7: 双 OLED 总线地址与驱动指示 */
    p = line;
    p = str_append(p, end, "SH1106:");
    p = str_append_hex(p, end, i2c->oled_addrs[0], 2);
    p = str_append(p, end, " SSD:");
    p = str_append_hex(p, end, i2c->oled_addrs[1], 2);
    oled_draw_str(7, 0, line);

    (void)oled_flush(addr7, col_offset);
}

static void oled_render_screen2_hmi(uint8_t addr7, uint8_t col_offset, uint8_t keys_raw,
                                    uint8_t enc_key_raw, int16_t enc_cnt, const char *last_action) {
    char line[24];
    char *p;
    char *end = line + 21;

    oled_clear();

    /* Row 0: 屏 2 标题 + HMI 反白徽章 */
    p = line;
    p = str_append(p, end, "OLED2 0x");
    p = str_append_hex(p, end, addr7, 2);
    oled_draw_str(0, 0, line);
    oled_draw_str_inv(0, 15, " HMI  ");

    /* Row 1: 分隔线 */
    oled_draw_str(1, 0, "---------------------");

    /* Row 2: 方向键实时状态 */
    p = line;
    p = str_append(p, end, "U:");
    p = str_append(p, end, (keys_raw & BTN_UP_BIT)    ? "-" : "1");
    p = str_append(p, end, "  D:");
    p = str_append(p, end, (keys_raw & BTN_DOWN_BIT)  ? "-" : "1");
    p = str_append(p, end, "  L:");
    p = str_append(p, end, (keys_raw & BTN_LEFT_BIT)  ? "-" : "1");
    p = str_append(p, end, "  R:");
    p = str_append(p, end, (keys_raw & BTN_RIGHT_BIT) ? "-" : "1");
    oled_draw_str(2, 0, line);

    /* Row 3: 编码器按键 + 最近动作 */
    p = line;
    p = str_append(p, end, "ENC_K:");
    p = str_append(p, end, enc_key_raw ? "-" : "1");
    p = str_append(p, end, "  ACT:");
    p = str_append(p, end, last_action);
    oled_draw_str(3, 0, line);

    /* Row 4: 编码器档位(CNT/2) 与原始计数 */
    p = line;
    p = str_append(p, end, "ENC:");
    p = str_append_i32(p, end, (int32_t)(enc_cnt / 2));
    p = str_append(p, end, "  (RAW:");
    p = str_append_i32(p, end, (int32_t)enc_cnt);
    p = str_append(p, end, ")");
    oled_draw_str(4, 0, line);

    /* Row 5: 分隔线 */
    oled_draw_str(5, 0, "---------------------");

    /* Row 6~7: 实体按键操作提示 */
    oled_draw_str(6, 0, "UP:BEEP   DOWN:ZERO");
    oled_draw_str(7, 0, "LEFT:LED  RIGHT:TEST");

    (void)oled_flush(addr7, col_offset);
}

static void oled_render_dashboard(int hse_ok, uint32_t dis_mask, const AnalogResult *an,
                                  const FlashResult *fl, const I2cResult *i2c, int all_pass,
                                  uint8_t keys_raw, uint8_t enc_key_raw, int16_t enc_cnt,
                                  const char *last_action, int update_hw_screen) {
    if (i2c->oled_count == 0U) {
        return;
    }

    if (i2c->oled_count >= 2U) {
        /* 双 OLED 独立分屏：屏 1 (0x3C SH1106) 显硬件体检，屏 2 (0x3D SSD1306) 显按键/编码器交互 */
        if (update_hw_screen) {
            oled_render_screen1_hw(i2c->oled_addrs[0], i2c->oled_offsets[0], hse_ok, dis_mask, an, fl, i2c, all_pass);
        }
        oled_render_screen2_hmi(i2c->oled_addrs[1], i2c->oled_offsets[1], keys_raw, enc_key_raw, enc_cnt, last_action);
        return;
    }

    /* 单 OLED 回退模式：浓缩显示全部信息 */
    char line[24];
    char *p;
    char *end = line + 21;

    oled_clear();

    oled_draw_str(0, 0, "MCU-27 TEST  ");
    oled_draw_str_inv(0, 14, all_pass ? " PASS " : " WARN ");

    p = line;
    p = str_append(p, end, "CLK:");
    p = str_append_u32(p, end, g_sysclk_hz / 1000000UL);
    p = str_append(p, end, hse_ok ? "MHz  T:" : "M*   T:");
    p = str_append_i32(p, end, an->temp_c_x10 / 10);
    p = str_append(p, end, ".");
    p = str_append_u32(p, end, (uint32_t)((an->temp_c_x10 < 0 ? -an->temp_c_x10 : an->temp_c_x10) % 10));
    p = str_append(p, end, "C");
    oled_draw_str(1, 0, line);

    p = line;
    p = str_append(p, end, "REF:");
    p = str_append_u32(p, end, an->vref_plus_mv);
    p = str_append(p, end, "mV 3V3:");
    p = str_append_u32(p, end, an->vdd_3v3_mv);
    oled_draw_str(2, 0, line);

    p = line;
    p = str_append(p, end, "DIS:");
    p = str_append_hex(p, end, dis_mask, 3);
    p = str_append(p, end, "  W25Q:");
    p = str_append(p, end, fl->ok ? "OK" : "FAIL");
    oled_draw_str(3, 0, line);

    p = line;
    p = str_append(p, end, "I2C:");
    p = str_append_hex(p, end, i2c->oled_addrs[0], 2);
    p = str_append(p, end, "    B:");
    p = str_append(p, end, (keys_raw & BTN_UP_BIT)    ? "-" : "U");
    p = str_append(p, end, (keys_raw & BTN_DOWN_BIT)  ? "-" : "D");
    p = str_append(p, end, (keys_raw & BTN_LEFT_BIT)  ? "-" : "L");
    p = str_append(p, end, (keys_raw & BTN_RIGHT_BIT) ? "-" : "R");
    p = str_append(p, end, enc_key_raw ? " E:-" : " E:P");
    oled_draw_str(4, 0, line);

    p = line;
    p = str_append(p, end, "ENC:");
    p = str_append_i32(p, end, (int32_t)(enc_cnt / 2));
    p = str_append(p, end, " (");
    p = str_append_i32(p, end, (int32_t)enc_cnt);
    p = str_append(p, end, ") ");
    p = str_append(p, end, last_action);
    oled_draw_str(5, 0, line);

    oled_draw_str(6, 0, "UP:BEEP   DOWN:ZERO");
    oled_draw_str(7, 0, "LEFT:LED  RIGHT:TEST");

    (void)oled_flush(i2c->oled_addrs[0], i2c->oled_offsets[0]);
}

/* ---------- 打印完整串口自检报告 ---------- */
static void print_report(int hse_ok, uint32_t dis_mask, const AnalogResult *an,
                         const FlashResult *fl, const I2cResult *i2c, const InputResult *in,
                         int all_pass) {
    const uint32_t *uid = (const uint32_t *)UID_BASE_ADDR;
    uart_puts("\n================ MCU-27 SELF-TEST REPORT ================\n");

    uart_puts("[CHIP]  DBGMCU_ID=0x"); uart_put_hex(DBGMCU_IDCODE, 8);
    uart_puts(" FLASH="); uart_put_u32(*FLASH_SIZE_ADDR); uart_puts("KiB");
    uart_puts(" PKG=0x"); uart_put_hex(PKG_DATA_REG & 0x1FUL, 2);
    uart_puts(" OPTR=0x"); uart_put_hex(FLASH->OPTR, 8); uart_puts("\n");

    uart_puts("[UID]   ");
    uart_put_hex(uid[0], 8); uart_putc('-');
    uart_put_hex(uid[1], 8); uart_putc('-');
    uart_put_hex(uid[2], 8); uart_puts("\n");

    uart_puts("[CLK]   HSE_24M_BYPASS="); uart_puts(hse_ok ? "PASS" : "FAIL");
    uart_puts(" SYSCLK="); uart_put_u32(g_sysclk_hz / 1000000UL); uart_puts("MHz");
    uart_puts(" RCC_CSR=0x"); uart_put_hex(g_rcc_csr_boot, 8); uart_puts("\n");

    uart_puts("[PWR]   VREFBUF_CSR=0x"); uart_put_hex(an->vrefbuf_csr, 2);
    uart_puts(an->vrefbuf_csr == 0x2U ? "(HIZ_OK)" : "(WARN!)");
    uart_puts(" UCPD_DBDIS="); uart_put_u32((PWR->CR3 >> 14) & 1UL); uart_puts("\n");

    uart_puts("[ANLG]  ADC="); uart_puts(an->adc_ok ? "OK" : "FAIL");
    uart_puts(" VREF+="); uart_put_u32(an->vref_plus_mv); uart_puts("mV");
    uart_puts(" (VREFINT_RAW="); uart_put_u32(an->vrefint_raw);
    uart_puts("/CAL="); uart_put_u32(an->vrefint_cal); uart_puts(")");
    uart_puts(" VDD_3V3="); uart_put_u32(an->vdd_3v3_mv); uart_puts("mV");
    uart_puts(" TEMP="); uart_put_i32(an->temp_c_x10 / 10); uart_putc('.');
    uart_put_u32((uint32_t)((an->temp_c_x10 < 0 ? -an->temp_c_x10 : an->temp_c_x10) % 10));
    uart_puts("C\n");

    uart_puts("[DIS]   PWM1..10_DIS=0x"); uart_put_hex(dis_mask, 3);
    uart_puts(dis_mask == 0x3FFU ? " (ALL_10_HIGH_PASS)\n" : " (FAIL!)\n");

    uart_puts("[FLASH] W25Q128 JEDEC=");
    uart_put_hex(fl->jedec[0], 2); uart_putc(' ');
    uart_put_hex(fl->jedec[1], 2); uart_putc(' ');
    uart_put_hex(fl->jedec[2], 2);
    uart_puts(fl->ok ? " (PASS)" : " (FAIL)");
    uart_puts(" SR1=0x"); uart_put_hex(fl->sr1, 2);
    uart_puts(" UID=");
    for (int i = 0; i < 8; i++) uart_put_hex(fl->uid[i], 2);
    uart_puts("\n");

    uart_puts("[I2C1]  IDLE_PULLUP SCL="); uart_put_u32(i2c->idle_scl);
    uart_puts(" SDA="); uart_put_u32(i2c->idle_sda);
    uart_puts((i2c->idle_scl && i2c->idle_sda) ? " (PASS)" : " (FAIL)");
    uart_puts(" FOUND="); uart_put_u32(i2c->found_count);
    for (uint8_t i = 0; i < i2c->found_count; i++) {
        uart_puts(" 0x"); uart_put_hex(i2c->found_addrs[i], 2);
    }
    uart_puts(" OLED_ACTIVE="); uart_put_u32(i2c->oled_count);
    uart_puts("\n");

    uart_puts("[INPUT] UDLR_IDLE=0x"); uart_put_hex(in->key_idle_mask, 1);
    uart_puts(in->key_idle_mask == 0xFU ? "(ALL_HIGH_PASS)" : "(LOW_DETECTED)");
    uart_puts(" ENC_A="); uart_put_u32(in->enc_a_idle);
    uart_puts(" ENC_B="); uart_put_u32(in->enc_b_idle);
    uart_puts(" ENC_KEY="); uart_put_u32(in->enc_key_idle);
    uart_puts("\n");

    uart_puts("[SUM]   OVERALL="); uart_puts(all_pass ? "PASS" : "CHECK_WARN");
    uart_puts(" | UP=BEEP DOWN=ZERO LEFT=LED RIGHT=TEST | CMD: r/b/l\n");
    uart_puts("=========================================================\n");
}

static void led_boot_sequence(void) {
    led_run(0); led_alm(0); led_com(0);
    led_run(1); delay_ms(120); led_run(0);
    led_alm(1); delay_ms(120); led_alm(0);
    led_com(1); delay_ms(120); led_com(0);
}

static int evaluate_pass(int hse_ok, uint32_t dis_mask, const AnalogResult *an,
                         const FlashResult *fl, const I2cResult *i2c, const InputResult *in) {
    int vref_ok = (an->adc_ok && an->vref_plus_mv >= 2900U && an->vref_plus_mv <= 3100U);
    int vdd_ok  = (an->adc_ok && an->vdd_3v3_mv >= 3100U && an->vdd_3v3_mv <= 3500U);
    return (hse_ok && dis_mask == 0x3FFU && fl->ok &&
            i2c->idle_scl && i2c->idle_sda && vref_ok && vdd_ok &&
            in->key_idle_mask == 0xFU && in->enc_key_idle);
}

int main(void) {
    volatile uint32_t *nvic_icer = (volatile uint32_t *)0xE000E180UL;
    volatile uint32_t *nvic_icpr = (volatile uint32_t *)0xE000E280UL;
    for (int i = 0; i < 4; i++) {
        nvic_icer[i] = 0xFFFFFFFFUL;
        nvic_icpr[i] = 0xFFFFFFFFUL;
    }

    RCC->APB1ENR1 |= (1UL << 28); /* PWREN */
    RCC->APB2ENR  |= (1UL << 0);  /* SYSCFGEN */
    RCC->AHB2ENR  |= 0x7FUL;      /* GPIOA..GPIOG */
    busy_delay_cycles(200);

    PWR->CR3 |= (1UL << 14);      /* UCPD_DBDIS = 1 */
    VREFBUF->CSR = 0x2UL;         /* ENVR=0, HIZ=1 */
    uint32_t dis_mask = pwm_dis_init_and_check();

    GPIOE->BSRR = (1UL << 3) | (1UL << 4) | (1UL << 5) | (1UL << (7 + 16));
    gpio_set_mode(GPIOE, 3, 1);
    gpio_set_mode(GPIOE, 4, 1);
    gpio_set_mode(GPIOE, 5, 1);
    gpio_set_mode(GPIOE, 7, 1);

    int hse_ok = clock_init_hse_170m();

    SysTick->LOAD = (g_sysclk_hz / 1000UL) - 1UL;
    SysTick->VAL  = 0;
    SysTick->CTRL = 0x7UL;

    lpuart1_init();
    led_boot_sequence();

    AnalogResult an = {0};
    FlashResult  fl = {0};
    I2cResult    i2c = {0};
    InputResult  in = {0};

    adc1_selftest(&an);
    spi1_flash_selftest(&fl);
    i2c1_selftest_and_oled_init(&i2c);
    inputs_and_encoder_init(&in);

    int all_pass = evaluate_pass(hse_ok, dis_mask, &an, &fl, &i2c, &in);
    led_alm(all_pass ? 0U : 1U);

    uint8_t prev_keys = read_keys_raw();
    uint8_t prev_ekey = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;
    int16_t prev_cnt  = (int16_t)TIM4->CNT;
    const char *last_act = "READY";

    oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, prev_keys, prev_ekey, prev_cnt, last_act, 1);
    print_report(hse_ok, dis_mask, &an, &fl, &i2c, &in, all_pass);

    uint32_t last_blink = g_ms_ticks;
    uint32_t last_print = g_ms_ticks;
    uint32_t run_state = 0;

    for (;;) {
        uint32_t now = g_ms_ticks;

        if ((uint32_t)(now - last_blink) >= 250U) {
            last_blink = now;
            run_state ^= 1U;
            led_run(run_state);
        }

        if ((uint32_t)(now - last_print) >= 3000U) {
            last_print = now;
            print_report(hse_ok, dis_mask, &an, &fl, &i2c, &in, all_pass);
        }

        int ch = uart_getc_nonblock();
        if (ch == 'r' || ch == 'R') {
            print_report(hse_ok, dis_mask, &an, &fl, &i2c, &in, all_pass);
        } else if (ch == 'b' || ch == 'B') {
            uart_puts("[CMD] Buzzer test (80ms)\n");
            last_act = "BEEP";
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, prev_keys, prev_ekey, prev_cnt, last_act, 0);
            buzz_beep_ms(80);
        } else if (ch == 'l' || ch == 'L') {
            uart_puts("[CMD] LED sequence test\n");
            led_boot_sequence();
            led_alm(all_pass ? 0U : 1U);
        }

        uint8_t keys = read_keys_raw();
        uint8_t ekey = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;
        int16_t cnt  = (int16_t)TIM4->CNT;

        /* 检测下降沿（低有效按键按下） */
        uint8_t key_fall = (uint8_t)(prev_keys & (uint8_t)(~keys));
        uint8_t ekey_fall = (uint8_t)(prev_ekey & (uint8_t)(~ekey));

        int need_refresh = (keys != prev_keys || ekey != prev_ekey || cnt != prev_cnt);
        int need_hw_refresh = 0;

        if (key_fall & BTN_UP_BIT) {
            /* UP (SW4/PE2): 蜂鸣器测试（按下响，按住持续响） */
            last_act = "UP:BZ";
            uart_puts("[UP] Buzzer ON\n");
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, keys, ekey, cnt, last_act, 0);
            buzz_set(1);
            delay_ms(80);
            while ((read_keys_raw() & BTN_UP_BIT) == 0U) {
                delay_ms(10);
            }
            buzz_set(0);
            keys = read_keys_raw();
            need_refresh = 1;
        } else if (key_fall & BTN_DOWN_BIT) {
            /* DOWN (SW5/PE1): 编码器计数清零 + 短鸣 */
            TIM4->CNT = 0;
            cnt = 0;
            last_act = "DN:0";
            uart_puts("[DOWN] Encoder zeroed\n");
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, keys, ekey, cnt, last_act, 0);
            buzz_beep_ms(50);
            need_refresh = 1;
        } else if (key_fall & BTN_LEFT_BIT) {
            /* LEFT (SW3/PE0): 三灯流水 + 短鸣 */
            last_act = "LT:LD";
            uart_puts("[LEFT] LED sequence + beep\n");
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, keys, ekey, cnt, last_act, 0);
            buzz_beep_ms(50);
            led_boot_sequence();
            led_alm(all_pass ? 0U : 1U);
            need_refresh = 1;
        } else if (key_fall & BTN_RIGHT_BIT) {
            /* RIGHT (SW6/PE6): 重新执行外设自检并刷新双屏与串口 + 短鸣 */
            last_act = "RT:OK";
            uart_puts("[RIGHT] Re-running peripheral self-test...\n");
            buzz_beep_ms(50);
            dis_mask = pwm_dis_init_and_check();
            adc1_selftest(&an);
            spi1_flash_selftest(&fl);
            i2c1_selftest_and_oled_init(&i2c);
            all_pass = evaluate_pass(hse_ok, dis_mask, &an, &fl, &i2c, &in);
            led_alm(all_pass ? 0U : 1U);
            print_report(hse_ok, dis_mask, &an, &fl, &i2c, &in, all_pass);
            need_refresh = 1;
            need_hw_refresh = 1;
        } else if (ekey_fall) {
            /* ENC_KEY (SW7/PD2): 编码器按键按下短鸣 */
            last_act = "EC:BZ";
            uart_puts("[ENC] Pressed\n");
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, keys, ekey, cnt, last_act, 0);
            buzz_beep_ms(50);
            need_refresh = 1;
        }

        if (need_refresh) {
            if (cnt != prev_cnt && !key_fall && !ekey_fall) {
                uart_puts("[EVT] UDLR=0x"); uart_put_hex(keys, 1);
                uart_puts(" ENC_KEY="); uart_put_u32(ekey);
                uart_puts(" ENC_CNT="); uart_put_i32((int32_t)cnt);
                uart_puts("\n");
            }
            oled_render_dashboard(hse_ok, dis_mask, &an, &fl, &i2c, all_pass, keys, ekey, cnt, last_act, need_hw_refresh);
            prev_keys = keys;
            prev_ekey = ekey;
            prev_cnt  = cnt;
            delay_ms(20);
        }
    }
}
