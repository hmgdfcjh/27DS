# MCU27_BoardSelfTest（MCU-27 主控核心板首板外设自检固件）

针对 [MCU-27 主控核心板](../../../docs/boards/MCU-27_27电赛主控核心板/README.md)（`STM32G474VET6` V1.0）的零依赖裸机外设自检工程，用于新焊接单板的首板验收。

## 覆盖自检项

1. **安全初始化**：上电先置位 `PWR_CR3.UCPD_DBDIS = 1`、保持 `VREFBUF` 关闭高阻（`ENVR=0, HIZ=1` 保护外部 `REF2030` 3.0 V 基准）、预置 10 路 `PWM_DIS` 为高电平关断并回读确认无对地短路。
2. **时钟系统**：启动 `PF0` 接 `X1` 24 MHz 有源晶振（**HSE Bypass**）并锁相至 **170 MHz**（Range 1 Boost，4 WS）；若 HSE 起振异常自动退回 16 MHz HSI 保证串口仍可输出故障报告。
3. **无线 DAPLink 串口**：`LPUART1`（`PB10 RX / PB11 TX`，`HSI16` 时钟源，115200 8N1）周期输出自检报告，支持交互命令 `r`（重打报告）、`b`（50 ms 蜂鸣器测试）、`l`（LED 流水灯测试）。
4. **模拟基准与供电轨**：`ADC1` 读取内部 `VREFINT`（CH18）反算外部 `REF2030` 提供的 `VREF+` 电压，读取 `VBAT/3`（CH17）测算 `3V3` 轨压，并读取片内温度传感器（CH16）。
5. **片外 Flash**：`SPI1`（`PA4/PA5/PB4/PB5`）只读查验 `U5 W25Q128JVSIQ` 的 JEDEC ID（期望 `EF 40 18`）、SR1 与 64-bit UID。
6. **I2C1 与人机交互**：核验 `PA15/PB9` 外部 `4.7 kΩ` 上拉状态并扫描 `0x08..0x77`（OLED 常见地址 `0x3C/0x3D`）；检测 `KEY1~4`（`PE0/PE2/PE1/PE6`）与编码器 `SW7`（`PB6/PB7/PD2`，`TIM4` ×4 模式）空闲电平及实时动作回报；`LED_RUN (PE5)` 正常 2 Hz 闪烁，`LED_ALM (PE4)` 异常时常亮。

## 一键编译、烧录与串口验证

```powershell
powershell -ExecutionPolicy Bypass -File .\build_and_flash.ps1
```

> **首烧空片提示**：STM32G4 出厂空片首次烧录后，内部空片启动锁存需经一次断电再上电（POR）方可在普通复位后直接从 `0x08000000` 主 Flash 启动。
