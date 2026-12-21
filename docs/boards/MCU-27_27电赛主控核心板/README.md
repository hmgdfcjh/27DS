# MCU-27：27电赛自画主控核心板（V1.0）

> **重构前档案**　本页对应 STM32 主控与原有实板。[新平台 79D 主控](../../79D主控接口清单.md)另行设计。

- **型号编号**：`MCU-27`
- **类型**：主控核心板
- **核心芯片**：`STM32G474VET6`（LQFP100，512 KiB Dual-bank Flash，128 KiB SRAM，170 MHz Cortex-M4）
- **核心外围**：
  - 电源：`5V` 输入（`CN1/CN2/H1/H2`）→ `U1 TPL903233-S5TR`（3.3 V LDO）→ `L1` 磁珠滤波 `VDDA` → `U2 REF2030AIDDCR`（外部 3.0 V `VREF+`；固件须保持 `VREFBUF` 为 `ENVR=0, HIZ=1`）
  - 时钟：`X1` 24 MHz 有源晶振接 `PF0`（**HSE Bypass 模式**，`PF1` 复用给 `ADC2_N`）
  - 调试与通信：SWD（`PA13/PA14/PG10-NRST`）；无线 DAPLink 接口 `H6`（SWD + `LPUART1: PB10 RX / PB11 TX` + 5V/GND）；无线串口 `U4` / 板载串口 `H4`（`USART3: PC10 TX / PC11 RX`）；`FDCAN1`（`PD0/PD1`）
  - 存储：`U5 W25Q128JVSIQ`（128 Mbit SPI1：`PA4 CS# / PA5 SCK / PB4 MISO / PB5 MOSI`）
  - 人机交互：LED 状态灯低电平点亮（`LED_RUN=PE5`、`LED_ALM=PE4`、`LED_COM=PE3`）、有源蜂鸣器 `TMB12A05` 接 `PE7`（高电平经 `Q3` 驱动 `5V`）、方向按键（按 PCB 丝印：`UP=SW4/KEY2/PE2`、`DOWN=SW5/KEY3/PE1`、`LEFT=SW3/KEY1/PE0`、`RIGHT=SW6/KEY4/PE6`）、旋转编码器 `SW7`（`PB6/PB7/PD2`）、双 OLED `I2C1`（`PA15 SCL / PB9 SDA`；当前配套屏为 `0x78/0x3C` 1.3 寸 **`SH1106`** 须设列偏移 `+2`、`0x7A/0x3D` 0.96 寸 **`SSD1306`** 列偏移 `0`）
  - 功率与采样接口：10 路互补 PWM（PWM1~5 HRTIM1、PWM6~8 TIM1、PWM9~10 TIM8）+ 10 路 `PWM_DIS`（高电平关断、低电平使能，**精确编号对照 P2 原理图**：`PWM1_DIS=PD7`、`PWM2_DIS=PD6`、`PWM3_DIS=PD3`、`PWM4_DIS=PD4`、`PWM5_DIS=PD5`、`PWM6_DIS=PF9`、`PWM7_DIS=PF10`、`PWM8_DIS=PF2`、`PWM9_DIS=PD15`、`PWM10_DIS=PD9`）+ 10 路差分 ADC（ADC1/2/4）
- **总数量**：3 块（**全部 3 块已焊接并验收通过**）
- **归档资料**：
  - 2026-12-18 局部修订，待新样板验证。[P3 修订图](./MCU27_P3_2026-12-18.pdf) · [PCB 顶层局部](./MCU27_P3_2026-12-18-PCB.png) · [计算、时序及验收记录](../../../.ai/logs/2026-12-18_04_codex_MCU27串口复位与ROM误启动修正.md)
  - 以下两份 12 月 8 日资料对应旧板，不含 D2。
  - 原理图：[SCH_Schematic1_2026-12-08.pdf](./SCH_Schematic1_2026-12-08.pdf)
  - PCB：[PCB_27main_V1.0_2026-12-08.pdf](./PCB_27main_V1.0_2026-12-08.pdf)

## 首烧与安全红线（按原理图 P6）与硬件勘误

1. **⚠️ V1.0 硬件勘误（P3 串口复位 / ROM 烧录电路 `Q1` 反向导通陷阱）**：
   - **旧板 01–03**。01 板在 U4 空置时曾反复进入 System ROM。推断 R7 经 R10 向 Q1 提供基极电流，NRST 拉低时 Q1 的 B-C 结可能正偏，拉低 RTS 并使 Q2 经 R13 抬高 BOOT0。未记录同步波形。01 板拆 R13 后冷启动、外部复位、软复位均恢复，02、03 板也未装 R13。旧板继续留空 R13，保留 SW1 手动选 ROM、SW2 复位和 SWD。
   - **含 D2 的修订板**。D2 为 BAT54WS，带条纹的 K 端接 R8，A 端接 NRST。R8 改 470 Ω，R12 改 10 kΩ，自动下载需装 R13（1 kΩ）。U4 的 DTR/RTS 为 3.3 V 逻辑，空闲均高。H4 只有供电和收发线，H6 的复位另见第 6 条。EDA 已保存，自动进 ROM 和回 Flash 待实测。
2. **空片/进 ROM 断功率**：空片或按键进入 System ROM 时，ROM 会驱动或拉高 `PA9 (CN3-2)`、`PB14 (CN16-1)`、`PA6 (CN21-1)` 等引脚，首烧前务必断开所有功率驱动与有源采样输出。
3. **外部 3.0 V 基准**：禁止开启内部 `VREFBUF`，保持 `ENVR=0, HIZ=1`。
4. **USB-PD 下拉禁用**：上电初始化时先置位 `PWR_CR3.UCPD1_DBDIS = 1`，避免 PA9/PA10 影响 PB6（编码器）和 PB4（Flash MISO）。
5. **SWO 关闭**：`PB3` 已分配给 `PWM9_PL`，仅使用 Serial Wire（`PA13/PA14`）。
6. **⚠️ 无线 DAPLink（`Horco V208` / `H6`）串口 `RTS → NRST` 复位死机踩坑**：`Horco` 无线 DAPLink 接收端 `COM` 口的 **`RTS` 信号直接映射到目标板 `H6-5 (NRST)`**。实测只要上位机/串口助手/PySerial 默认以 `RTS=True` 打开 `COM4`，无线 DAPLink 就会持续拉低 `NRST`，使主控板停在硬复位态（表现如同“死机”）；**所有连接 `MCU-27` 无线 DAPLink 串口的上位机与脚本必须先设 `rts=False, dtr=False` 再 `open()`**。
7. **STM32G4 差分 ADC `CALFACT_D` 重启漂移**：`ADC4` 每次上电执行 `ADCALDIF` 会产生 `±1~2 LSB`（折算 `1:50.9` 分压约 `±75~150 mV`）的随机零点偏移；对需高精度直流采样的工程，应在 `ADEN=1, ADSTART=0` 后显式写入实测锁定的 `ADC4->CALFACT`（`MCU-27-01` 实测 `CALFACT_D = 0x3F`）。

## 实体单板台账

| 实体编号 | 状态 | 焊接/调试记录 |
| :--- | :--- | :--- |
| `MCU-27-01` | **正常可用（验收完成）** | 2026-12-13 焊接完成并经无线 DAPLink（`Horco CMSIS-DAP v2 / COM4`）SWD 一次连通；`DEV_ID=0x469`（Rev `0x2003`）、LQFP100、512 KiB Dual-bank Flash、UID `00310030-55465008-2030334D`、`RDP=0xAA`、`OPTR=0xFFEFF8AA`。**已拆除 `R13 (1 kΩ)` 根治 P3 `Q1` 反向导通拉高 `BOOT0` 问题**，冷启动 POR、硬复位 `NRST` 与软复位均 100% 稳定直启主 Flash。已完成全外设自检（`170 MHz`、`VREF+ = 3003 mV`、`VDD_3V3 = 3302 mV`、`10 路 PWM_DIS = 0x3FF`、`W25Q128 EF 40 18` UID `E463D080E7113632`、双 OLED `0x3C SH1106 + 0x3D SSD1306` 分屏、`UP/DOWN/LEFT/RIGHT`、编码器、蜂鸣器、`LPUART1 COM4`）及 `MCU27_BUCK_DualDC` `5–60 V` 双路 DM3068 标定（`CALFACT_D = 0x3F`），2026-12-17 确认无异常。 |
| `MCU-27-02` | **正常可用（验收完成）** | 2026-12-13 焊接完成（未焊 `R13`，出厂空片首烧一次直启主 Flash，无需断电重上电），UID `00470031-55465008-2030334D`、`OPTR=0xFFEFF8AA`。`MCU27_BoardSelfTest` 全项 `PASS`：`HSE 24MHz Bypass → 170MHz`、`VREF+ = 3003 mV`、`VDD_3V3 = 3319 mV`、片温 `25.0 °C`、`10 路 PWM_DIS = 0x3FF`、`W25Q128` JEDEC=`EF 40 18`（UID `E463D080E7495633`）、`I2C1` 点亮 OLED `0x3C`、`UDLR=0xF`、`COM4` 正常，2026-12-17 确认已完成且无异常。 |
| `MCU-27-03` | **正常可用（验收完成）** | 2026-12-14 焊接完成（未焊 `R13`，出厂空片首烧一次直启主 Flash），UID `00320031-55465008-2030334D`、`OPTR=0xFFEFF8AA`。`MCU27_BoardSelfTest` 全项 `PASS`：`HSE 24MHz Bypass → 170MHz`、`VREF+ = 3007 mV`、`VDD_3V3 = 3315 mV`、片温 `27.1 °C`、`10 路 PWM_DIS = 0x3FF`、`W25Q128` JEDEC=`EF 40 18`（UID `E463D080E70F3632`）、`I2C1` 点亮 OLED `0x3C`、`UDLR=0xF`、`COM4` 正常，2026-12-17 确认已完成且无异常。 |
