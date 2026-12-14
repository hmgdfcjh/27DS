# MCU27_BoardSelfTest（MCU-27 主控核心板首板外设自检固件）

针对 [MCU-27 主控核心板](../../../docs/boards/MCU-27_27电赛主控核心板/README.md)（`STM32G474VET6` V1.0）的零依赖裸机外设自检工程，用于新焊接单板的首板验收。

## 覆盖自检项

1. **安全初始化**：上电先置位 `PWR_CR3.UCPD_DBDIS = 1`、保持 `VREFBUF` 关闭高阻（`ENVR=0, HIZ=1` 保护外部 `REF2030` 3.0 V 基准）、预置 10 路 `PWM_DIS` 为高电平关断并回读确认无对地短路。
2. **时钟系统**：启动 `PF0` 接 `X1` 24 MHz 有源晶振（**HSE Bypass**）并锁相至 **170 MHz**（Range 1 Boost，4 WS）；若 HSE 起振异常自动退回 16 MHz HSI 保证串口仍可输出故障报告。
3. **无线 DAPLink 串口**：`LPUART1`（`PB10 RX / PB11 TX`，`HSI16` 时钟源，115200 8N1）周期输出自检报告，支持交互命令 `r`（重打报告）、`b`（50 ms 蜂鸣器测试）、`l`（LED 流水灯测试）。
4. **模拟基准与供电轨**：`ADC1` 读取内部 `VREFINT`（CH18）反算外部 `REF2030` 提供的 `VREF+` 电压，读取 `VBAT/3`（CH17）测算 `3V3` 轨压，并读取片内温度传感器（CH16）。
5. **片外 Flash**：`SPI1`（`PA4/PA5/PB4/PB5`）只读查验 `U5 W25Q128JVSIQ` 的 JEDEC ID（期望 `EF 40 18`）、SR1 与 64-bit UID。
6. **I2C1 双 OLED 独立分屏与人机交互**：核验 `PA15/PB9` 外部 `4.7 kΩ` 上拉状态并扫描 `0x08..0x77`，兼容 SSD1306/SH1106：
   - **双屏模式（同时检测到 `0x3C` 与 `0x3D`）**：自动分屏显示——**屏 1 (`0x3C`)** 专显硬件体检面板（`PASS/WARN`、`CLK`、温度、`REF`、`3V3`、`10路DIS`、`W25Q128` JEDEC、MCU UID、`0x3C+0x3D DUAL`）；**屏 2 (`0x3D`)** 专显人机交互面板（`U/D/L/R` 与 `ENC_K` 实时按下状态、最近动作、`ENC` 档位/原始计数与按键说明），按键与编码器仅局部刷新屏 2 响应更快。
   - **单屏模式（仅接 1 块屏）**：自动回退为紧凑单屏总览。
   - 实体按键严格按 PCB 丝印 `UP / DOWN / LEFT / RIGHT` 映射（蜂鸣器为 BOM `TMB12A05` 5 V 有源）：
   - **`UP` (`SW4 / PE2`)**：按下响蜂鸣器（按住持续响）
   - **`DOWN` (`SW5 / PE1`)**：编码器计数清零 + 短鸣
   - **`LEFT` (`SW3 / PE0`)**：三灯流水（`LED_RUN/ALM/COM`）+ 短鸣
   - **`RIGHT` (`SW6 / PE6`)**：重新采集 ADC / Flash / DIS / I2C1 并刷新屏幕与串口 + 短鸣
   - **`ENC` (`SW7 / PD2`)**：短鸣 + 屏幕 `E:P` 实时反馈；旋转 `SW7` 实时增减档位与原始计数

## 一键编译、烧录与串口验证

```powershell
powershell -ExecutionPolicy Bypass -File .\build_and_flash.ps1
```

> **MCU-27 V1.0 焊板提示**：`P3` 串口自动复位电路的 `R13 (1 kΩ)` 会导致 `NRST` 拉低时经 `Q1/Q2` 反向把 `BOOT0` 顶高，焊 `MCU-27-02/03` 时请勿焊接 `R13`（或 `Q1/Q2/R8/R13` 整组），即可保持出厂选项字 `0xFFEFF8AA` 每次上电/复位直接启动主 Flash。
