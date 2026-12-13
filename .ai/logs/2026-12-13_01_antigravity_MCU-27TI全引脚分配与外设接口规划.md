# 2026-12-13_01 | Antigravity | MCU-27TI 全引脚分配与外设接口规划

## 1. 目标
- 参照仓库既有 `MCU-27`（27主控板 V1.0）全部 6 页原理图接口定义，为 `MCU-27TI`（`TMS320F28379DPTPT`，176-pin HLQFP）规划无冲突的全引脚分配与外设接口：引出全部可用高精度定时器 PWM、全部可用 16-bit 差分采样、2×OLED、4×按键、1×EC11 编码器、3×状态灯、1×蜂鸣器及全部 97 个 GPIO。

## 2. 核验结果
- **GPIO 总量**：176-pin 封装共 `97` 个 GPIO（`GPIO0~94`、`GPIO99`、`GPIO133`），经脚本核验已分配 `55` 个外设脚、`0` 冲突，尚余 `42` 个完全自由脚（保留 `SPI-A/B`、`CAN-A/B`、`SCI-B/C`），全部 97 脚同步引出至板边双排排针。
- **PWM 资源**：`GPIO0~15`（`ePWM1~8`，8 组 **150 ps HRPWM**）+ `GPIO16~23`（`ePWM9~12`，4 组标准 5 ns ePWM）共 12 组，独立 `DIS` 引脚为 `GPIO73~83, GPIO86`（跳过 `GPIO72/84` Boot 与 `GPIO85`），接口完全对齐 `27主控板` `HX-XH2.54-4PZZ`（`PH/PL/GND/DIS`）。
- **ADC 资源**：20 根模拟脚精确组成 **`9` 路 16-bit 硬件差分对**（ADC-A 3 路、ADC-B 2 路、ADC-C 1 路、ADC-D 2 路、共享 14/15 1 路，其中 7 路带 CMPSS 比较器），全部采用 `HX-XH2.54-2PZZ`（`P/N`）；余 `2` 根孤立单端脚（`ADCINC4/D4`，无 C5/D5 配对）引出为单端排针。
- **人机交互**：完全对齐 `27主控板 P4` 电路（2×OLED 推荐 `I2CA GPIO32/33` + `I2CB GPIO40/41` 独立双总线免改地址并预留 `0 Ω` 兼容共用；EC11 接硬件 `eQEP2 GPIO24/25 + GPIO26`；4 按键 `GPIO48~51`；3 状态灯遵循 `D-007` 接 `GPIO31/34/35`；5V 蜂鸣器接 `GPIO27`）。

## 3. 归档与下一步
- 归档 [docs/boards/MCU-27TI_27电赛TI79D主控板/引脚分配与接口规划.md](../../docs/boards/MCU-27TI_27电赛TI79D主控板/引脚分配与接口规划.md)，同步更新 `MCU-27TI/README.md` 与 `.ai/STATE.md`。
- 待用户确认 PWM 组数（全 12 组 vs 仅 8 组 HRPWM）及双 OLED 总线（独立双 I2C vs 共用单 I2C）后，立即在嘉立创EDA `27电赛主控_TI / Board1` 按 P1~P6 分页绘制原理图。
