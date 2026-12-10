/*
 * oled_ssd1306.c
 * LAUNCHXL-F28379D (200 MHz) SSD1306 128x64 高速 I2C 驱动
 * 已修复 C28x 16-bit 字地址下 Port D (GPIO104/105) 的寄存器步进偏移 (* 2UL)
 */

#include "device.h"
#include "oled_ssd1306.h"

typedef struct {
    uint16_t scl_pin;
    uint16_t sda_pin;
} I2cPair;

static const I2cPair kPairs[] = {
    { 105U, 104U }, /* 80P Pin9 = GPIO105 (SCL), 80P Pin10 = GPIO104 (SDA) */
    { 104U, 105U }, /* 反接兼容 */
};

static uint32_t g_scl_set, g_scl_clr, g_scl_dir, g_scl_mask;
static uint32_t g_sda_set, g_sda_clr, g_sda_dat, g_sda_dir, g_sda_mask;
static uint16_t g_oled_addr_w = 0x7AU;
static uint16_t g_oled_found  = 0U;

static uint16_t g_fb[OLED_PAGES][OLED_W];

/* 200 MHz 下半周期延时 -> SCL ~500 kHz, 杜邦线稳定抗干扰 */
static inline void i2c_half_delay(void)
{
    SysCtl_delay(34U);
}

static void i2c_bind_pins(uint16_t scl_pin, uint16_t sda_pin)
{
    uint32_t scl_port = (uint32_t)(scl_pin >> 5);
    uint32_t sda_port = (uint32_t)(sda_pin >> 5);
    uint32_t scl_data = GPIODATA_BASE + scl_port * (GPIO_DATA_REGS_STEP * 2UL);
    uint32_t sda_data = GPIODATA_BASE + sda_port * (GPIO_DATA_REGS_STEP * 2UL);
    uint32_t scl_ctrl = GPIOCTRL_BASE + scl_port * (GPIO_CTRL_REGS_STEP * 2UL);
    uint32_t sda_ctrl = GPIOCTRL_BASE + sda_port * (GPIO_CTRL_REGS_STEP * 2UL);

    GPIO_setMasterCore(scl_pin, GPIO_CORE_CPU1);
    GPIO_setMasterCore(sda_pin, GPIO_CORE_CPU1);

    EALLOW;
    {
        uint16_t sb = scl_pin & 31U;
        uint16_t db = sda_pin & 31U;
        if (sb < 16U) {
            HWREG(scl_ctrl + GPIO_O_GPAGMUX1) &= ~(3UL << (sb * 2U));
            HWREG(scl_ctrl + GPIO_O_GPAMUX1)  &= ~(3UL << (sb * 2U));
        } else {
            HWREG(scl_ctrl + GPIO_O_GPAGMUX2) &= ~(3UL << ((sb - 16U) * 2U));
            HWREG(scl_ctrl + GPIO_O_GPAMUX2)  &= ~(3UL << ((sb - 16U) * 2U));
        }
        if (db < 16U) {
            HWREG(sda_ctrl + GPIO_O_GPAGMUX1) &= ~(3UL << (db * 2U));
            HWREG(sda_ctrl + GPIO_O_GPAMUX1)  &= ~(3UL << (db * 2U));
        } else {
            HWREG(sda_ctrl + GPIO_O_GPAGMUX2) &= ~(3UL << ((db - 16U) * 2U));
            HWREG(sda_ctrl + GPIO_O_GPAMUX2)  &= ~(3UL << ((db - 16U) * 2U));
        }
    }
    EDIS;

    GPIO_setPadConfig(scl_pin, GPIO_PIN_TYPE_PULLUP);
    GPIO_setPadConfig(sda_pin, GPIO_PIN_TYPE_PULLUP);
    GPIO_setQualificationMode(scl_pin, GPIO_QUAL_ASYNC);
    GPIO_setQualificationMode(sda_pin, GPIO_QUAL_ASYNC);

    g_scl_set  = scl_data + GPIO_O_GPASET;
    g_scl_clr  = scl_data + GPIO_O_GPACLEAR;
    g_scl_dir  = scl_ctrl + GPIO_O_GPADIR;
    g_scl_mask = 1UL << (scl_pin & 31U);

    g_sda_set  = sda_data + GPIO_O_GPASET;
    g_sda_clr  = sda_data + GPIO_O_GPACLEAR;
    g_sda_dat  = sda_data + GPIO_O_GPADAT;
    g_sda_dir  = sda_ctrl + GPIO_O_GPADIR;
    g_sda_mask = 1UL << (sda_pin & 31U);

    HWREG(g_scl_set) = g_scl_mask;
    HWREG(g_sda_set) = g_sda_mask;
    EALLOW;
    HWREG(g_scl_dir) |= g_scl_mask;
    HWREG(g_sda_dir) |= g_sda_mask;
    EDIS;
}

static inline void i2c_start(void)
{
    EALLOW;
    HWREG(g_sda_dir) |= g_sda_mask;
    EDIS;
    HWREG(g_sda_set) = g_sda_mask;
    HWREG(g_scl_set) = g_scl_mask;
    i2c_half_delay();
    HWREG(g_sda_clr) = g_sda_mask;
    i2c_half_delay();
    HWREG(g_scl_clr) = g_scl_mask;
}

static inline void i2c_stop(void)
{
    EALLOW;
    HWREG(g_sda_dir) |= g_sda_mask;
    EDIS;
    HWREG(g_sda_clr) = g_sda_mask;
    i2c_half_delay();
    HWREG(g_scl_set) = g_scl_mask;
    i2c_half_delay();
    HWREG(g_sda_set) = g_sda_mask;
    i2c_half_delay();
}

#define I2C_TX_BIT(m) do { \
    if (b & (m)) HWREG(g_sda_set) = g_sda_mask; else HWREG(g_sda_clr) = g_sda_mask; \
    i2c_half_delay(); \
    HWREG(g_scl_set) = g_scl_mask; \
    i2c_half_delay(); \
    HWREG(g_scl_clr) = g_scl_mask; \
} while (0)

static inline void i2c_write_byte(uint16_t b)
{
    I2C_TX_BIT(0x80U); I2C_TX_BIT(0x40U); I2C_TX_BIT(0x20U); I2C_TX_BIT(0x10U);
    I2C_TX_BIT(0x08U); I2C_TX_BIT(0x04U); I2C_TX_BIT(0x02U); I2C_TX_BIT(0x01U);
    EALLOW;
    HWREG(g_sda_dir) &= ~g_sda_mask;
    EDIS;
    i2c_half_delay();
    HWREG(g_scl_set) = g_scl_mask;
    i2c_half_delay();
    HWREG(g_scl_clr) = g_scl_mask;
    EALLOW;
    HWREG(g_sda_dir) |= g_sda_mask;
    EDIS;
}

static uint16_t i2c_probe_addr(uint16_t addr7)
{
    uint16_t b = (uint16_t)(addr7 << 1);
    uint16_t ack;
    i2c_start();
    I2C_TX_BIT(0x80U); I2C_TX_BIT(0x40U); I2C_TX_BIT(0x20U); I2C_TX_BIT(0x10U);
    I2C_TX_BIT(0x08U); I2C_TX_BIT(0x04U); I2C_TX_BIT(0x02U); I2C_TX_BIT(0x01U);
    EALLOW;
    HWREG(g_sda_dir) &= ~g_sda_mask;
    EDIS;
    SysCtl_delay(50U);
    HWREG(g_scl_set) = g_scl_mask;
    SysCtl_delay(50U);
    ack = ((HWREG(g_sda_dat) & g_sda_mask) == 0UL) ? 1U : 0U;
    HWREG(g_scl_clr) = g_scl_mask;
    EALLOW;
    HWREG(g_sda_dir) |= g_sda_mask;
    EDIS;
    i2c_stop();
    return ack;
}

static void oled_cmd(uint16_t c)
{
    i2c_start();
    i2c_write_byte(g_oled_addr_w);
    i2c_write_byte(0x00U);
    i2c_write_byte(c & 0xFFU);
    i2c_stop();
}

uint16_t oled_setup(void)
{
    static const uint16_t addrs[2] = { 0x3DU, 0x3CU }; /* 0x7A, 0x78 */
    static const uint16_t init_seq[] = {
        0xAEU, 0xD5U, 0xF0U, 0xA8U, 0x3FU, 0xD3U, 0x00U, 0x40U,
        0x8DU, 0x14U, 0x20U, 0x00U, 0xA1U, 0xC8U, 0xDAU, 0x12U,
        0x81U, 0xCFU, 0xD9U, 0xF1U, 0xDBU, 0x40U, 0xA4U, 0xA6U,
        0x2EU, 0xAFU
    };
    uint16_t i, a;

    g_oled_found = 0U;
    for (i = 0U; i < 2U && !g_oled_found; i++)
    {
        uint16_t idle_high;
        i2c_bind_pins(kPairs[i].scl_pin, kPairs[i].sda_pin);
        EALLOW;
        HWREG(g_sda_dir) &= ~g_sda_mask;
        EDIS;
        SysCtl_delay(400U);
        idle_high = ((HWREG(g_sda_dat) & g_sda_mask) != 0UL) ? 1U : 0U;
        EALLOW;
        HWREG(g_sda_dir) |= g_sda_mask;
        EDIS;
        if (!idle_high) continue;

        for (a = 0U; a < 2U; a++)
        {
            if (i2c_probe_addr(addrs[a]))
            {
                g_oled_addr_w = (uint16_t)(addrs[a] << 1);
                g_oled_found  = 1U;
                break;
            }
        }
    }

    if (!g_oled_found)
    {
        i2c_bind_pins(kPairs[0].scl_pin, kPairs[0].sda_pin);
        g_oled_addr_w = 0x7AU;
    }

    DEVICE_DELAY_US(30000U);
    for (i = 0U; i < (sizeof(init_seq) / sizeof(init_seq[0])); i++)
    {
        oled_cmd(init_seq[i]);
    }
    oled_clear();
    oled_flush();
    return g_oled_found;
}

uint16_t oled_is_found(void)  { return g_oled_found; }
uint16_t oled_get_addr_w(void) { return g_oled_addr_w; }

/* 5x7 ASCII 字库 (0x20..0x7F) */
static const uint16_t font5x7[96][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x08,0x2A,0x1C,0x2A,0x08},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},{0x41,0x22,0x14,0x08,0x00},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x7F,0x20,0x18,0x20,0x7F},
    {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x00,0x7F,0x41,0x41},
    {0x02,0x04,0x08,0x10,0x20},{0x41,0x41,0x7F,0x00,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x08,0x14,0x54,0x54,0x3C},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x00,0x7F,0x10,0x28,0x44},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x08,0x2A,0x1C,0x08},{0x00,0x00,0x00,0x00,0x00},
};

void oled_clear(void)
{
    int p, x;
    for (p = 0; p < OLED_PAGES; p++)
        for (x = 0; x < OLED_W; x++)
            g_fb[p][x] = 0U;
}

void oled_pset(int x, int y, int on)
{
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
    if (on) g_fb[y >> 3][x] |=  (uint16_t)(1U << (y & 7));
    else    g_fb[y >> 3][x] &= (uint16_t)(~(1U << (y & 7)) & 0xFFU);
}

void oled_hline(int x0, int x1, int y, int on)
{
    int x;
    for (x = x0; x <= x1; x++) oled_pset(x, y, on);
}

void oled_vline(int x, int y0, int y1, int on)
{
    int y;
    for (y = y0; y <= y1; y++) oled_pset(x, y, on);
}

void oled_rect(int x0, int y0, int x1, int y1)
{
    oled_hline(x0, x1, y0, 1);
    oled_hline(x0, x1, y1, 1);
    oled_vline(x0, y0, y1, 1);
    oled_vline(x1, y0, y1, 1);
}

void oled_fill(int x0, int y0, int x1, int y1, int on)
{
    int y;
    for (y = y0; y <= y1; y++) oled_hline(x0, x1, y, on);
}

void oled_char(int x, int y, char c, int inv)
{
    int col, row;
    uint16_t idx = (c >= 32 && c <= 127) ? (uint16_t)(c - 32) : 0U;
    for (col = 0; col < 5; col++)
    {
        uint16_t bits = font5x7[idx][col];
        for (row = 0; row < 7; row++)
        {
            int on = ((bits >> row) & 1U) ? 1 : 0;
            oled_pset(x + col, y + row, inv ? !on : on);
        }
    }
    if (inv)
    {
        for (row = 0; row < 7; row++) oled_pset(x + 5, y + row, 1);
    }
}

void oled_str(int x, int y, const char *s, int inv)
{
    while (*s)
    {
        oled_char(x, y, *s++, inv);
        x += 6;
    }
}

void oled_str2x(int x, int y, const char *s)
{
    while (*s)
    {
        int col, row;
        uint16_t idx = (*s >= 32 && *s <= 127) ? (uint16_t)(*s - 32) : 0U;
        for (col = 0; col < 5; col++)
        {
            uint16_t bits = font5x7[idx][col];
            for (row = 0; row < 7; row++)
            {
                if ((bits >> row) & 1U)
                {
                    oled_pset(x + col * 2,     y + row * 2,     1);
                    oled_pset(x + col * 2 + 1, y + row * 2,     1);
                    oled_pset(x + col * 2,     y + row * 2 + 1, 1);
                    oled_pset(x + col * 2 + 1, y + row * 2 + 1, 1);
                }
            }
        }
        s++;
        x += 12;
    }
}

void oled_flush(void)
{
    int p, x;
    i2c_start();
    i2c_write_byte(g_oled_addr_w);
    i2c_write_byte(0x00U);
    i2c_write_byte(0x21U); i2c_write_byte(0U); i2c_write_byte(127U);
    i2c_write_byte(0x22U); i2c_write_byte(0U); i2c_write_byte(7U);
    i2c_stop();

    i2c_start();
    i2c_write_byte(g_oled_addr_w);
    i2c_write_byte(0x40U);
    for (p = 0; p < OLED_PAGES; p++)
    {
        for (x = 0; x < OLED_W; x++)
        {
            i2c_write_byte(g_fb[p][x]);
        }
    }
    i2c_stop();
}
