#ifndef OLED_H
#define OLED_H

#include <stdint.h>

#define OLED_OFFSET_SSD1306  0U
#define OLED_OFFSET_SH1106   2U

/* I2C1 总线初始化（含 9 脉冲 SCL 死锁解锁 + STOP + 100 kHz 抗干扰滤波配置） */
void oled_i2c1_init(void);

/* 强制执行 I2C1 软复位与 9 脉冲总线解锁（用于异常自愈） */
void oled_i2c1_recover(void);

/* 初始化 128x64 OLED（Page Addressing 模式）
 * addr7:      7位 I2C 地址（0x3C=8位0x78，0x3D=8位0x7A）
 * col_offset: 列偏移（SSD1306 填 0；SH1106 132列显存填 2）
 * 返回 1 表示初始化成功，0 表示 I2C 无应答 */
int oled_init(uint8_t addr7, uint8_t col_offset);

/* 清空本地 128x64 显存 */
void oled_clear(void);

/* 像素级基础绘图 */
void oled_set_pixel(int x, int y, uint8_t on);
void oled_draw_hline(int x, int y, int w);
void oled_fill_rect(int x, int y, int w, int h, uint8_t on);

/* 兼容按行文本 API (row: 0..7, col: 0..20) */
void oled_draw_str(uint8_t row, uint8_t col, const char *s);
void oled_draw_str_inv(uint8_t row, uint8_t col, const char *s);

/* 像素级任意坐标文字与缩放数字（scale: 1=5x7, 2=10x14, 3=15x21） */
int  oled_measure_scaled(const char *s, uint8_t scale);
void oled_draw_scaled_px(int x, int y, const char *s, uint8_t scale, uint8_t invert);

/* 圆角反白胶囊标签（固定宽 w、高 9px，文字自动水平居中） */
void oled_draw_pill(int x, int y, int w, const char *s);

/* 整帧刷入 OLED（兼容旧接口） */
int oled_flush(uint8_t addr7, uint8_t col_offset);

/* 差分刷屏（slot: 0=左屏, 1=右屏；仅发送变化页，force_full=1 时强制整帧同步） */
int oled_flush_slot(uint8_t slot, uint8_t addr7, uint8_t col_offset, uint8_t force_full);

/* 使指定屏的差分缓存失效（重初始化后使用） */
void oled_invalidate_slot(uint8_t slot);

#endif /* OLED_H */
