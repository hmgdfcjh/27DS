/*
 * oled_ssd1306.h
 * LAUNCHXL-F28379D SSD1306 128x64 I2C 驱动
 * 接线: 80P Pin9 = GPIO105 (SCL), 80P Pin10 = GPIO104 (SDA), 默认地址 0x7A (兼容 0x78 及反接)
 */

#ifndef OLED_SSD1306_H_
#define OLED_SSD1306_H_

#include <stdint.h>

#define OLED_W      128
#define OLED_H      64
#define OLED_PAGES  8

uint16_t oled_setup(void);
uint16_t oled_is_found(void);
uint16_t oled_get_addr_w(void);

void oled_clear(void);
void oled_pset(int x, int y, int on);
void oled_hline(int x0, int x1, int y, int on);
void oled_vline(int x, int y0, int y1, int on);
void oled_rect(int x0, int y0, int x1, int y1);
void oled_fill(int x0, int y0, int x1, int y1, int on);
void oled_char(int x, int y, char c, int inv);
void oled_str(int x, int y, const char *s, int inv);
void oled_str2x(int x, int y, const char *s);
void oled_flush(void);

#endif /* OLED_SSD1306_H_ */
