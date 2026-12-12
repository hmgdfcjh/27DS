# 2026-12-12_08 | Antigravity | MCU-27TI 自研 79D 主控板建档与核心外围设计

## 1. 背景与目标
- 用户计划在嘉立创EDA工程 `27电赛主控_TI`（`Board1 / Schematic1`）中自主设计基于 TI TMS320F28379D 的 27 电赛主控板，要求连接该 EDA 窗口并参考同工程内嵌的 `TI LaunchPad F28379D (REV 2.0)` 原理图，给出驱动该 MCU 所需的完整外围电路方案，并将新板卡注册到仓库中记录当前状态与完整报告。

## 2. 核验过程与关键发现
1. **LaunchPad F28379D 全量原理图与网表解析**：
   - 通过 EasyEDA Bridge 读取 `27电赛主控_TI` 内 `TI LaunchPad F28379D` 全部 10 页原理图及 198 KB 完整网表（验证后关闭临时打开的参考页，保持用户 `Board1 / P1` 活跃未改动）。
   - 提取实测参数：`TPS62162` (5V→3.3V)、`TPS62080A` (3.3V→1.2V，`64.9k/39.2k`、`1µH`、`22µF`)、`LMR62421` (3.3V→5V 升压，新板因本身 5V 输入可取消)、`REF5030 + 双 OPA350 + 0.1Ω/22µF`、`10 MHz` 晶振 + `1 MΩ` + `VSSOSC` 单点 `0 Ω` 接地、`XRS#` `2.2kΩ/100nF`、3 位拨码开关（`GPIO72/84/TRST#`）及隔离 XDS100v2（`FT2232HQ + 93LC56B + ISO7240 + ISO7231`）。
2. **176-pin HLQFP (`TMS320F28379DPTPT`, `C1339763`) 精确引脚与料号核验**：
   - 从嘉立创官方库调取 `TMS320F28379DPTPT` 符号几何信息，逐脚核验全部 177 脚。
   - **关键红线**：176-pin HLQFP 四周无数字 `VSS` 引脚，**底面 `Pin 177 (EP)` 为全芯片唯一数字地**；`VREGENZ (Pin 119)` 必须接 `VDDIO`；`GPIO42/43 (Pin 130/131)` 与 `GPIO31/34 (Pin 66/70)` 均完整保留，可与仓库现有固件无缝兼容。
3. **10 MHz vs 20 MHz 晶振对比**：
   - 对比了 PLL 倍频噪声（`×40` vs `×20`，差 ~6 dB）、封装 ESR 与选型便利性，以及多板混用时固件时钟树兼容性；结论仍选 `10 MHz`（避免与 LaunchPad 混刷镜像导致超频或 PWM 频率翻倍），并提醒选型低 ESR（≤60~80 Ω）晶振。

## 3. 仓库落地改动
- 新建 [docs/boards/MCU-27TI_27电赛TI79D主控板/README.md](../../docs/boards/MCU-27TI_27电赛TI79D主控板/README.md)（注册 `MCU-27TI`，预留 `MCU-27TI-01`，标注「原理图设计中」与上电红线）。
- 新建 [docs/boards/MCU-27TI_27电赛TI79D主控板/设计报告_F28379D_176pin核心外围电路.md](../../docs/boards/MCU-27TI_27电赛TI79D主控板/设计报告_F28379D_176pin核心外围电路.md)（完整 7 大模块设计报告、176-pin 逐脚表、立创料号表与 PCB 红线）。
- 同步更新 `docs/boards/README.md`、`docs/板卡编号数据库.txt`、`目录结构.md`、`.ai/DECISIONS.md`（`D-017`）、`.ai/TASKS.md`（`T-020`）、`.ai/STATE.md` 与 `.ai/HANDOFF.md`。

## 4. 下一步
- 等待用户确认 `MCU-27TI` 的外设引出规划（ePWM 通道数、ADC 采样接口形式、通信接口与板型尺寸），即可在嘉立创EDA `27电赛主控_TI / Board1` 按分页开始原理图绘制。
