#include "oled.h"
#include "stm32g474_regs.h"

static uint8_t g_fb[8][128];
static uint8_t g_fb_shadow[2][8][128];
static uint8_t g_shadow_valid[2] = { 0U, 0U };

/* ---------- I2C1 GPIO / 9-脉冲总线解锁 / 100 kHz + DNF 硬件初始化 ---------- */
static void i2c1_delay_us(uint32_t us) {
    /* 170 MHz 下约 42 次循环 = 1 us（16 MHz 下略长但对 I2C 安全） */
    volatile uint32_t n = us * 42UL;
    while (n--) {
        __asm__ volatile ("nop");
    }
}

static void i2c1_gpio_set_od_out(GPIO_TypeDef *port, uint32_t pin) {
    port->OTYPER |= (1UL << pin);
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << (pin * 2UL))) | (1UL << (pin * 2UL));
    port->PUPDR   &= ~(3UL << (pin * 2UL));
    port->MODER   = (port->MODER & ~(3UL << (pin * 2UL))) | (1UL << (pin * 2UL));
}

static void i2c1_gpio_set_af4(GPIO_TypeDef *port, uint32_t pin) {
    uint32_t idx = pin >> 3;
    uint32_t shift = (pin & 7UL) * 4UL;
    port->AFR[idx] = (port->AFR[idx] & ~(0xFUL << shift)) | (4UL << shift);
    port->OTYPER  |= (1UL << pin);
    port->OSPEEDR  = (port->OSPEEDR & ~(3UL << (pin * 2UL))) | (1UL << (pin * 2UL));
    port->PUPDR   &= ~(3UL << (pin * 2UL));
    port->MODER    = (port->MODER & ~(3UL << (pin * 2UL))) | (2UL << (pin * 2UL));
}

static void i2c1_hw_enable(void) {
    /* 100 kHz Standard Mode @ 16 MHz HSI16 (PRESC=3, SCLDEL=4, SDADEL=2, SCLH=15, SCLL=19)
     * 配合 4.7 kΩ 上拉 + 双 OLED 线电容裕量充足，且开启模拟滤波 + 1-tick 数字毛刺滤波 (DNF=1) */
    I2C1->CR1 = 0;
    i2c1_delay_us(5);
    I2C1->TIMINGR = 0x30420F13UL;
    I2C1->CR1 = (1UL << 8) | (1UL << 0); /* DNF=1, ANFOFF=0, PE=1 */
}

void oled_i2c1_recover(void) {
    /* 1. 强制关闭 I2C1 外设（PE=0 清除所有卡死的 BUSY/状态机） */
    I2C1->CR1 = 0;
    i2c1_delay_us(5);

    /* 2. PA15 (SCL) / PB9 (SDA) 切为开漏输出，先释放高电平 */
    GPIOA->BSRR = (1UL << 15);
    GPIOB->BSRR = (1UL << 9);
    i2c1_gpio_set_od_out(GPIOA, 15);
    i2c1_gpio_set_od_out(GPIOB, 9);
    i2c1_delay_us(10);

    /* 3. 发送最多 9 个 SCL 恢复脉冲（约 50 kHz），迫使卡在半字节中的 OLED 释放 SDA */
    for (int i = 0; i < 9; i++) {
        if ((GPIOB->IDR & (1UL << 9)) != 0U && i > 0) {
            break;
        }
        GPIOA->BSRR = (1UL << (15 + 16)); /* SCL LOW */
        i2c1_delay_us(10);
        GPIOA->BSRR = (1UL << 15);        /* SCL HIGH */
        i2c1_delay_us(10);
    }

    /* 4. 发送标准 STOP 条件（SDA=0 -> SCL=1 -> SDA=1） */
    GPIOB->BSRR = (1UL << (9 + 16));      /* SDA LOW */
    i2c1_delay_us(10);
    GPIOA->BSRR = (1UL << 15);            /* SCL HIGH */
    i2c1_delay_us(10);
    GPIOB->BSRR = (1UL << 9);             /* SDA HIGH */
    i2c1_delay_us(10);

    /* 5. 切回 AF4 开漏并重新使能 I2C1 */
    i2c1_gpio_set_af4(GPIOA, 15);
    i2c1_gpio_set_af4(GPIOB, 9);
    i2c1_hw_enable();
}

void oled_i2c1_init(void) {
    RCC->CCIPR = (RCC->CCIPR & ~(3UL << 12)) | (2UL << 12); /* I2C1SEL = HSI16 */
    RCC->APB1ENR1 |= (1UL << 21);                           /* I2C1EN */
    oled_i2c1_recover();
}

void oled_invalidate_slot(uint8_t slot) {
    if (slot < 2U) {
        g_shadow_valid[slot] = 0U;
    }
}

/* 精简 5x7 ASCII 字库 (0x20 ' ' .. 0x7E '~') */
static const uint8_t kFont5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* ''' */
    {0x00,0x1C,0x22,0x41,0x00}, /* '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* '\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* '_' */
    {0x00,0x01,0x02,0x04,0x00}, /* '`' */
    {0x20,0x54,0x54,0x54,0x78}, /* 'a' */
    {0x7F,0x48,0x44,0x44,0x38}, /* 'b' */
    {0x38,0x44,0x44,0x44,0x20}, /* 'c' */
    {0x38,0x44,0x44,0x48,0x7F}, /* 'd' */
    {0x38,0x54,0x54,0x54,0x18}, /* 'e' */
    {0x08,0x7E,0x09,0x01,0x02}, /* 'f' */
    {0x0C,0x52,0x52,0x52,0x3E}, /* 'g' */
    {0x7F,0x08,0x04,0x04,0x78}, /* 'h' */
    {0x00,0x44,0x7D,0x40,0x00}, /* 'i' */
    {0x20,0x40,0x44,0x3D,0x00}, /* 'j' */
    {0x7F,0x10,0x28,0x44,0x00}, /* 'k' */
    {0x00,0x41,0x7F,0x40,0x00}, /* 'l' */
    {0x7C,0x04,0x18,0x04,0x78}, /* 'm' */
    {0x7C,0x08,0x04,0x04,0x78}, /* 'n' */
    {0x38,0x44,0x44,0x44,0x38}, /* 'o' */
    {0x7C,0x14,0x14,0x14,0x08}, /* 'p' */
    {0x08,0x14,0x14,0x18,0x7C}, /* 'q' */
    {0x7C,0x08,0x04,0x04,0x08}, /* 'r' */
    {0x48,0x54,0x54,0x54,0x20}, /* 's' */
    {0x04,0x3F,0x44,0x40,0x20}, /* 't' */
    {0x3C,0x40,0x40,0x20,0x7C}, /* 'u' */
    {0x1C,0x20,0x40,0x20,0x1C}, /* 'v' */
    {0x3C,0x40,0x30,0x40,0x3C}, /* 'w' */
    {0x44,0x28,0x10,0x28,0x44}, /* 'x' */
    {0x0C,0x50,0x50,0x50,0x3C}, /* 'y' */
    {0x44,0x64,0x54,0x4C,0x44}, /* 'z' */
    {0x00,0x08,0x36,0x41,0x00}, /* '{' */
    {0x00,0x00,0x7F,0x00,0x00}, /* '|' */
    {0x00,0x41,0x36,0x08,0x00}, /* '}' */
    {0x10,0x08,0x08,0x10,0x08}, /* '~' */
};

static int i2c1_write_buf(uint8_t addr7, uint8_t prefix, const uint8_t *data, uint16_t len) {
    uint32_t total = (uint32_t)len + 1U;
    if (total > 255U) {
        return 0;
    }

    /* 100 kHz 下每字节约 90 us；25000 循环 @170 MHz 约 0.8 ms，足够等待又不阻塞主循环 */
    uint32_t to = 25000UL;
    while ((I2C1->ISR & (1UL << 15)) && to > 0U) { /* BUSY */
        to--;
    }
    if (to == 0U) {
        oled_i2c1_recover();
        return 0;
    }

    I2C1->ICR = 0x3F38UL;
    I2C1->CR2 = ((uint32_t)addr7 << 1)
              | (total << 16)
              | (1UL << 25) /* AUTOEND */
              | (1UL << 13); /* START */

    for (uint32_t i = 0; i < total; i++) {
        to = 25000UL;
        while (((I2C1->ISR & (1UL << 1)) == 0U) && to > 0U) { /* TXIS */
            if (I2C1->ISR & ((1UL << 4) | (1UL << 8) | (1UL << 9))) { /* NACK/BERR/ARLO */
                oled_i2c1_recover();
                return 0;
            }
            to--;
        }
        if (to == 0U) {
            oled_i2c1_recover();
            return 0;
        }
        I2C1->TXDR = (i == 0U) ? prefix : data[i - 1U];
    }

    to = 25000UL;
    while (((I2C1->ISR & (1UL << 5)) == 0U) && to > 0U) { /* STOPF */
        if (I2C1->ISR & ((1UL << 4) | (1UL << 8) | (1UL << 9))) {
            oled_i2c1_recover();
            return 0;
        }
        to--;
    }
    if (to == 0U || (I2C1->ISR & (1UL << 4)) != 0U) {
        oled_i2c1_recover();
        return 0;
    }
    I2C1->ICR = 0x3F38UL;
    return 1;
}

int oled_init(uint8_t addr7, uint8_t col_offset) {
    static const uint8_t kInitSsd1306[] = {
        0xAE,       /* Display OFF */
        0xD5, 0x80, /* Display Clock Divide Ratio / Osc Freq */
        0xA8, 0x3F, /* Multiplex Ratio = 64 */
        0xD3, 0x00, /* Display Offset = 0 */
        0x40,       /* Start Line = 0 */
        0x8D, 0x14, /* Charge Pump ON (SSD1306) */
        0x20, 0x02, /* Page Addressing Mode */
        0xA1,       /* Segment Re-map */
        0xC8,       /* COM Output Scan Direction */
        0xDA, 0x12, /* COM Pins Hardware Config */
        0x81, 0xCF, /* Contrast */
        0xD9, 0xF1, /* Pre-charge Period */
        0xDB, 0x40, /* VCOMH Deselect Level */
        0xA4,       /* Entire Display Resume */
        0xA6,       /* Normal Display */
        0xAF        /* Display ON */
    };

    static const uint8_t kInitSh1106[] = {
        0xAE,       /* Display OFF */
        0xD5, 0x80, /* Clock Divide Ratio / Osc Freq */
        0xA8, 0x3F, /* Multiplex Ratio = 64 */
        0xD3, 0x00, /* Display Offset = 0 */
        0x40,       /* Start Line = 0 */
        0xAD, 0x8B, /* SH1106 Internal DC-DC ON */
        0x32,       /* SH1106 Pump Voltage 8.0V */
        0xA1,       /* Segment Re-map */
        0xC8,       /* COM Output Scan Direction */
        0xDA, 0x12, /* COM Pins Hardware Config */
        0x81, 0xCF, /* Contrast */
        0xD9, 0xF1, /* Pre-charge Period */
        0xDB, 0x40, /* VCOMH Deselect Level */
        0xA4,       /* Entire Display Resume */
        0xA6,       /* Normal Display */
        0xAF        /* Display ON */
    };

    if (col_offset == OLED_OFFSET_SH1106) {
        if (!i2c1_write_buf(addr7, 0x00, kInitSh1106, (uint16_t)sizeof(kInitSh1106))) {
            return 0;
        }
        /* SH1106 片内有 132 列 RAM (0..131)，先整片清 0 彻底清除边缘未用列残留随机像素 */
        uint8_t zeros[132];
        for (int i = 0; i < 132; i++) zeros[i] = 0x00;
        for (uint8_t p = 0; p < 8U; p++) {
            uint8_t cmds[3] = { (uint8_t)(0xB0U | p), 0x00U, 0x10U };
            if (!i2c1_write_buf(addr7, 0x00, cmds, 3U)) return 0;
            if (!i2c1_write_buf(addr7, 0x40, zeros, 132U)) return 0;
        }
    } else {
        if (!i2c1_write_buf(addr7, 0x00, kInitSsd1306, (uint16_t)sizeof(kInitSsd1306))) {
            return 0;
        }
    }

    oled_clear();
    return oled_flush(addr7, col_offset);
}

void oled_clear(void) {
    for (int p = 0; p < 8; p++) {
        for (int x = 0; x < 128; x++) {
            g_fb[p][x] = 0x00;
        }
    }
}

void oled_set_pixel(int x, int y, uint8_t on) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) {
        return;
    }
    uint8_t bit = (uint8_t)(1U << (y & 7));
    if (on) {
        g_fb[y >> 3][x] |= bit;
    } else {
        g_fb[y >> 3][x] &= (uint8_t)(~bit);
    }
}

void oled_draw_hline(int x, int y, int w) {
    for (int i = 0; i < w; i++) {
        oled_set_pixel(x + i, y, 1U);
    }
}

void oled_fill_rect(int x, int y, int w, int h, uint8_t on) {
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            oled_set_pixel(x + dx, y + dy, on);
        }
    }
}

static int glyph_advance_px(char c, uint8_t scale) {
    if (scale <= 1U) {
        return 6;
    }
    if (c == '.') {
        return (int)(2U * scale + scale); /* 紧密小数点，视觉更精致 */
    }
    if (c == ' ') {
        return (int)(2U * scale);
    }
    return (int)(5U * scale + scale); /* 5*scale 字宽 + scale 间距 */
}

int oled_measure_scaled(const char *s, uint8_t scale) {
    int w = 0;
    while (*s) {
        w += glyph_advance_px(*s++, scale);
    }
    if (w > 0) {
        w -= (scale <= 1U) ? 1 : (int)scale; /* 去掉末尾字符右侧空隙 */
    }
    return w;
}

void oled_draw_scaled_px(int x, int y, const char *s, uint8_t scale, uint8_t invert) {
    if (scale == 0U) scale = 1U;
    int cx = x;
    while (*s) {
        char c = *s++;
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
        int adv = glyph_advance_px(c, scale);
        if (c == ' ') {
            if (invert) {
                oled_fill_rect(cx, y, adv, (int)(7U * scale), 1U);
            }
            cx += adv;
            continue;
        }
        const uint8_t *glyph = kFont5x7[(uint8_t)(c - 0x20)];
        int col_start = (c == '.' && scale > 1U) ? 1 : 0;
        int col_end   = (c == '.' && scale > 1U) ? 3 : 5;
        for (int col = col_start; col < col_end; col++) {
            uint8_t bits = glyph[col];
            int gx = cx + (col - col_start) * (int)scale;
            for (int row = 0; row < 7; row++) {
                uint8_t on = ((bits >> row) & 1U) ? (uint8_t)(!invert) : invert;
                int gy = y + row * (int)scale;
                for (int sy = 0; sy < (int)scale; sy++) {
                    for (int sx = 0; sx < (int)scale; sx++) {
                        if (on || invert) {
                            oled_set_pixel(gx + sx, gy + sy, on);
                        }
                    }
                }
            }
        }
        cx += adv;
    }
}

void oled_draw_pill(int x, int y, int w, const char *s) {
    const int h = 9;
    oled_fill_rect(x, y, w, h, 1U);
    /* 切掉 4 个角像素形成精致圆角胶囊 */
    oled_set_pixel(x,         y,         0U);
    oled_set_pixel(x + w - 1, y,         0U);
    oled_set_pixel(x,         y + h - 1, 0U);
    oled_set_pixel(x + w - 1, y + h - 1, 0U);

    int tw = oled_measure_scaled(s, 1U);
    int tx = x + (w - tw) / 2;
    oled_draw_scaled_px(tx, y + 1, s, 1U, 1U);
}

static void oled_draw_str_impl(uint8_t row, uint8_t col, const char *s, uint8_t invert) {
    if (row >= 8U) {
        return;
    }
    uint16_t x = (uint16_t)col * 6U + 1U; /* 1px 边距 */
    uint8_t mask = invert ? 0xFFU : 0x00U;
    while (*s && (x + 6U) <= 128U) {
        char c = *s++;
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
        const uint8_t *glyph = kFont5x7[(uint8_t)(c - 0x20)];
        for (int i = 0; i < 5; i++) {
            g_fb[row][x++] = (uint8_t)(glyph[i] ^ mask);
        }
        g_fb[row][x++] = mask;
    }
}

void oled_draw_str(uint8_t row, uint8_t col, const char *s) {
    oled_draw_str_impl(row, col, s, 0U);
}

void oled_draw_str_inv(uint8_t row, uint8_t col, const char *s) {
    oled_draw_str_impl(row, col, s, 1U);
}

int oled_flush(uint8_t addr7, uint8_t col_offset) {
    uint8_t col_lo = (uint8_t)(0x00U | (col_offset & 0x0FU));
    uint8_t col_hi = (uint8_t)(0x10U | ((col_offset >> 4) & 0x0FU));
    for (uint8_t p = 0; p < 8U; p++) {
        uint8_t cmds[3] = { (uint8_t)(0xB0U | p), col_lo, col_hi };
        if (!i2c1_write_buf(addr7, 0x00, cmds, 3U)) {
            return 0;
        }
        if (!i2c1_write_buf(addr7, 0x40, g_fb[p], 128U)) {
            return 0;
        }
    }
    return 1;
}

int oled_flush_slot(uint8_t slot, uint8_t addr7, uint8_t col_offset, uint8_t force_full) {
    if (slot >= 2U) {
        return oled_flush(addr7, col_offset);
    }
    uint8_t col_lo = (uint8_t)(0x00U | (col_offset & 0x0FU));
    uint8_t col_hi = (uint8_t)(0x10U | ((col_offset >> 4) & 0x0FU));
    uint8_t full = (force_full || !g_shadow_valid[slot]) ? 1U : 0U;

    for (uint8_t p = 0; p < 8U; p++) {
        if (!full) {
            uint8_t diff = 0U;
            for (int x = 0; x < 128; x++) {
                if (g_fb[p][x] != g_fb_shadow[slot][p][x]) {
                    diff = 1U;
                    break;
                }
            }
            if (!diff) {
                continue;
            }
        }
        uint8_t cmds[3] = { (uint8_t)(0xB0U | p), col_lo, col_hi };
        if (!i2c1_write_buf(addr7, 0x00, cmds, 3U)) {
            g_shadow_valid[slot] = 0U;
            return 0;
        }
        if (!i2c1_write_buf(addr7, 0x40, g_fb[p], 128U)) {
            g_shadow_valid[slot] = 0U;
            return 0;
        }
        for (int x = 0; x < 128; x++) {
            g_fb_shadow[slot][p][x] = g_fb[p][x];
        }
    }
    g_shadow_valid[slot] = 1U;
    return 1;
}
