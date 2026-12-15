#ifndef OLED_H
#define OLED_H

#include <stdint.h>

#define OLED_OFFSET_SSD1306  0U
#define OLED_OFFSET_SH1106   2U

/* 初始化 128x64 OLED（Page Addressing 模式）
 * addr7:      7位 I2C 地址（0x3C=8位0x78，0x3D=8位0x7A）
 * col_offset: 列偏移（SSD1306 填 0；SH1106 132列显存填 2，消除左裁切与右侧2列乱像素）
 * 返回 1 表示初始化成功，0 表示 I2C 无应答 */
int oled_init(uint8_t addr7, uint8_t col_offset);

/* 清空本地显存 */
void oled_clear(void);

/* 在指定文本行 (row: 0..7) 和列 (col: 0..20, 每字符 6px 宽) 写入 ASCII 字符串 */
void oled_draw_str(uint8_t row, uint8_t col, const char *s);

/* 在指定文本行和列反白写入 ASCII 字符串（用于 PASS/WARN 高亮） */
void oled_draw_str_inv(uint8_t row, uint8_t col, const char *s);

/* 将本地 128x64 显存按指定列偏移整帧刷入 OLED */
int oled_flush(uint8_t addr7, uint8_t col_offset);

#endif /* OLED_H */
