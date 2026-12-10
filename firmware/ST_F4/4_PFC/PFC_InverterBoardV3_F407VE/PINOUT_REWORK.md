# STM32F407VET6 PFC 项目引脚清单

本清单以当前源码和 `single_invert.ioc` 为准。MCU 为 STM32F407VET6，LQFP100。固件已移除三相逆变功能，仅保留单相 PFC。

## PFC 整流 PWM（TIM8）

| 功能 | 定时器通道 | MCU GPIO |
|---|---|---|
| PFC A 桥臂高管 | TIM8_CH1 | PC6 |
| PFC A 桥臂低管 | TIM8_CH1N | PA7 |
| PFC B 桥臂高管 | TIM8_CH2 | PC7 |
| PFC B 桥臂低管 | TIM8_CH2N | PB0 |

原 TIM8_CH3/CH3N 与 TIM1 三相逆变 PWM 配置已经移除。

## LED

| 信号 | MCU GPIO | 模式 | 上电状态 |
|---|---|---|---|
| LED0 | PC0 | 推挽输出 | 低电平 |
| LED1 | PC1 | 推挽输出 | 低电平 |
| LED2 | PC2 | 推挽输出 | 低电平 |

目前只完成引脚定义和 GPIO 初始化，没有指定三盏 LED 的业务显示逻辑。

## 按键

四个按键均配置为内部上拉输入，按下接地、低电平有效，经过软件消抖后在松手时执行动作。

| 信号 | MCU GPIO | 功能 |
|---|---|---|
| KEY1 | PD1 | 启动 PFC PWM；已经启动时不重复执行，故障锁存时禁止启动 |
| KEY2 | PD0 | 无功能，只保留输入 |
| KEY3 | PD4 | 停止 PWM 后调用 `NVIC_SystemReset()` 软件复位 |
| KEY4 | PD7 | 停止 PWM并清除过流错误锁存，清除后仍需按 KEY1 重新启动 |

## OLED

| 信号 | MCU GPIO | 电气模式 |
|---|---|---|
| SDA | PB7 | I2C1_SDA、AF4、开漏复用、内部上拉 |
| SCL | PB8 | I2C1_SCL、AF4、开漏复用、内部上拉 |

OLED 已改用硬件 I2C1，速率 400 kHz；显示控制器驱动为 `ssd1306.c/.h`，默认 7 位地址为 `0x3C`。`main.c` 启动时会依次调用 `MX_I2C1_Init()` 和 `SSD1306_Init()`。建议 OLED 模块或 PCB 上配置外部 SDA/SCL 上拉电阻。

## PFC ADC1 采样

| 采样量 | MCU GPIO | ADC 通道 / DMA 扫描顺序 |
|---|---|---|
| 交流电流 Iac | PA6 | ADC1_IN6 / Rank 1 / DMA[0] |
| 直流输出电压 Vdc | PA5 | ADC1_IN5 / Rank 2 / DMA[1] |
| 交流输入电压 Vac | PA4 | ADC1_IN4 / Rank 3 / DMA[2] |
| 直流输出电流 Idc | PC4 | ADC1_IN14 / Rank 4 / DMA[3] |

PA6、PA4、PA5、PC4 均配置为模拟输入且无内部上拉下拉。原逆变 Uab/PA1、Ubc/PA4 采样已经删除，PA4 现在只用于 PFC 的 Vac 采样。

## 改造入口

- 板级 PWM、OLED、LED、按键宏：`Core/Inc/main.h`
- ADC 引脚、DMA 索引和换算参数：`Core/user/adc_convert.h`
- GPIO 初始化：`Core/Src/gpio.c`
- I2C1 初始化：`Core/Src/i2c.c`
- SSD1306 驱动：`Core/user/oled/ssd1306.c`
- ADC1 扫描顺序：`Core/Src/adc.c`
- 按键功能：`Core/user/control.c`
- CubeMX 引脚配置：`single_invert.ioc`
