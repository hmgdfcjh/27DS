#ifndef OLED_H
#define OLED_H

#include <stdint.h>

/* 初始化 SSD1306 / SH1106 128x64 OLED（Page Addressing 模式，兼容两种控制器）
 * addr7: 7位 I2C 地址（常见 0x3C 或 0x3D）
 * 返回 1 表示初始化成功，0 表示 I2C 无应答 */
int oled_init(uint8_t addr7);

/* 清空本地显存 */
void oled_clear(void);

/* 在指定文本行 (row: 0..7) 和列 (col: 0..20, 每字符 6px 宽) 写入 ASCII 字符串 */
void oled_draw_str(uint8_t row, uint8_t col, const char *s);

/* 在指定文本行和列反白写入 ASCII 字符串（用于 PASS/WARN 高亮） */
void oled_draw_str_inv(uint8_t row, uint8_t col, const char *s);

/* 将本地 128x64 显存整帧刷入 OLED */
int oled_flush(uint8_t addr7);

#endif /* OLED_H */
