#ifndef SSD1306_H
#define SSD1306_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

#define SSD1306_WIDTH             128U
#define SSD1306_HEIGHT             64U
#define SSD1306_I2C_ADDRESS_3C    (0x3CU << 1)
#define SSD1306_I2C_ADDRESS_3D    (0x3DU << 1)

HAL_StatusTypeDef SSD1306_Init(void);
HAL_StatusTypeDef SSD1306_Clear(void);
uint8_t SSD1306_GetAddress7Bit(void);
void SSD1306_BeginFrame(void);
void SSD1306_DrawLine(uint8_t row, const char *text, uint8_t inverse);
void SSD1306_DrawFaultReason(uint8_t row, uint8_t fault_code, uint8_t inverse);
HAL_StatusTypeDef SSD1306_Present(void);

#endif /* SSD1306_H */
