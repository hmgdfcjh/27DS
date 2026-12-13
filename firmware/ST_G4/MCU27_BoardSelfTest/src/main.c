#include <stddef.h>
#include <stdint.h>
#include "stm32g474_regs.h"

void *memset(void *dst, int c, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    while (n--) {
        *p++ = (uint8_t)c;
    }
    return dst;
}

/* ============================================================================
 * MCU-27 (27电赛 STM32G474VET6 主控核心板 V1.0) 首板外设自检固件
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

/* ---------- 板载 LED（低电平点亮）与蜂鸣器 ---------- */
static inline void led_run(uint32_t on) { GPIOE->BSRR = on ? (1UL << (5 + 16)) : (1UL << 5); }
static inline void led_alm(uint32_t on) { GPIOE->BSRR = on ? (1UL << (4 + 16)) : (1UL << 4); }
static inline void led_com(uint32_t on) { GPIOE->BSRR = on ? (1UL << (3 + 16)) : (1UL << 3); }
static inline void buzz_set(uint32_t on) { GPIOE->BSRR = on ? (1UL << 7) : (1UL << (7 + 16)); }

/* ---------- LPUART1（无线 DAPLink COM4：PB10 RX / PB11 TX，HSI16 115200 8N1） ---------- */
static void lpuart1_init(void) {
    /* 时钟源选 HSI16 (16 MHz)，独立于 HSE/PLL，保证任何时钟故障都能输出诊断 */
    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 10)) | (2UL << 10);
    RCC->APB1ENR2 |= (1UL << 0); /* LPUART1EN */

    gpio_set_af(GPIOB, 10, 8);
    gpio_set_af(GPIOB, 11, 8);
    gpio_set_otype(GPIOB, 10, 0);
    gpio_set_otype(GPIOB, 11, 0);
    gpio_set_speed(GPIOB, 10, 2);
    gpio_set_speed(GPIOB, 11, 2);
    gpio_set_pupd(GPIOB, 10, 1); /* Pull-up */
    gpio_set_pupd(GPIOB, 11, 1);
    gpio_set_mode(GPIOB, 10, 2); /* AF */
    gpio_set_mode(GPIOB, 11, 2); /* AF */

    LPUART1->CR1 = 0;
    LPUART1->CR2 = 0;
    LPUART1->CR3 = 0;
    LPUART1->PRESC = 0;
    /* BRR = 256 * 16,000,000 / 115200 = 35555.56 -> 35556 */
    LPUART1->BRR = 35556UL;
    LPUART1->CR1 = (1UL << 3) | (1UL << 2) | (1UL << 0); /* TE | RE | UE */
}

static void uart_putc(char c) {
    while ((LPUART1->ISR & (1UL << 7)) == 0U) {
        /* wait TXE */
    }
    LPUART1->TDR = (uint8_t)c;
}

static void uart_puts(const char *s) {
    led_com(1);
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
    while ((LPUART1->ISR & (1UL << 6)) == 0U) {
        /* wait TC */
    }
    led_com(0);
}

static void uart_put_u32(uint32_t v) {
    char buf[12];
    int i = 0;
    if (v == 0U) {
        uart_putc('0');
        return;
    }
    while (v > 0U && i < 11) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0) {
        uart_putc(buf[--i]);
    }
}

static void uart_put_i32(int32_t v) {
    if (v < 0) {
        uart_putc('-');
        uart_put_u32((uint32_t)(-v));
    } else {
        uart_put_u32((uint32_t)v);
    }
}

static void uart_put_hex(uint32_t v, int digits) {
    static const char hex[] = "0123456789ABCDEF";
    for (int i = digits - 1; i >= 0; i--) {
        uart_putc(hex[(v >> (i * 4)) & 0xFUL]);
    }
}

static int uart_getc_nonblock(void) {
    if (LPUART1->ISR & (1UL << 3)) {
        LPUART1->ICR = (1UL << 3); /* clear ORE */
    }
    if (LPUART1->ISR & (1UL << 5)) {
        return (int)(LPUART1->RDR & 0xFFU);
    }
    return -1;
}

/* ---------- 时钟配置：尝试 24 MHz HSE Bypass → 170 MHz PLL ---------- */
static int clock_init_hse_170m(void) {
    /* 记录并清除上电复位标志 */
    g_rcc_csr_boot = RCC->CSR;
    RCC->CSR |= (1UL << 23); /* RMVF */

    /* 先切回 HSI16，避免从 ROM/热跳转时 SW=PLL 导致无法关闭 PLL */
    RCC->CR |= (1UL << 8); /* HSION = 1 */
    while ((RCC->CR & (1UL << 10)) == 0U) {} /* HSIRDY */
    RCC->CFGR = (RCC->CFGR & ~0x3UL) | 0x1UL; /* SW = HSI16 */
    while (((RCC->CFGR >> 2) & 0x3UL) != 0x1UL) {}
    RCC->CFGR &= ~(0xFUL << 4); /* HPRE = /1 */

    /* 开启 HSE Bypass (PF0 接 X1 24MHz 有源晶振，PF1 保留给 ADC2_N) */
    RCC->CR &= ~(1UL << 16); /* ensure HSEON=0 before changing HSEBYP */
    busy_delay_cycles(1000);
    RCC->CR |= (1UL << 18);  /* HSEBYP = 1 */
    RCC->CR |= (1UL << 16);  /* HSEON = 1 */

    uint32_t timeout = 400000UL;
    while (((RCC->CR & (1UL << 17)) == 0U) && timeout > 0U) {
        timeout--;
    }
    if ((RCC->CR & (1UL << 17)) == 0U) {
        /* HSE 未起振，安全退回 HSI 16 MHz */
        RCC->CR &= ~((1UL << 16) | (1UL << 18));
        g_sysclk_hz = 16000000UL;
        return 0;
    }

    /* Range 1 Boost Mode (R1MODE = 0, 支持 170 MHz) */
    PWR->CR1 = (PWR->CR1 & ~(3UL << 9)) | (1UL << 9); /* VOS = Range 1 */
    while (PWR->SR2 & (1UL << 10)) {} /* wait VOSF=0 */
    PWR->CR5 &= ~(1UL << 8); /* R1MODE = 0 (Boost) */

    /* Flash 4 Wait States + Prefetch + ICache + DCache */
    FLASH->ACR = (FLASH->ACR & ~0xFUL) | 4UL | (1UL << 8) | (1UL << 9) | (1UL << 10);
    while ((FLASH->ACR & 0xFUL) != 4UL) {}

    /* PLL: 24 MHz / M(6) * N(85) / R(2) = 170 MHz */
    RCC->CR &= ~(1UL << 24);
    while (RCC->CR & (1UL << 25)) {}

    RCC->PLLCFGR = (3UL << 0)   /* PLLSRC = HSE */
                 | (5UL << 4)   /* PLLM = 6 (reg=5) -> 4 MHz */
                 | (85UL << 8)  /* PLLN = 85 -> 340 MHz VCO */
                 | (1UL << 20)  /* PLLQEN */
                 | (0UL << 21)  /* PLLQ = 2 */
                 | (1UL << 24)  /* PLLREN */
                 | (0UL << 25); /* PLLR = 2 -> 170 MHz */

    RCC->CR |= (1UL << 24); /* PLLON */
    timeout = 400000UL;
    while (((RCC->CR & (1UL << 25)) == 0U) && timeout > 0U) {
        timeout--;
    }
    if ((RCC->CR & (1UL << 25)) == 0U) {
        g_sysclk_hz = 16000000UL;
        return 0;
    }

    /* RM0440 §6.1.5: 切至 >80MHz 前先 HPRE=/2，稳定后再切 HPRE=/1 */
    RCC->CFGR = (RCC->CFGR & ~(0xFUL << 4)) | (0x8UL << 4);
    RCC->CFGR = (RCC->CFGR & ~0x3UL) | 0x3UL; /* SW = PLL */
    while (((RCC->CFGR >> 2) & 0x3UL) != 0x3UL) {}
    busy_delay_cycles(500);
    RCC->CFGR &= ~(0xFUL << 4); /* HPRE = /1 -> 170 MHz */

    g_sysclk_hz = 170000000UL;
    return 1;
}

/* ---------- 10 路 PWM_DIS 安全高电平初始化与回读 ---------- */
typedef struct {
    GPIO_TypeDef *port;
    uint8_t pin;
    const char *name;
} PinDef;

static const PinDef kPwmDisPins[10] = {
    { GPIOD,  3, "PWM1_DIS(PD3)"  },
    { GPIOD,  4, "PWM2_DIS(PD4)"  },
    { GPIOD,  5, "PWM3_DIS(PD5)"  },
    { GPIOD,  6, "PWM4_DIS(PD6)"  },
    { GPIOD,  7, "PWM5_DIS(PD7)"  },
    { GPIOD,  9, "PWM6_DIS(PD9)"  },
    { GPIOD, 15, "PWM7_DIS(PD15)" },
    { GPIOF,  2, "PWM8_DIS(PF2)"  },
    { GPIOF,  9, "PWM9_DIS(PF9)"  },
    { GPIOF, 10, "PWM10_DIS(PF10)"},
};

static uint32_t pwm_dis_init_and_check(void) {
    /* 先预置 ODR=1 再设推挽输出，保证绝不出现瞬态低电平使能 */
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
    ADC1->SQR1 = (ch & 0x1FUL) << 6; /* L=0 (1 conv), SQ1=ch */
    for (int i = 0; i < 16; i++) {
        ADC1->ISR = (1UL << 2) | (1UL << 3); /* clear EOC/EOS */
        ADC1->CR |= (1UL << 2); /* ADSTART */
        uint32_t to = 200000UL;
        while (((ADC1->ISR & (1UL << 2)) == 0U) && to > 0U) {
            to--;
        }
        sum += (ADC1->DR & 0xFFFUL);
    }
    return (sum + 8U) / 16U;
}

static void adc1_selftest(AnalogResult *r) {
    /* 严格保证外部 REF2030 3.0V 不与内部 VREFBUF 冲突 */
    VREFBUF->CSR = 0x2UL; /* ENVR=0, HIZ=1 */
    r->vrefbuf_csr = VREFBUF->CSR;

    RCC->AHB2ENR |= (1UL << 13); /* ADC12EN */
    busy_delay_cycles(200);

    /* 同步时钟 HCLK/4 (170MHz -> 42.5MHz <= 60MHz) + 开启 VREFINT & Temp */
    ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22) | (1UL << 23);

    /* 退出深度掉电并开启内部稳压器 */
    ADC1->CR = 0;
    ADC1->CR = (1UL << 28); /* ADVREGEN = 1 */
    delay_ms(2);

    /* 单端自校准 */
    ADC1->CR |= (1UL << 31); /* ADCAL */
    uint32_t to = 500000UL;
    while ((ADC1->CR & (1UL << 31)) && to > 0U) {
        to--;
    }
    if (to == 0U) {
        r->adc_ok = 0;
        return;
    }

    /* 长采样时间 640.5 cycles (CH16, CH17, CH18) */
    ADC1->SMPR2 = (7UL << 18) | (7UL << 21) | (7UL << 24);
    ADC1->CFGR = 0;
    ADC1->CFGR2 = 0;

    /* 使能 ADC1 */
    ADC1->ISR = (1UL << 0); /* clear ADRDY */
    ADC1->CR |= (1UL << 0); /* ADEN */
    to = 500000UL;
    while (((ADC1->ISR & (1UL << 0)) == 0U) && to > 0U) {
        to--;
    }
    if (to == 0U) {
        r->adc_ok = 0;
        return;
    }
    delay_ms(2); /* 等待温度传感器和 VREFINT 稳定 */

    /* 读 VREFINT (CH18) 与 温度传感器 (CH16) */
    (void)adc1_read_ch_avg16(18); /* 丢弃首次转换 */
    r->vrefint_raw = adc1_read_ch_avg16(18);
    r->ts_raw      = adc1_read_ch_avg16(16);

    /* 切到 VBAT/3 (CH17, Pin 6 VBAT 接 3V3) 读 3.3V 轨压后立即关闭 VBATSEL */
    ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22) | (1UL << 24);
    delay_ms(1);
    (void)adc1_read_ch_avg16(17);
    r->vbat_raw = adc1_read_ch_avg16(17);
    ADC12_COMMON->CCR = (3UL << 16) | (1UL << 22); /* 关闭 VBATSEL 和 VSENSESEL */

    r->vrefint_cal = *VREFINT_CAL_ADDR;
    r->ts_cal1     = *TS_CAL1_ADDR;
    r->ts_cal2     = *TS_CAL2_ADDR;

    if (r->vrefint_raw > 100U) {
        r->vref_plus_mv = (3000UL * r->vrefint_cal) / r->vrefint_raw;
        r->vdd_3v3_mv   = (3UL * r->vbat_raw * r->vref_plus_mv) / 4095UL;
        if (r->ts_cal2 > r->ts_cal1) {
            int32_t ts_at_3v = (int32_t)((r->ts_raw * r->vref_plus_mv) / 3000UL);
            r->temp_c_x10 = 300 + (1000 * (ts_at_3v - (int32_t)r->ts_cal1)) / (int32_t)(r->ts_cal2 - r->ts_cal1);
        } else {
            r->temp_c_x10 = 0;
        }
        r->adc_ok = 1;
    } else {
        r->adc_ok = 0;
    }
}

/* ---------- SPI1 + W25Q128JVSIQ (PA4 CS#, PA5 SCK, PB4 MISO, PB5 MOSI) ---------- */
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
    while ((SPI1->SR & (1UL << 1)) == 0U) {} /* TXE */
    SPI1_DR8 = tx;
    while ((SPI1->SR & (1UL << 0)) == 0U) {} /* RXNE */
    return SPI1_DR8;
}

static void spi1_flash_selftest(FlashResult *f) {
    RCC->APB2ENR |= (1UL << 12); /* SPI1EN */

    /* PA4 CS# 先置高再设推挽输出 */
    flash_cs(0);
    gpio_set_otype(GPIOA, 4, 0);
    gpio_set_speed(GPIOA, 4, 2);
    gpio_set_pupd(GPIOA, 4, 0);
    gpio_set_mode(GPIOA, 4, 1);

    /* PA5 SCK, PB4 MISO, PB5 MOSI -> AF5 */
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
    gpio_set_pupd(GPIOB, 4, 1); /* MISO 弱上拉防悬空 */
    gpio_set_pupd(GPIOB, 5, 0);
    gpio_set_mode(GPIOA, 5, 2);
    gpio_set_mode(GPIOB, 4, 2);
    gpio_set_mode(GPIOB, 5, 2);

    SPI1->CR1 = 0;
    /* SSM=1, SSI=1, BR=/64 (2.65MHz @170MHz), MSTR=1, Mode 0 */
    SPI1->CR1 = (1UL << 9) | (1UL << 8) | (5UL << 3) | (1UL << 2);
    /* FRXTH=1 (8-bit RXNE), DS=8-bit (0111) */
    SPI1->CR2 = (1UL << 12) | (7UL << 8);
    SPI1->CR1 |= (1UL << 6); /* SPE */

    delay_ms(1);

    /* Release power-down (0xAB) */
    flash_cs(1);
    (void)spi1_xfer(0xAB);
    flash_cs(0);
    delay_ms(1);

    /* Read JEDEC ID (0x9F) -> expect EF 40 18 */
    flash_cs(1);
    (void)spi1_xfer(0x9F);
    f->jedec[0] = spi1_xfer(0xFF);
    f->jedec[1] = spi1_xfer(0xFF);
    f->jedec[2] = spi1_xfer(0xFF);
    flash_cs(0);

    /* Read Status Register 1 (0x05) */
    flash_cs(1);
    (void)spi1_xfer(0x05);
    f->sr1 = spi1_xfer(0xFF);
    flash_cs(0);

    /* Read Unique ID (0x4B + 4 dummy + 8 bytes) */
    flash_cs(1);
    (void)spi1_xfer(0x4B);
    for (int i = 0; i < 4; i++) (void)spi1_xfer(0xFF);
    for (int i = 0; i < 8; i++) f->uid[i] = spi1_xfer(0xFF);
    flash_cs(0);

    f->ok = (f->jedec[0] == 0xEFU && f->jedec[1] == 0x40U && f->jedec[2] == 0x18U) ? 1U : 0U;
}

/* ---------- I2C1 上拉检测与总线扫描 (PA15 SCL / PB9 SDA, AF4) ---------- */
typedef struct {
    uint8_t idle_scl;
    uint8_t idle_sda;
    uint8_t found_count;
    uint8_t found_addrs[16];
} I2cResult;

static void i2c1_selftest(I2cResult *r) {
    /* 先设为输入浮空，核验外部 4.7kΩ 上拉 R16/R17 正常 */
    gpio_set_pupd(GPIOA, 15, 0);
    gpio_set_pupd(GPIOB,  9, 0);
    gpio_set_mode(GPIOA, 15, 0);
    gpio_set_mode(GPIOB,  9, 0);
    busy_delay_cycles(2000);
    r->idle_scl = (GPIOA->IDR & (1UL << 15)) ? 1U : 0U;
    r->idle_sda = (GPIOB->IDR & (1UL << 9))  ? 1U : 0U;
    r->found_count = 0;

    if (!r->idle_scl || !r->idle_sda) {
        return; /* 总线被拉低，不强行扫描 */
    }

    /* I2C1 时钟源选 HSI16 (16 MHz) */
    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 12)) | (2UL << 12);
    RCC->APB1ENR1 |= (1UL << 21); /* I2C1EN */

    gpio_set_af(GPIOA, 15, 4);
    gpio_set_af(GPIOB,  9, 4);
    gpio_set_otype(GPIOA, 15, 1); /* Open-Drain */
    gpio_set_otype(GPIOB,  9, 1);
    gpio_set_speed(GPIOA, 15, 1);
    gpio_set_speed(GPIOB,  9, 1);
    gpio_set_mode(GPIOA, 15, 2); /* AF */
    gpio_set_mode(GPIOB,  9, 2);

    I2C1->CR1 = 0;
    I2C1->TIMINGR = 0x00303D5BUL; /* 100 kHz @ 16 MHz HSI */
    I2C1->CR1 = (1UL << 0); /* PE */

    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        I2C1->ICR = 0x3F38UL;
        I2C1->CR2 = ((uint32_t)addr << 1) | (1UL << 25) | (1UL << 13); /* NBYTES=0, AUTOEND, START */
        uint32_t to = 50000UL;
        while (((I2C1->ISR & (1UL << 5)) == 0U) && to > 0U) { /* wait STOPF */
            to--;
        }
        if (to > 0U && ((I2C1->ISR & (1UL << 4)) == 0U) && ((I2C1->ISR & (1UL << 8)) == 0U)) {
            if (r->found_count < 16U) {
                r->found_addrs[r->found_count++] = addr;
            }
        }
        I2C1->ICR = 0x3F38UL;
    }
}

/* ---------- 按键 KEY1~4 与编码器 SW7 (TIM4) ---------- */
typedef struct {
    uint8_t key_idle_mask; /* bits 0..3: KEY1..KEY4 */
    uint8_t enc_a_idle;
    uint8_t enc_b_idle;
    uint8_t enc_key_idle;
} InputResult;

static uint8_t read_keys_raw(void) {
    uint8_t m = 0;
    if (GPIOE->IDR & (1UL << 0)) m |= (1U << 0); /* KEY1: PE0 */
    if (GPIOE->IDR & (1UL << 2)) m |= (1U << 1); /* KEY2: PE2 */
    if (GPIOE->IDR & (1UL << 1)) m |= (1U << 2); /* KEY3: PE1 */
    if (GPIOE->IDR & (1UL << 6)) m |= (1U << 3); /* KEY4: PE6 */
    return m;
}

static void inputs_and_encoder_init(InputResult *r) {
    /* KEY1~4 原理图无外部上拉，启用内部上拉 */
    const uint8_t kpins[4] = {0, 2, 1, 6};
    for (int i = 0; i < 4; i++) {
        gpio_set_mode(GPIOE, kpins[i], 0);
        gpio_set_pupd(GPIOE, kpins[i], 1);
    }
    /* ENC_A(PB6), ENC_B(PB7), ENC_KEY(PD2) 有外部 2.2kΩ 上拉 */
    gpio_set_mode(GPIOB, 6, 0); gpio_set_pupd(GPIOB, 6, 0);
    gpio_set_mode(GPIOB, 7, 0); gpio_set_pupd(GPIOB, 7, 0);
    gpio_set_mode(GPIOD, 2, 0); gpio_set_pupd(GPIOD, 2, 0);
    /* KEY1~4 并联 100nF 滤波电容 (C25~C28)，内部 40kΩ 上拉 tau≈4ms，等 30ms 充满再读 */
    delay_ms(30);

    r->key_idle_mask = read_keys_raw();
    r->enc_a_idle    = (GPIOB->IDR & (1UL << 6)) ? 1U : 0U;
    r->enc_b_idle    = (GPIOB->IDR & (1UL << 7)) ? 1U : 0U;
    r->enc_key_idle  = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;

    /* 启用 TIM4 编码器模式 ×4 (PB6/PB7 AF2) */
    RCC->APB1ENR1 |= (1UL << 2); /* TIM4EN */
    gpio_set_af(GPIOB, 6, 2);
    gpio_set_af(GPIOB, 7, 2);
    gpio_set_mode(GPIOB, 6, 2);
    gpio_set_mode(GPIOB, 7, 2);

    TIM4->CR1 = 0;
    TIM4->SMCR = 3UL; /* Encoder mode 3: count on both TI1 & TI2 */
    TIM4->CCMR1 = (6UL << 4) | (1UL << 0) | (6UL << 12) | (1UL << 8); /* IC1F=6, CC1S=01, IC2F=6, CC2S=01 */
    TIM4->CCER = 0;
    TIM4->ARR = 0xFFFFUL;
    TIM4->CNT = 0;
    TIM4->CR1 = 1UL; /* CEN */
}

/* ---------- 打印完整自检报告 ---------- */
static void print_report(int hse_ok, uint32_t dis_mask, const AnalogResult *an,
                         const FlashResult *fl, const I2cResult *i2c, const InputResult *in,
                         int all_pass) {
    const uint32_t *uid = (const uint32_t *)UID_BASE_ADDR;
    uart_puts("\n================ MCU-27-01 SELF-TEST REPORT ================\n");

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
    uart_puts("\n");

    uart_puts("[INPUT] KEY1..4_IDLE=0x"); uart_put_hex(in->key_idle_mask, 1);
    uart_puts(in->key_idle_mask == 0xFU ? "(ALL_HIGH_PASS)" : "(LOW_DETECTED)");
    uart_puts(" ENC_A="); uart_put_u32(in->enc_a_idle);
    uart_puts(" ENC_B="); uart_put_u32(in->enc_b_idle);
    uart_puts(" ENC_KEY="); uart_put_u32(in->enc_key_idle);
    uart_puts("\n");

    uart_puts("[SUM]   OVERALL="); uart_puts(all_pass ? "PASS" : "CHECK_WARN");
    uart_puts(" | CMD: r=reprint b=beep l=led_seq\n");
    uart_puts("============================================================\n");
}

static void led_boot_sequence(void) {
    led_run(0); led_alm(0); led_com(0);
    led_run(1); delay_ms(120); led_run(0);
    led_alm(1); delay_ms(120); led_alm(0);
    led_com(1); delay_ms(120); led_com(0);
}

int main(void) {
    /* 0. 清除可能残留的 NVIC 中断使能（兼容热跳转启动） */
    volatile uint32_t *nvic_icer = (volatile uint32_t *)0xE000E180UL;
    volatile uint32_t *nvic_icpr = (volatile uint32_t *)0xE000E280UL;
    for (int i = 0; i < 4; i++) {
        nvic_icer[i] = 0xFFFFFFFFUL;
        nvic_icpr[i] = 0xFFFFFFFFUL;
    }

    /* 1. 先使能 PWR / SYSCFG / GPIOA~G 时钟 */
    RCC->APB1ENR1 |= (1UL << 28); /* PWREN */
    RCC->APB2ENR  |= (1UL << 0);  /* SYSCFGEN */
    RCC->AHB2ENR  |= 0x7FUL;      /* GPIOA..GPIOG */
    busy_delay_cycles(200);

    /* 2. 安全第一：立刻关闭 USB-PD 死电池下拉，保持 VREFBUF 高阻，预置 10 路 DIS 高电平 */
    PWR->CR3 |= (1UL << 14);      /* UCPD_DBDIS = 1 (避免影响 PB4 Flash / PB6 编码器) */
    VREFBUF->CSR = 0x2UL;         /* ENVR=0, HIZ=1 (保护外部 REF2030 3.0V 基准) */
    uint32_t dis_mask = pwm_dis_init_and_check();

    /* 3. 初始化 LED (PE3/PE4/PE5 低电平点亮，默认灭) 与蜂鸣器 (PE7 默认关) */
    GPIOE->BSRR = (1UL << 3) | (1UL << 4) | (1UL << 5) | (1UL << (7 + 16));
    gpio_set_mode(GPIOE, 3, 1);
    gpio_set_mode(GPIOE, 4, 1);
    gpio_set_mode(GPIOE, 5, 1);
    gpio_set_mode(GPIOE, 7, 1);

    /* 4. 尝试切换 24 MHz HSE Bypass → 170 MHz PLL */
    int hse_ok = clock_init_hse_170m();

    /* 5. 初始化 1 ms SysTick */
    SysTick->LOAD = (g_sysclk_hz / 1000UL) - 1UL;
    SysTick->VAL  = 0;
    SysTick->CTRL = 0x7UL; /* CLKSOURCE=HCLK | TICKINT | ENABLE */

    /* 6. 初始化无线 DAPLink 伴随串口 LPUART1 (COM4, 115200 8N1) */
    lpuart1_init();
    led_boot_sequence();

    /* 7. 执行片内外设自检 */
    AnalogResult an = {0};
    FlashResult  fl = {0};
    I2cResult    i2c = {0};
    InputResult  in = {0};

    adc1_selftest(&an);
    spi1_flash_selftest(&fl);
    i2c1_selftest(&i2c);
    inputs_and_encoder_init(&in);

    /* 综合判定：HSE + 10路DIS + W25Q128 + I2C1上拉 + VREF+在2.90~3.10V + 3V3在3.10~3.50V */
    int vref_ok = (an.adc_ok && an.vref_plus_mv >= 2900U && an.vref_plus_mv <= 3100U);
    int vdd_ok  = (an.adc_ok && an.vdd_3v3_mv >= 3100U && an.vdd_3v3_mv <= 3500U);
    int all_pass = (hse_ok && dis_mask == 0x3FFU && fl.ok &&
                    i2c.idle_scl && i2c.idle_sda && vref_ok && vdd_ok &&
                    in.key_idle_mask == 0xFU && in.enc_key_idle);

    led_alm(all_pass ? 0U : 1U);
    print_report(hse_ok, dis_mask, &an, &fl, &i2c, &in, all_pass);

    /* 8. 运行态主循环：LED_RUN 2 Hz 心跳 + 串口命令 + 按键/编码器实时回报 */
    uint32_t last_blink = g_ms_ticks;
    uint32_t last_print = g_ms_ticks;
    uint32_t run_state = 0;
    uint8_t  prev_keys = read_keys_raw();
    uint8_t  prev_ekey = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;
    int16_t  prev_cnt  = (int16_t)TIM4->CNT;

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
            uart_puts("[CMD] Buzzer test (50ms)\n");
            buzz_set(1);
            delay_ms(50);
            buzz_set(0);
        } else if (ch == 'l' || ch == 'L') {
            uart_puts("[CMD] LED sequence test\n");
            led_boot_sequence();
            led_alm(all_pass ? 0U : 1U);
        }

        uint8_t keys = read_keys_raw();
        uint8_t ekey = (GPIOD->IDR & (1UL << 2)) ? 1U : 0U;
        int16_t cnt  = (int16_t)TIM4->CNT;

        if (keys != prev_keys || ekey != prev_ekey || cnt != prev_cnt) {
            uart_puts("[EVT] KEY=0x"); uart_put_hex(keys, 1);
            uart_puts(" ENC_KEY="); uart_put_u32(ekey);
            uart_puts(" ENC_CNT="); uart_put_i32((int32_t)cnt);
            uart_puts("\n");
            prev_keys = keys;
            prev_ekey = ekey;
            prev_cnt  = cnt;
            delay_ms(20);
        }
    }
}
