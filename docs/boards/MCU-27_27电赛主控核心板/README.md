# MCU-27：27电赛自画主控核心板（V1.0）

- **型号编号**：`MCU-27`
- **类型**：主控核心板
- **核心芯片**：`STM32G474VET6`（LQFP100，512 KiB Dual-bank Flash，128 KiB SRAM，170 MHz Cortex-M4）
- **核心外围**：
  - 电源：`5V` 输入（`CN1/CN2/H1/H2`）→ `U1 TPL903233-S5TR`（3.3 V LDO）→ `L1` 磁珠滤波 `VDDA` → `U2 REF2030AIDDCR`（外部 3.0 V `VREF+`；固件须保持 `VREFBUF` 为 `ENVR=0, HIZ=1`）
  - 时钟：`X1` 24 MHz 有源晶振接 `PF0`（**HSE Bypass 模式**，`PF1` 复用给 `ADC2_N`）
  - 调试与通信：SWD（`PA13/PA14/PG10-NRST`）；无线 DAPLink 接口 `H6`（SWD + `LPUART1: PB10 RX / PB11 TX` + 5V/GND）；无线串口 `U4` / 板载串口 `H4`（`USART3: PC10 TX / PC11 RX`）；`FDCAN1`（`PD0/PD1`）
  - 存储：`U5 W25Q128JVSIQ`（128 Mbit SPI1：`PA4 CS# / PA5 SCK / PB4 MISO / PB5 MOSI`）
  - 人机交互：LED 状态灯低电平点亮（`LED_RUN=PE5`、`LED_ALM=PE4`、`LED_COM=PE3`）、蜂鸣器 `PE7`（高电平经 Q3 驱动）、独立按键 `KEY1~4`（`PE0/PE2/PE1/PE6`）、旋转编码器 `SW7`（`PB6/PB7/PD2`）、双 OLED `I2C1`（`PA15 SCL / PB9 SDA`）
  - 功率与采样接口：10 路互补 PWM（PWM1~5 HRTIM1、PWM6~8 TIM1、PWM9~10 TIM8）+ 10 路 `PWM_DIS`（高电平关断：`PD3/PD4/PD5/PD6/PD7/PD9/PD15/PF2/PF9/PF10`）+ 10 路差分 ADC（ADC1/2/4）
- **总数量**：3 块（1 块已焊接，2 块未焊接）
- **归档资料**：
  - 原理图：[SCH_Schematic1_2026-12-08.pdf](./SCH_Schematic1_2026-12-08.pdf)
  - PCB：[PCB_27main_V1.0_2026-12-08.pdf](./PCB_27main_V1.0_2026-12-08.pdf)

## 首烧与安全红线（按原理图 P6）

1. **空片/进 ROM 断功率**：空片自动进入 System ROM 时，ROM 会驱动或拉高 `PA9 (CN3-2)`、`PB14 (CN16-1)`、`PA6 (CN21-1)` 等引脚，首烧前务必断开所有功率驱动与有源采样输出。
2. **外部 3.0 V 基准**：禁止开启内部 `VREFBUF`，保持 `ENVR=0, HIZ=1`。
3. **USB-PD 下拉禁用**：上电初始化时先置位 `PWR_CR3.UCPD1_DBDIS = 1`，避免 PA9/PA10 影响 PB6（编码器）和 PB4（Flash MISO）。
4. **SWO 关闭**：`PB3` 已分配给 `PWM9_PL`，仅使用 Serial Wire（`PA13/PA14`）。

## 实体单板台账

| 实体编号 | 状态 | 焊接/调试记录 |
| :--- | :--- | :--- |
| `MCU-27-01` | **已焊接（首板自检全项通过，可用）** | 2026-12-13 焊接完成并经无线 DAPLink（`Horco CMSIS-DAP v2 / COM4`）SWD 一次连通；`DEV_ID=0x469`（Rev `0x2003`）、LQFP100、512 KiB Dual-bank Flash、UID `00310030-55465008-2030334D`、`RDP=0xAA`。已烧录校验 `firmware/ST_G4/MCU27_BoardSelfTest`，实测：`HSE 24MHz Bypass → 170MHz` PASS、`VREF+ = 3003 mV`（`VREFBUF=HIZ`）、`VDD_3V3 = 3304 mV`、片温 `25.3 °C`、`10 路 PWM_DIS` 全高（`0x3FF`）、`W25Q128` JEDEC=`EF 40 18`（UID `E463D080E7113632`）、`I2C1` 上拉正常、`KEY1~4` 与编码器空闲全高、`LPUART1 (COM4)` 双向收发正常。**首烧空片需重新断电上电一次以清除 G4 出厂空片锁存**。 |
| `MCU-27-02` | 未焊接 | 预留编号 |
| `MCU-27-03` | 未焊接 | 预留编号 |
