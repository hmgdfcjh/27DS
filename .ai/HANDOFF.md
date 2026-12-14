# 交接日志与踩坑记录（HANDOFF）

> **按时间倒序记录**（最新交接写在最上方）。每次切换 AI、完成关键阶段或踩到硬件/驱动坑时追加一条，并附上对应 `.ai/logs/` 对话归档链接。

---

## 2026-12-14 22:50 | Codex | 旧版 Buck C9、C13 采购耐压确认

用户提供的采购截图与旧 BOM 一致，10 µF / 10 V。待核实装及更换，未判定损坏。详见[电容采购与容量码](logs/2026-12-14_04_codex_Buck驱动电容采购确认.md)。

## 2026-12-14 12:12 | Codex | PWR-27FB 驱动只读复审

用户要求根据截图检查驱动并用 CLI 连接。新板 C13/C24 实选 50 V，四路关断支路极性正确。BAS316 重复峰值和 2.2 Ω 供电电阻冷启动脉冲尚缺保证。见[核算与验证清单](logs/2026-12-14_03_codex_全桥驱动阻容与脉冲应力复审.md)。未修改工程设计或操作台架。

## 2026-12-14 12:04 | Codex | 四开关升降压与半桥选型讨论

对照 PWR-26BB 与 PWR-27FB，记录同输出功率下升降压的电感峰值差异。仅做理论计算，未确定新参数或操作台架。[计算示例](logs/2026-12-14_02_codex_四开关升降压参数估算.md)

---

## 2026-12-14 00:53 | Codex | 旧版 Buck 下管发热与上下管测量复核

- 用户确认同板，三张波形为 60 V 输入、200 Ω 负载、输出约 30 V。图二 LG、图三 HG 的参考均为 PV−，上管真实 VGS 未测。图三探头和通道均为 ×1，约 7 V 的平台与该工况矛盾。先离板校验测量链。
- 旧板下管驱动回流绕行，C9/C13 在旧 BOM 标称耐压不足。暂缓 60 V，断电确认实装及 MOSFET、快速关断支路后再低压限流复测。尚未确认直通或器件损坏。本轮未操作台架或更改固件与设计。详见[排查依据和测点](logs/2026-12-14_01_codex_Buck上下管波形与回流复核.md)。

## 2026-12-14 00:04 | Antigravity | MCU-27-01~03 全部三块自画 G4 主控板焊接验收全通

- 继 `MCU-27-01` 后，`MCU-27-02`（UID `00470031`、`VREF+ = 3003 mV`、`3V3 = 3319 mV`）与 `MCU-27-03`（UID `00320031`、`VREF+ = 3007 mV`、`3V3 = 3315 mV`）均在未焊 `R13` 条件下完成出厂空片一次直启烧录与全外设自检 `PASS`（`170 MHz`、`W25Q128 EF 40 18`、`10路DIS=0x3FF`、`OLED 0x3C`、`UP/DOWN/LEFT/RIGHT` 方向键与 `TMB12A05` 有源蜂鸣器）。
- 全部 3 块均已登记入库，状态为「正常可用」。

---

## 2026-12-13 23:28 | Antigravity | MCU-27-01 建档登记与首板外设自检全项通过

- 登记新焊接自画 G4 主控核心板为 **`MCU-27-01`**（`STM32G474VET6`，UID `00310030-55465008-2030334D`），经无线 DAPLink（`Horco CMSIS-DAP v2 / COM4`）SWD 一次连通。
- 新建裸机外设自检工程 `firmware/ST_G4/MCU27_BoardSelfTest/`（CMake + Ninja + ARM GCC 15.2.1 + OpenOCD）并实机烧录校验，经 `COM4 (LPUART1)` 实测全项 `PASS`：`24 MHz HSE Bypass → 170 MHz`、`VREF+ = 3003 mV`（`REF2030`）、`VDD_3V3 = 3304 mV`、片温 `25.3 °C`、`10 路 PWM_DIS = 0x3FF`、`W25Q128 JEDEC = EF 40 18`、`I2C1` 上拉正常、`KEY1~4` / 编码器空闲全高及串口双向命令响应。
- **三个实测踩坑与硬件勘误记录**：
  1. **⚠️ `MCU-27` V1.0 P3 `Q1` 反向导通拉高 `BOOT0` 硬件 Bug（已根治）**：`U4` 空置时 `DTR` 经 `R7` 上拉 `3.3 V`，当 POR/按键/DAPLink/双向复位拉低 `NRST` 时，`Q1 (S8050)` B-C 正偏反向放大把 `RTS` 拉低并导通 `Q2 (S8550)` 经 `R13` 顶高 `BOOT0`，导致出厂 `OPTR=0xFFEFF8AA` 下每次复位必进 System ROM。用户拆除 `R13` 后，实测冷启动 POR（`0x0C000000`）、硬复位 `NRST`（`0x04000000`）与软复位（`0x14000000`）均 100% 直启主 Flash，且 `I2C1` 成功扫到外接 OLED **`0x3C`**。后续焊 `MCU-27-02/03` 时请勿焊 `R13/Q2/Q1`（改版在 `NRST→R8` 串 `1N4148W` 防倒灌）。
  2. `KEY1~4` 并联 `100 nF` 滤波电容（`C25~C28`）且仅靠片内 `~40 kΩ` 上拉（$\tau \approx 4\text{ ms}$），初始化后须等待 `≥ 30 ms` 再采样空闲电平；GCC 15 在 `-O2 -nostdlib` 下需加 `-ffreestanding -fno-tree-loop-distribute-patterns` 防 `memset` 自递归优化。
  3. 调试期若从 ROM 热跳转至主 Flash，须在入口清除 NVIC `ICER/ICPR` 并先切回 `HSI16` 再重配 PLL。
- 新增 `src/oled.c/.h`（兼容 SSD1306/SH1106）与实体按键/双模蜂鸣器交互：`MCU-27-01` 实机点亮 `0x3C` OLED（`OLED_ACTIVE=1`），`KEY1` 触发直流 + `2.4 kHz` 双模蜂鸣，`KEY2~4` 及 `SW7` 编码器实时刷新屏幕，可直接复用验收后续焊好的 `MCU-27-02/03`。
- 同步更新 `MCU-27` 档案、`docs/boards/README.md`、`docs/板卡编号数据库.txt`、`firmware/README.md`、`目录结构.md` 与 `STATE.md`。详见[首板自检日志](logs/2026-12-13_08_antigravity_MCU-27-01建档与首板外设自检.md)。

---

## 2026-12-13 20:41 | Codex | 79D Buck 下管振铃排查

- 第三图尖峰位于下管关断约 `0.5 µs` 后，优先区分换流耦合、源极回路电感和探头拾噪。旧 BOM 的 `C9/C13` 额定 `10 V`，`C13` 在约 `12 V` 驱动支路，实装需核对。用户确认 `C1/C8` 已焊。已记录静态器件检查和低压复测顺序，未操作台架。见[排查记录](logs/2026-12-13_07_codex_79D_Buck下管振铃排查.md)。

---

## 2026-12-13 17:36 | Codex | 79D Buck 下管温升核对

- 用户报告下管约 `130 °C`。已从 `BUCKCL4` 源码核实 `100 kHz` 和 `500 ns`，建议停机断开主回路。实际工况、温度测法和栅源波形待确认。本轮未操作台架。见[热异常记录](logs/2026-12-13_06_codex_79D_Buck下管发热核对.md)。

---

## 2026-12-13 17:10 | Codex | MCU-27TI 六页原理图验收完成

- [P5、P6 与六页核验](logs/2026-12-13_05_codex_MCU-27TI六页原理图验收.md)。官方 CLI 保存，严格 DRC 通过，238 网逐脚一致。下一阶段先复核两款 XH 实物脚距、安装与隔离间距。未改 PCB、参考板或台架。

---

## 2026-12-13 12:32 | Codex | MCU-27TI 已通过官方 CLI 续绘 P3、P4

- [绘制与核验记录](logs/2026-12-13_04_codex_MCU-27TI命令行绘制P3与P4.md)。四页已保存，P3、P4 无 DRC 告警。P2 的 20 条 ADC 网络留给 P5。P3 实际仅有两组跨域跳线 JP1 和 JP2，默认均开路。尚未实测，后续从 P5 继续。

---

## 2026-12-13 12:12 | Codex | MCU-27TI P1、P2 已保存

- [核验记录](logs/2026-12-13_03_codex_MCU-27TI双页A3原理图.md)。用户仅授权绘制前两页。下一页为 P3，接入 JTAG_TRST、TCK/TMS/TDI/TDO 和 GPIO42/43。不得将当前 120 条单端网络提示视作全板验收通过。

## 2026-12-13 11:53 | Codex | MCU-27TI 绘图前核对

- 用户要求绘图前再次确认，并指定截图中的 P1。已通过 Bridge 只读确认目标及图框。待核对项与 TI 手册依据见[本轮记录](logs/2026-12-13_02_codex_MCU-27TI绘图前核对.md)。尚未绘图、改固件、上电或变更 D-017。

## 2026-12-13 11:48 | Antigravity → 交接 Codex（GPT）

- **本次主题**：完成自研 TI 79D 主控板 **`MCU-27TI`** 对齐 `MCU-27` 接口体系的全引脚零冲突分配、用户最终 3 项拍板定案，以及给 **Codex（GPT）** 的嘉立创EDA 绘图交接。
- **最终定案要点（写入 `D-017` 与两份设计报告）**：
  - **PWM**：全 **12 组** `HX-XH2.54-4PZZ`（`1=PH, 2=PL, 3=GND, 4=DIS`，8 组 150 ps HRPWM `GPIO0~15` + 4 组标准 ePWM `GPIO16~23`，独立 `DIS` 为 `GPIO73~83, GPIO86`）。
  - **差分 ADC**：全 **9 路** 16-bit 硬件差分 `HX-XH2.54-2PZZ`（覆盖 ADC-A/B/C/D 4 核）+ 余留 `2` 路单端模拟脚（`ADCINC4/D4`）单独做 1×3P 排针。
  - **人机交互**：2×OLED 采用**独立双硬件 I2C**（`I2CA: GPIO32/33` + `I2CB: GPIO40/41`，免改 `0x78` 地址即插双显）；4×按键（`GPIO48~51`）；1×EC11（硬件 `eQEP2: GPIO24/25` + `GPIO26`）；3×状态灯（`D-007`：`GPIO31/34/35`，低有效）；1×5V 蜂鸣器（`GPIO27` + `S8050`）；全 97 GPIO 双排排针引出（尚余 42 路自由脚）。
  - **隔离芯片**：定案 **`ISO7240CDWR (C37709) + ISO7231CDWR (C124920)`**（控本且沿用 LaunchPad 成熟方案）。
- **Codex（GPT）接手入口（`T-022`）**：
  - 必读两份设计文档：[核心外围设计报告](../docs/boards/MCU-27TI_27电赛TI79D主控板/设计报告_F28379D_176pin核心外围电路.md) 与 [引脚分配与接口规划.md](../docs/boards/MCU-27TI_27电赛TI79D主控板/引脚分配与接口规划.md)（第 6 节含目标工程/Board UUID、Bridge API 避坑与验收标准）。
  - **红线提醒**：勿动参考板 `TI LaunchPad F28379D`；Bridge 严禁调用 `POST /eda-windows/select`，统一在 `POST /execute` 传 `windowId`；`Pin 177 (EP)` 是 176-pin 唯一数字地 `VSS`。
- **对话归档**：[MCU-27TI 全引脚分配与外设接口规划](logs/2026-12-13_01_antigravity_MCU-27TI全引脚分配与外设接口规划.md)

---

## 2026-12-12 22:13 | Antigravity

- **本次主题**：注册 27电赛四开关同步 Buck-Boost 全桥功率板 **`PWR-27FB`** 目录与实体台账，并从嘉立创EDA 导出 2 页原理图 PDF 归档。
- **关键改动**：
  - 经嘉立创EDA Bridge 定向连接 `27全桥功率板` 窗口，导出 2 页矢量 PDF（第 1 页 `PWR` + 第 2 页 `注意事项`）至 [SCH_27全桥功率板_2026-12-12.pdf](../docs/boards/PWR-27FB_27电赛全桥功率板/SCH_27全桥功率板_2026-12-12.pdf)，逐页目视校验排版清晰无重叠/无越界。
  - 新增 [docs/boards/PWR-27FB_27电赛全桥功率板/README.md](../docs/boards/PWR-27FB_27电赛全桥功率板/README.md)（预留 `PWR-27FB-01`，状态「原理图已定版 / 待画 PCB 打板」），汇总核心架构、关键料号与 PCB/上电前安全红线。
  - 同步更新 `docs/boards/README.md`、`docs/板卡编号数据库.txt`、`目录结构.md`、`.ai/STATE.md` 与 `.ai/TASKS.md`（`T-021`）。
- **对话归档**：[PWR-27FB 全桥功率板建档与原理图 PDF 归档](logs/2026-12-12_09_antigravity_PWR-27FB全桥功率板建档与原理图PDF归档.md)

---

## 2026-12-12 22:08 | Antigravity

- **本次主题**：连接嘉立创EDA `27电赛主控_TI` 参考内嵌 `TI LaunchPad F28379D` 全量原理图，完成自研 176-pin TI F28379D 主控板 **`MCU-27TI`** 架构定案（`D-017`）、仓库板卡注册与完整核心外围设计报告归档。
- **关键改动**：
  - 新增板卡目录 [docs/boards/MCU-27TI_27电赛TI79D主控板/](../docs/boards/MCU-27TI_27电赛TI79D主控板/README.md)，归档板卡档案（状态「原理图设计中」，预留 `MCU-27TI-01`）与 [176-pin 核心外围电路设计报告](../docs/boards/MCU-27TI_27电赛TI79D主控板/设计报告_F28379D_176pin核心外围电路.md)。
  - 核验立创官方库 `TMS320F28379DPTPT`（`C1339763`）精确 177 脚定义，标出头号红线：**`Pin 177 (EP)` 是 176-pin HLQFP 唯一数字地 `VSS`**；明确 10 颗 `VDD`、21 颗 `VDDIO`、`VDD3VFL (Pin 72)`、`VREGENZ (Pin 119)`、`VDDA/VSSA`、`VREFHI/VREFLO`、`VDDOSC/VSSOSC`、`X1/X2`、`XRS#`、`GPIO72/84`、`JTAG`、`SCIA (GPIO42/43)`、`LED (GPIO31/34)`、`FLT1/2` 与 `ERRORSTS (Pin 92)` 精确引脚号与选型编码。
  - 同步更新 `docs/boards/README.md`、`docs/板卡编号数据库.txt`、`目录结构.md`、`.ai/DECISIONS.md`（`D-017`）、`.ai/TASKS.md`（`T-020`）与 `.ai/STATE.md`。
- **踩坑与提醒**：
  - 再次确认嘉立创EDA Bridge 禁止调用 `POST /eda-windows/select`（会导致 bridge 进程断开）；多窗口场景统一在 `POST /execute` 中直接传入 `windowId` 稳定可靠。
  - 板载隔离 XDS100v2 回板后需通过 `FT_Prog` 刷写 `93LC56BT-I/OT` 模板，CCS 方可识别。
- **对话归档**：[MCU-27TI 自研 79D 主控板建档与外围设计](logs/2026-12-12_08_antigravity_MCU-27TI自研79D主控板建档与外围设计.md)

---

## 2026-12-12 21:13 | Codex

第三轮原理图只读复查确认最低负载与输入去耦已补齐。严格 DRC 仅 U9/U10 属性警告，采购型号和编码一致。出图前整理说明越界和位号重叠。未改图、未上电。[复查记录](logs/2026-12-12_07_codex_全桥第三轮独立复查.md)

---

## 2026-12-12 21:12 | Antigravity

- **本次主题**：按 Codex 第二轮独立复查建议，完成 `27全桥功率板` P1 第三轮原理图修订（升级 `R25/R26` 最低负载电阻、补齐 `U9/U10` 输入去耦、修正 `U9/U10` 显示名与图注）并完成全网表与 DRC 验收。
- **关键改动**：
  - `R25`、`R26` 替换为 `MF02WFF1001A10`（`C51905071`，`1 kΩ / 2 W / ±1%` 金属膜），12V 标称下提供 `12 mA`（满足易川 `B1212S-1WR3` ≥ `9 mA` 最低负载及 >5× 功率裕量）。
  - `U9`、`U10` 输入端（`+12V ↔ PV-`）分别补齐 `C26/C28 = 2.2 µF / 50 V X7R 1206`（`C50254`）+ `C27/C29 = 100 nF / 50 V 0603`（`C6119867`）去耦电容。
  - `U9/U10` 显示名设为 `={Manufacturer Part}`（显示 `B1212S-1WR3`，避免 BOM/图面误读 `100kHz`）；更新设计参数图注。
- **验证**：全图 95 器件、35 网络、0 错误、0 单脚网、0 悬空引脚（`U8` 12/13 已清零），`+12V`、`PV-`、`VDDA1`、`S1`、`VDDA2`、`S2`、`GND` 全网核验正确，已保存。
- **对话归档**：[27全桥功率板第三轮改图与验收](logs/2026-12-12_06_antigravity_27全桥功率板第三轮改图与验收.md)

---

## 2026-12-12 21:05 | Codex

复读 P1，严格 DRC 通过。U9/U10 极性正确，但标称 12 V 下每路 2.2 kΩ 仅提供 5.45 mA，易川手册列 9 mA 最小电流。建议先处理 R25/R26 和模块输入去耦。[独立复查与计算](logs/2026-12-12_05_codex_全桥第二轮独立复查.md)。未修改设计。

---

## 2026-12-12 20:56 | Antigravity

- **本次主题**：读取 Codex（GPT）审查报告并经用户拍板 3 项架构决策后，完成嘉立创EDA `27全桥功率板` P1 第二轮原理图修改与全网表/严格 DRC 验收。
- **关键改动**：
  - 删除 `U1`、`U2`，直连 `HV+` 与 `LV+` 正母线（两侧严格分开）；彻底清除 `U4` 的 `C908345` / `SLT130125T103MTB` 错料属性，设 `Add into BOM = no`、`Convert to PCB = yes`，在正下方添加「自行采购不加入BOM」。
  - `HV+` 与 `LV+` 两侧各增 2 颗 `10kΩ / 1W / 2512`（`C270956`）串联独立泄放支路（`R21+R22`、`R23+R24`），保留原 `LED1/LED2` 指示支路。
  - 删除 `D1/D4` 自举二极管，新增 2 颗独立隔离电源模块 `B1212S-1WR3`（`C3031174`，`U9` 供 `VDDA1-S1`、`U10` 供 `VDDA2-S2`）+ `2.2kΩ / 0805`（`R25/R26`，`C17520`）轻载稳压电阻，彻底支持 `100%` 占空比常通。
  - 按用户决策保留纯功率级（过流交由外部采样 + 79D CMPSS 硬件跳闸），保持原接口不变；更新原理图参数注释（`≈200W`、`DIS≈2.83V` / `6.94µs`、双隔离模块供电）。
- **验证**：全网表逐网核验（期间自动抓出并修复 `U9/U10` `+VO` 竖线穿过 `-VO` 引脚造成的短路），最终 `VDDA1`、`S1`、`VDDA2`、`S2`、`HV+`、`LV+`、`+12V`、`PV-`、`GND`、`DIS` 全部隔离连通正确；严格 DRC 仅剩 `U8` 12/13 NC 脚提示，0 错误、0 错料警告、0 单脚网，已保存。
- **对话归档**：[27全桥功率板第二轮改图落地与验收](logs/2026-12-12_04_antigravity_27全桥功率板第二轮改图落地与验收.md)

---

## 2026-12-12 20:46 | Codex

按用户意见修订[全桥报告](logs/2026-12-12_02_codex_27全桥功率板原理图审查.md)。新板取消 U1/U2，U4 自购且只转 PCB，接口维持原样，最大功率约 200 W。保护与泄放仍为建议。未修改 EDA，原图核验结果仅对应改前版本。[修订日志](logs/2026-12-12_03_codex_全桥改图要求与泄放选值.md)

---

## 2026-12-12 20:32 | Codex

只读审查 `27全桥功率板` P1，默认 BOM 仍将 330 µH 的 U4 指向 1 mH 商品。建议先修正料号、板内泄放和双驱动 DIS 标注，明确自举与保护策略后再定版。U8 的 12、13 脚为 NC。未改图、未检查 PCB、未操作台架。[审查记录及验算](logs/2026-12-12_02_codex_27全桥功率板原理图审查.md)

---

## 2026-12-12 19:52 | Antigravity

- **本次主题**：通过嘉立创EDA API 完成新版 `27boost-buck` 功率板原理图高压改版（`≤100 V / 5 A / fsw = 50 kHz / IRFB4227PBF` + `DIS` 防倒灌分压上拉 + 开尔文走线注释），并将 `PWR-26BB-01~03` 原“12V 漏电 / 0.22V 残压”更正为正常特性。
- **关键改动**：
  - **仓库文档**：查证 TI `UCC21520` 高侧静态电流 $I_{VDDA} \approx 1.0\text{ mA}$ 经自举二极管 `D1 → VDDA → VSSA(S) → 电感 → LV+ → 200Ω 负载` 产生约 `0.22 V` 残压属正常机制；同步更新 `docs/boards/PWR-26BB_26电赛BoostBuck/README.md`、`docs/boards/README.md`、`docs/板卡编号数据库.txt`、`docs/HARDWARE_PROFILES.md`、`.ai/DECISIONS.md` 与 `.ai/STATE.md`。
  - **嘉立创EDA `27boost-buck` 原理图**：替换 19 颗升级器件（`Q1/Q2=C2652`、`D1=C486165`、`C2/C3/C6/C7=C702496`、`C4/C5=C109537`、`C9=C51205`、`C13=C13585`、`R1/R2=C17900`、`R7/R9=C17480`、`R6/R8=C17675`、`R5=C17521`、`R10=C98220` 上拉 `+5V`、`R12=C22809` 下拉 `GND`），`U4` 值改为 `330uH`，核实 `C1/C8` 不加入 BOM；修正死区注释为 `R11` 并添加 `VSSA/VSSB` 开尔文走线与设计参数注释。
- **验证**：原理图全网表引脚逐一核对无误，DRC `0` 错误（仅保留 3 条非阻塞告警：螺丝孔悬空、`U4` 感量标称与原大磁环库编码差异、`DIS` 合并导线重名提示），已执行保存。
- **踩坑记录**：Windows PowerShell 5.1 的 `Invoke-RestMethod -Body $str` 传中文 JSON 会按 Latin-1 发送导致乱码，已改用 `HttpWebRequest` + `UTF8.GetBytes` 修复并回读核验 UTF-8 正常；`bridge-server.mjs` 的 `POST /eda-windows/select` 存在 `ERR_HTTP_HEADERS_SENT` 崩溃 Bug，单窗口时禁止调用该接口。
- **对话归档**：[27boost-buck 原理图升级与 PWR-26BB 状态修正](./logs/2026-12-12_01_antigravity_27boost-buck原理图升级与PWR-26BB状态修正.md)

---

## 2026-12-11 21:26 | Antigravity

- **本次主题**：将误命名的 `F28379D_BOOST_DualDC` 工程安全重命名为 `F28379D_BUCK_DualDC`，补齐 `codex/dm40a-host` 历史协作文档，收口合并至 `main`，清理旧分支并打里程碑标签 `v0.2-79d-buck-hmi-dm40a` 推送至 GitHub `origin`。
- **关键改动**：
  - `git mv firmware/TI_79D/F28379D_BOOST_DualDC firmware/TI_79D/F28379D_BUCK_DualDC`，同步更新 `.project`、`.cproject`、`README.md`、`AGENTS.md`、`docs/HOST_GUI_STYLE_GUIDE.md`、`docs/HARDWARE_PROFILES.md`、`docs/boards/SMP-27AD_27电赛交直流采样板/README.md`、`firmware/README.md`、`目录结构.md` 与 `.ai/DECISIONS.md`。
  - 补全原 `codex/dm40a-host` 分支上的 `.ai/logs/2026-12-10_13_codex_DM40A蓝牙上位机.md`、`HANDOFF` 实机联调记录、`TASKS`（`T-013`）及 `DECISIONS`（`D-015`），无编号冲突。
  - 合并至 `main`，删除历史分支 `79D_BOOST` 与 `codex/dm40a-host`，打标签 `v0.2-79d-buck-hmi-dm40a` 并推送 `main` 与标签到 `origin`。
- **对话归档**：[重命名 BUCK 工程并合并 main 推送上云](./logs/2026-12-11_22_antigravity_重命名BUCK工程并合并main推送上云.md)

---

## 2026-12-11 21:05 | Antigravity

- **本次主题**：将 `host/DM40A/` 同步至 `79D_BOOST` 分支并按 [docs/HOST_GUI_STYLE_GUIDE.md](../docs/HOST_GUI_STYLE_GUIDE.md) 重写 [host/DM40A/DM40A_Control.pyw](../host/DM40A/DM40A_Control.pyw) 图形界面。
- **关键改动**：
  - 保留 `dm40a.py` 全部实机验证通过的 BLE GATT 协议与 `BluetoothJob` 后台异步逻辑，仅全面重构前端 HMI。
  - 同步精密仪器风格：Win32 HiDPI 缩放 + DWM 原生标题栏融色 + 自绘万用表矢量图标 + 深/浅双主题切换 + 自绘圆角语义按钮与蓝牙设备选择器。
  - 增强仪表体验：按测量档位自动切换主题主色（电压天蓝 / 电流琥珀 / 电阻翡翠绿 / 电容频率温度紫 / 过载 `OL` 警示红）、独立 `HOLD / REL / 锁定 / 充电中 / 过载 OL` 胶囊徽章、4 槽等宽统计卡（新增 `峰峰值 P-P`）、带阴影填充与微底色 `AVG` 浮标的 60 秒实时趋势图（保持 `OL` 断口不连线）。
  - 同步更新 `host/README.md` 与 `目录结构.md`。
- **验证**：`py_compile` 通过；模拟读数测试通过；实窗截图验收深色 DCV、深色电阻 `OL` 及浅色 DCI 三态无裁切、无遮挡。实机蓝牙重连待用户双击 `启动_DM40A上位机.bat` 核验。
- **对话归档**：[DM40A 蓝牙上位机精密仪器 HMI 重构](./logs/2026-12-11_21_antigravity_DM40A蓝牙上位机精密仪器HMI重构.md)

---

## 2026-12-11 20:58 | Antigravity

- **本次主题**：按用户要求将精密仪器 HMI 上位机视觉与交互风格写入全仓约束，确保所有 AI 后续生成的上位机风格一致。
- **关键改动**：
  - 新增 [docs/HOST_GUI_STYLE_GUIDE.md](../docs/HOST_GUI_STYLE_GUIDE.md)，明确暗/浅色色板、字体栈、Win32 HiDPI 与 DWM 标题栏融色、四段式仪表布局、自绘组件复用入口（`F28379D_BOOST_DualDC/monitor.pyw`）、明确禁止的反模式清单、防误触发红线与实窗截图自检要求。
  - 更新 [AGENTS.md](../AGENTS.md)（第 2 节目录约定 + 第 4 节第 6 条全仓上位机审美红线）及 [.ai/DECISIONS.md](./DECISIONS.md)（新增 `D-014`）。
- **对话归档**：[固化全仓上位机 HMI 视觉规范](./logs/2026-12-11_20_antigravity_固化全仓上位机HMI视觉规范.md)

---

## 2026-12-11 20:52 | Antigravity

- **本次主题**：按用户审美需求重写 `firmware/TI_79D/F28379D_BOOST_DualDC/monitor.pyw` 图形界面，升级为精密仪器 HMI 视觉体系（零新增外部依赖，保持 `start_monitor.bat` 开箱即用）。
- **关键改动**：
  - 视觉系统：Win32 HiDPI 感知 + DWM 原生深/浅色标题栏融色 + 自绘降压波形矢量窗口图标 + 深色（默认）/浅色双主题一键切换。
  - 控件重绘：自绘 `ModernButton`（语义色：绿启用/蓝应用/红急停/琥珀复位）、`PortSelector`（自定义主题化串口下拉）、`PrecisionSlider`（带滚轮与 `±0.1 V` 步进及快捷电压/占空比预设芯片）、`SparklineChart`（双路实时趋势图 + 闭环目标虚线）、`DutyBar`（占空比进度条）、故障位独立红标徽章。
  - 协议与安全：100% 保持原 `Frame` / `SerialFrames` / `BUCK_PROFILES`（`BUCKDC1/HV1/CL1~4`、`BOOSTDC1/2`）及所有启停/保活/越限/缺样联锁逻辑；预设与微调仅修改本地待设值，点击按钮后才发命令。
- **验证**：`py_compile` 通过；模拟串口自动化测试全部通过；实窗截图核验深色运行态、深色多故障锁存态和浅色开环态均无裁切或错位。本轮未中断当前运行的旧上位机进程，亦未修改固件或向实机发命令。
- **对话归档**：[79D 上位机精密仪器 HMI 界面重构](./logs/2026-12-11_19_antigravity_79D上位机精密仪器HMI界面重构.md)

---

## 2026-12-11 17:58 | Codex

- **本次主题**：将闭环输出过流保护改为标称 `5 A` 连续三样点和 `7 A` 单样点，构建并烧录 `BUCKCL4`。
- **验证**：模拟 ADC/ePWM 验证两档过流、`48 V` 过压和占空比越限。CPU1 Flash 校验通过，`COM18` 连续 8 个 `1000/1000` 窗口，界面与遥测均显示 PWM 关断。KA6003P 面板显示输出关闭、实际 `0.000 V / 0.000 A`。
- **对话归档**：[79D BUCKCL4 电流保护与烧录](./logs/2026-12-11_18_codex_79D_BUCKCL4电流保护与烧录.md)

---

## 2026-12-11 17:45 | Codex

- **本次主题**：按用户要求烧录 `BUCKCL3` 到 CPU1，启动新版上位机并连接 `COM18`。DSLite Flash 校验成功。
- **验证**：8 帧 `BUCKCL3` 均为 `1000/1000`。新版上位机显示占空比 `5.0–80.0%`、已施加 `0.0%`。同一上位机代码用实际帧离线回放 `60 V` 输入，滑块上限为 `45.0 V`。
- **电源状态**：核验时 KA6003P 显示输出关，实际 `0.000 V / 0.000 A`。本轮未启用 PWM 或电源输出，实机带载待测。
- **对话归档**：[79D BUCKCL3 烧录与 45 V 上限核验](./logs/2026-12-11_17_codex_79D_BUCKCL3烧录与45V上限核验.md)

---

## 2026-12-11 17:40 | Codex

- **本次主题**：按用户要求把 `60 V` 输入时的闭环目标上限改为 `45.0 V`，上位机同步识别 `BUCKCL3`。输出软件过压定为约 `48 V`，保留占空比需求超过 `80%` 时的锁存关断。
- **验证**：三种 C2000 构建、实际 C 逻辑的模拟外设保护测试、上位机模拟串口和平均模型通过。镜像 `F28379D_BOOST_60V_CL_45V.out` 已生成。本轮未烧录、未操作 PWM 或 KA6003P。
- **对话归档**：[79D 闭环 45 V 上限及过压核定](./logs/2026-12-11_16_codex_79D闭环45V上限与过压核定.md)

---

## 2026-12-11 17:26 | Codex

- **本次主题**：按用户要求将 `BUCKCL2` 烧录至 `C28xx_CPU1`，启动新版上位机并连接 `COM18`。DSLite 完整校验通过。
- **验证**：连续 8 帧识别为 `BUCKCL2`，各帧 `1000/1000`，关断且无锁存故障。新版上位机显示 `5.0–80.0%`、已施加 `0.0%`。
- **电源状态**：KA6003P 面板核验时显示输出关，实际 `0.000 V / 0.000 A`，设定 `60.00 V / 2.000 A`。本轮未启用 PWM 或电源输出。
- **对话归档**：[79D BUCKCL2 烧录与 80% 上限核验](./logs/2026-12-11_15_codex_79D_BUCKCL2烧录与80上限核验.md)

---

## 2026-12-11 17:20 | Codex

- **本次主题**：用户反馈原闭环测试正常，要求提高过流门限与占空比。`BUCKCL2` 改为 `3 A` 三点、`4 A` 单点锁存，需求超过 `80%` 时关断。
- **验证**：C2000 编译、模拟 ePWM/ADC 的 C 逻辑测试、平均模型和串口界面验证通过。已生成独立镜像 `F28379D_BOOST_60V_CL_3A.out`，本轮未烧录、未操作输出。
- **后续**：确认电感和功率路径额定值、`04` 的电流标定及实机保护，再进行大电流带载。采样保护监测 `04` 负载电流。
- **对话归档**：[79D 闭环两档过流与占空比保护](./logs/2026-12-11_14_codex_79D闭环过流与占空比保护.md)

---

## 2026-12-11 17:03 | Codex

- **本次主题**：按用户要求烧录 `BUCKCL1`，并用新版上位机连接 `COM18`。DSLite 仅擦除所需扇区，CPU1 Flash 校验成功。
- **验证**：8 个连续窗口均获得 `1000/1000` 个样点，固件关断、占空比 `0.0%`、故障掩码 `0`。目标电压滑块显示 `30.0 V`，在低输入下显示「等待有效输入电压」并禁用。
- **电源状态**：KA6003P 前后实际输出回读 `0.00 V / 0.000 A`，当前设定回读 `60.00 V / 0.200 A`。未改电源设置、未发送 PWM 或电源输出启用命令。
- **对话归档**：[79D 闭环烧录与滑块核验](./logs/2026-12-11_13_codex_79D闭环烧录与滑块核验.md)

---

## 2026-12-11 16:56 | Codex

- **本次主题**：按用户指定的配色和布局更新 `monitor.pyw`。顶部继续使用原串口控制，输入、输出以大字显示电压、电流估算和 `V × I` 功率估算。`BUCKCL1` 下滑块按最新 `Vin` 动态限定目标，保留启用和应用按钮。
- **验证**：模拟串口和窗口渲染检查通过。本轮仅修改上位机和工程文档，未烧录或操作台架。
- **对话归档**：[79D 上位机大字仪表与电压滑块](./logs/2026-12-11_12_codex_79D上位机仪表与调压滑块.md)

---

## 2026-12-11 16:45 | Codex

- **本次主题**：在 `79D_BOOST` 完成 `60 V → 30 V` Buck 电压闭环，沿用已复核的双路标定、高压保护和手动启停。上位机按 `BUCKCL1` 遥测自动显示调压控件。
- **验证**：三种 CPU1 Flash 构建、模拟串口和平均模型均通过。独立闭环镜像名称为 `F28379D_BOOST_60V_CL.out`，本轮未烧录、未操作 KA6003P、未发送 PWM 启用命令。
- **后续**：用户回来后恢复功率板接线，先复核默认关断，再安排带载阶跃和高压瞬态测试。
- **对话归档**：[79D Buck 电压闭环固件](./logs/2026-12-11_11_codex_79D_Buck电压闭环固件.md)

---

## 2026-12-11 16:41 | Antigravity

- **本次主题**：按用户反馈登记两块辅助电源板 `PSU-26V14-01`、`PSU-26V15-01` 的硬件故障档案。
- **故障记录**：两板标称 `+12V`（`GND2` 域）电源均存在异常输出约 `16V` 的问题，已统一标记为**故障停用（先勿使用）**，待后续排查维修。同步更新了 `PSU-26V14` / `PSU-26V15` 单板 README、`docs/boards/README.md`、`docs/板卡编号数据库.txt` 与 `docs/HARDWARE_PROFILES.md` 上电检查清单。
- **注意**：工作区中 `firmware/TI_79D/F28379D_BOOST_DualDC/` 的既有未提交修改原样保留，未纳入本次提交。
- **对话归档**：[登记辅助电源 12V 输出 16V 异常档案](./logs/2026-12-11_10_antigravity_登记辅助电源12V输出16V异常档案.md)

---

## 2026-12-11 12:14 | Codex

- **本次主题**：用户要求写入标定并烧录高压版。沿用两路已复核的电压系数，使用 `BUCK_60V_BENCH` 构建 `F28379D_BOOST_60V.out`，通过 XDS100v2 烧录 CPU1 并完成 Flash 校验。
- **验证**：`COM18` 上位机识别高压配置，采样 `1000/1000`，PWM 关断、占空比 `0.0%`。KA6003P 输出关闭。首次连接报 `-2131`，待 MCU 恢复遥测后重试成功。
- **对话归档**：[79D 60 V 固件烧录](./logs/2026-12-11_09_codex_79D_Buck60V固件烧录.md)

---

## 2026-12-11 12:06 | Codex

- **本次主题**：使用用户接好的独立夹具，用 KA6003P 和 DM3068 复核 `03/J21`、`04/J3` 在 `30、45、60 V` 的直流读数。重接表笔后通过低压检查并完成三点复核，电源确认关闭。
- **结果**：`03` 最大偏差 `10.6 mV`，`04` 最大偏差 `7.5 mV`。当前功率板主回路断开。上位机两路统一显示「电流估算」及 ADC 均值，语法及模拟帧验证通过。
- **对话归档**：[79D 三点高压采样复核与上位机显示](./logs/2026-12-11_08_codex_79D高压采样复核与电流估算显示.md)

---

## 2026-12-11 | Codex

- **本次主题**：用户指定 `60 V → 30 V`，确认 `200 Ω / 500 W`、MOSFET 和电解 `100 V`、C4 耐压高于 `100 V`。当前未给功率板施加 `60 V`。
- **进展与待办**：默认 CCS 构建、60 V 编译条件及上位机协议已检查。用户提到的既有 `60 V` 双路标定应来自 STM32，需以本台 F28379D `03/J21` 和 `04/J3` 实测复核高压区间。待独立采样接线确认及安排功率级开关尖峰测量。
- **对话归档**：[79D Buck 60 V 测试准备](./logs/2026-12-11_07_codex_79D_Buck60V测试准备.md)

---

## 2026-12-11 11:42 | Codex

- **本次主题**：使用 KA6003P `20 V / 0.200 A`、`200 Ω` 负载，正式固件经串口从 `20%` 启用并短时调到 `50%`。
- **结果**：`20%` 平均 `3.879 V`，`50%` 平均 `9.512 V`，最高 `9.513 V`。停机后确认 KA6003P 输出关闭、MCU 关断无故障，`Vout` 回到约 `0.22 V`。
- **对话归档**：[79D Buck 20 V 带载实测](./logs/2026-12-11_06_codex_79D_Buck_20V带载实测.md)

---

## 2026-12-11 11:38 | Codex

- **本次主题**：用户换辅助电源确认驱动 `12 V`，已完成 `8 V / 0.200 A` 输入、`200 Ω` 负载的短时联调。
- **结果**：`30%` 输出 `2.354 V`，`50%` 输出 `3.893 V`，均无故障。停止后回到 `0.218 V` 关断基线，KA6003P 已关闭并恢复 `20.00 V / 0.200 A`，上位机重新连接 `COM18`。
- **对话归档**：[79D Buck 低压带载实测](./logs/2026-12-11_05_codex_79D_Buck低压带载实测.md)

---

## 2026-12-11 | Codex

- **本次主题**：用户接回功率板控制线、驱动供电和负载，并拆除示波器探头，要求对 KA6003P 主回路做低压测试。
- **预检**：KA6003P 设定 `20.00 V / 0.200 A` 且输出关闭，MCU 报告关断，`Vin ≈ 0.014 V`，`Vout ≈ 0.23 V`。用户用万用表报告约 `0.2 V` 差异、`DIS = 3.3 V`、标称 `12V` 驱动实测约 `16 V`。保持主电源关闭，待校正驱动至约 `12 V`。
- **对话归档**：[79D 功率板上电预检](./logs/2026-12-11_04_codex_79D功率板上电预检.md)

---

## 2026-12-11 11:18 | Codex

- **本次主题**：KA6003P 保持关闭，驱动 `12V` 断开且 `PH/PL/DIS` 仅接 DHO804。用 RAM 临时程序复用 Buck PWM 和启停代码。探头固定后复测 `30%`、`50%` 和关断全部完成。
- **结果**：两档 PWM 均约 `100 kHz`，两边沿死区约 `0.51 µs`，运行 `DIS ≈ 0 V`，关断 `DIS ≈ 3.21 V`。已恢复原 Flash 固件和 COM18，上位机报告关断且故障掩码为 `0`。
- **对话归档**：[79D 无主电源 MCU 波形复测](./logs/2026-12-11_03_codex_79D无主电源波形复测.md)

---

## 2026-12-11 11:04 | Codex

- **本次主题**：用户确认功率板驱动 `12V` 尚未接，要求实测上位机启停、占空比和 `PH/PL/DIS` 波形。已在实机验证低输入电压联锁和故障复位。
- **当前条件**：KA6003P 输出关闭，MCU 读 `Vin ≈ 0.014 V`，正常启用需要 `5–24 V`。DHO804 截图连接正常，尚待接探头和确定本次测试输入来源。
- **对话归档**：[79D Buck 控制和死区联调](./logs/2026-12-11_02_codex_79D_Buck控制与死区联调.md)

---

## 2026-12-11 10:57 | Codex

- **本次主题**：完善 Buck 开环上位机。显示实测输入和输出电压、输出电流估值、MCU 目标和已施加占空比及固定配置，保留手动启停、调占空比和故障复位。
- **验证**：模拟串口覆盖控制和超时。新版图形窗口已打开在 `COM18`，实机只读测试收到完整窗口和 Buck 关断状态。控制命令和 PWM 波形仍待实机验证。
- **对话归档**：[79D Buck 上位机控制与参数显示](./logs/2026-12-11_01_codex_79D_Buck上位机控制.md)

---

## 2026-12-10 23:32 | Codex

- **本次主题**：用户确认驱动 `12V` 已断开，要求编译后直接烧录。`8eaaf82` 对应的 Buck 固件已烧录到 CPU1，DSLite 校验通过。
- **验证**：`COM18` 连续收到 12 个完整 `BUCKDC1` 窗口，均报告关断、占空比为 `0` 且无故障。实机串口命令、`DIS` 与 PWM 波形待验证。
- **对话归档**：[79D Buck 开环固件烧录](./logs/2026-12-10_20_codex_79D_Buck烧录.md)

---

## 2026-12-10 23:29 | Codex

- **本次主题**：用户确认 `04` 负载回流修正并选择 Buck 开环，已登记接线。`20 V` 输入、`200 Ω` 负载时，`50%` 对应理想 `10 V / 50 mA`，`80%` 对应理想 `16 V / 80 mA`。
- **实现与验证**：`buck.c` 接管 PWM 和关断，`main.c` 接入 ADC 保护与 `BUCKDC1`，`monitor.pyw` 提供手动启停、占空比与故障信息。CCS 全量构建 0 错误、0 警告，Tk 模拟串口通过。
- **待实测**：本轮未烧录或上电。先验证 `PH/PL` 极性和死区、`DIS` 复位关断及串口。补齐 `03` 回流、`04` 电流标定、`5V/12V` 接法、回灌和负载功率检查。
- **对话归档**：[79D Buck 开环联调和目标电压估算](./logs/2026-12-10_19_codex_79D_Buck开环联调.md)

---

## 2026-12-10 23:12 | Codex

- **本次主题**：`KA6003P` 调至 `20.00 V / 0.200 A`，`COM7` 回读确认输出关闭。用户确认功率板未上电、驱动 `12V` 未接。
- **采样核对**：采样板 `IOUT` 和电压输入负端同网。两者同接功率板回线时，`I IN` 需接回线另一侧，实际连接待复核。对 `04`，负载负端应进 `I IN`，`IOUT` 应回 `VOUT−`。
- **对话归档**：[KA6003P 设定与低端电流回路核对](./logs/2026-12-10_18_codex_KA6003P设定与低端电流核对.md)

---

## 2026-12-10 23:08 | Codex

- **本次主题**：登记 `KA6003P+ → VIN+`、`03 I+ → VIN−`、`04 I+ → VOUT−`。按归档板图核对 `VIN` 为 `U3/HV`、`VOUT` 为 `U5/LV`，当前端口方向对应 Buck。
- **待补录**：确认目标工作模式，登记两路 `I−`、逻辑 `5V` 和驱动 `12V` 的端子与上电状态，以及 `KA6003P` 的设定值和限流。
- **对话归档**：[登记 VIN/VOUT 端口和电流极性](./logs/2026-12-10_17_codex_79D功率板端口与电流极性.md)

---

## 2026-12-10 23:03 | Codex

- **本次主题**：登记 Boost 两侧电压测点及低端电流、`U1/U2` 短接、学生稳压电源与 `KA6003P` 供电分工，以及断开的空开和 `200 Ω` 负载。
- **待补录**：主电源接入端子的实际丝印、两路低端电流的正负端、功率板 `5V/12V` 接线与上电状态，以及 `KA6003P` 设定值和限流。
- **对话归档**：[登记低端电流和主回路接线](./logs/2026-12-10_16_codex_79D_BOOST低端采样与主回路接线.md)

---

## 2026-12-10 22:53 | Codex

- **本次主题**：登记 `SMP-27AD-03` 采 Boost 输入侧、`SMP-27AD-04` 采输出侧，用户已确认两路电流输入接好。
- **待补录**：两路电压测点的具体端子、电流通路串接的端子及正方向，功率板辅助供电、主电源、限流、输出负载和当前供电状态。
- **对话归档**：[登记 Boost 输入侧和输出侧采样](./logs/2026-12-10_15_codex_79D_BOOST输入输出采样接线.md)

---

## 2026-12-10 22:50 | Codex

- **本次主题**：在 `79D_BOOST` 的硬件档案登记 `PWR-26BB-01` 的四根控制线。驱动 `12V` 及主回路由用户确认为未上电。
- **待补录**：功率板各路供电的物理接线、负载及采样测点，随后核对 `DIS` 复位状态、PWM 死区与 `12V` 回灌。
- **对话归档**：[登记 PWR-26BB-01 控制线](./logs/2026-12-10_14_codex_PWR-26BB-01控制接线登记.md)

---

## 2026-12-10 18:32 | Codex（从 `codex/dm40a-host` 合入）

- **本次主题**：新建 `host/DM40A` 蓝牙万用表上位机，沿用通用仪器包的 Tkinter 深色界面和独立图形进程启动规则。
- **联调结果**：用户反馈万用表开机但窗口找不到设备。改为在 BLE 扫描期间逐条识别广播，新版从 BAT 自动连接，窗口显示直流电压 `0.0004 V` 并绘制趋势。终端实测还收到连续 8 帧电阻开路 `OL`。
- **对话归档**：[DM40A 蓝牙上位机](./logs/2026-12-10_13_codex_DM40A蓝牙上位机.md)

---

## 2026-12-10 18:04 | Codex

- **本次主题**：修改 79D 上位机 BAT 启动方式，用户同时确认板载两灯正常。
- **验证**：新版 BAT 启动 `pythonw.exe` 窗口后，启动 CMD 正常退出；图形窗口保持运行。规范写入 `AGENTS.md`。
- **对话归档**：[上位机 BAT 启动后关闭 CMD](./logs/2026-12-10_12_codex_79D上位机BAT启动后关闭CMD.md)

---

## 2026-12-10 17:59 | Codex

- **本次主题**：给 `79D_BOOST` 实现蓝色运行灯和红色采样故障灯，将规则登记为 `D-007` 并写入 `AGENTS.md`。
- **验证**：CCS 编译和 DSLite 烧录校验通过，上位机已重新收到完整采样窗口。灯光节拍与故障状态待现场观察。
- **对话归档**：[MCU-79D 板载运行灯与故障灯](./logs/2026-12-10_11_codex_79D运行灯与故障灯.md)

---

## 2026-12-10 17:50 | Codex

- **本次主题**：按用户要求重新烧录 `d8025f0` 对应的 79D 双路标定固件。
- **验证**：DSLite 烧录校验通过，CPU1 已启动，`COM18` 连续收到 5 个完整的 `BOOSTDC2` 采样窗口。
- **对话归档**：[79D 标定固件重新烧录](./logs/2026-12-10_10_codex_79D标定固件重新烧录.md)

---

## 2026-12-10 17:45 | Codex

- **本次主题**：为 `SMP-27AD-03/J21` 和 `SMP-27AD-04/J3` 做 KA6003P 多点电压标定，分别写入 MCU 的电压换算系数。
- **验证**：CCS 构建和 CPU1 Flash 校验通过。8 个拟合点用 DM3068 实测作为参考，烧录后在另外 7 个设定点核对 `COM18` 的 `BOOSTDC2`，最大绝对偏差 `03` 为 `2.496 mV`、`04` 为 `3.174 mV`。
- **结束状态**：KA6003P 已恢复 `7.50 V / 0.200 A`、输出关闭。用户按 Esc 停止了上位机桌面操作，原窗口处于断开串口状态。
- **对话归档**：[79D_BOOST 双路电压标定](./logs/2026-12-10_09_codex_79D_BOOST双路电压标定.md)

---

## 2026-12-10 17:31 | Codex

- **本次主题**：已将 `ec4d4ce` 对应的双路采样固件烧录至 `MCU-79D-01` 的 CPU1，烧录后校验成功，上位机保持 `COM18` 连接。
- **同源实测**：`03/J21` 平均 `7.498067 V`，`04/J3` 平均 `7.523285 V`。40 个窗口无缺点，`04` 高 `25.218 mV`，ADC 窗口内峰峰值波动更大。
- **后续核对**：复查参考地与供电回流，复核 `03` 的旧拟合和 `04` 的标称换算，确定 `04` 波动来源。
- **对话归档**：[79D_BOOST 烧录与双路电压实测](./logs/2026-12-10_08_codex_79D_BOOST烧录与双路电压实测.md)

---

## 2026-12-10 17:27 | Codex

- **本次主题**：新增 [F28379D_BOOST_DualDC](../firmware/TI_79D/F28379D_BOOST_DualDC/README.md) 双路直流采样固件与工程内上位机，位于 `79D_BOOST` 分支。
- **验证**：CCS `CPU1_LAUNCHXL_FLASH` 全量构建 0 错误、0 警告。Tk/pyserial 回环验证通过。已识别 XDS100 使用 `COM18`，待烧录后验证真实遥测。
- **下一步**：先核对供电回流和 ADC 参考地，再上板。03 板采用原 `J21` 拟合作参考，04 板采用标称分压估算，两路均需实测复核。
- **对话归档**：[开发 79D_BOOST 双路采样与上位机](./logs/2026-12-10_07_codex_79D_BOOST双路采样与上位机.md)

---

## 2026-12-10 17:11 | Codex

- **本次主题**：在 `79D_BOOST` 建立[实物接线记录模板](../docs/HARDWARE_WIRING_TEMPLATE.md)，登记[当前台架](../docs/HARDWARE_PROFILES.md)。
- **实物要点**：`SMP-27AD-03/04` 均为 DC 模式，分别接 `J21/J3`，当前并测 `KA6003P` 输出。两路电流采样输入及 Boost 功率回路未接。
- **核对结果**：`J21-5/7` 的信号为 `ADCIND2/3`。现有固件仍对 `J3` 使用 AC 算法，实机电源端子与 ADC 参考地关系待核对。
- **对话归档**：[登记 79D_BOOST 接线与统一模板](./logs/2026-12-10_06_codex_登记79D_BOOST接线与模板.md)

---

## 2026-12-10 16:44 | Codex

- **本次主题**：按用户要求创建并切换到本地分支 `79D_BOOST`，基线为 `main` 的 `aa2b4af`。
- **下一步**：用户将提供当前实物接线。收到后按对应板卡档案核对并更新 `docs/HARDWARE_PROFILES.md`。
- **对话归档**：[创建 79D_BOOST 分支](./logs/2026-12-10_05_codex_创建79D_BOOST分支.md)

---

## 2026-12-10 16:29 | Antigravity（Gemini） → 新会话主领 AI

- **本次主题**：完成 GitHub 私有仓库首次上云备份（`v0.1-baseline`）并固化 SSH-443 稳定推送配置
- **关联分支 / 提交**：`main`（已跟踪 `origin/main`，标签 `v0.1-baseline` 已推送至 `git@github.com:hmgdfcjh/27DS.git`）
- **完成内容**：
  - 生成专属密钥 `~/.ssh/github_27ds`，配置 `~/.ssh/config` 走 `ssh.github.com:443`，并将全局 `core.sshCommand` 设为 `C:/Windows/System32/OpenSSH/ssh.exe`（规避 Clash TUN 下 HTTPS `schannel` 握手失败及 Git 自带 MSYS2 SSH 断连问题）。
  - 核验远端 `main` 与 `v0.1-baseline` 全部推送到位，更新 `DECISIONS.md`（`D-002`）与 `STATE.md`。
- **交接给下一棒的动作**：
  - 用户将新开对话说明当前桌面接线与首个课题；接手后请先核对 `docs/boards/` 对应原理图并更新 `docs/HARDWARE_PROFILES.md`，确认无误再从 `main` 切新分支开工。

---

## 2026-12-10 15:58 | Antigravity（Gemini）+ DeepSeek CLI → 待接手 AI

- **本次主题**：完成 T-005 冗余大文件清理、精准 `.gitignore` 升级、DeepSeek CLI 批量盘点及 `host/`、`firmware/` 分批基线提交
- **关联分支 / 提交**：`main`（基线 `7147dc4`，本轮新增两笔软件基线提交）
- **对话归档**：
  - [2026-12-10_03_deepseek_T005批量盘点仪器包与固件工程.md](./logs/2026-12-10_03_deepseek_T005批量盘点仪器包与固件工程.md)（DeepSeek CLI 自动归档）
  - [2026-12-10_04_antigravity_T005软件工程与仪器控制包整理入库.md](./logs/2026-12-10_04_antigravity_T005软件工程与仪器控制包整理入库.md)
- **完成内容**：
  - 经用户确认清理 3 个历史备份 ZIP（70.2 MB）、`PM98系列通用通讯软件`（72.4 MB）、旧 `.codegraph/` / `.omo/`（17+ MB）及两处空 `.agents/` 目录。
  - 升级 `.gitignore` 与 `.gitattributes`，避开 `Debug/` 在 Windows 大小写不敏感下误忽略 `PFC_SinglePhaseACDC_F407VG/SYSTEM/DEBUG/serial_debug.c/.h` 的坑（使用 `!**/SYSTEM/DEBUG/**` 放行）。
  - 实战调用 `scripts/dispatch-agent.ps1 -Agent deepseek` 批量盘点 4 个仪器控制包与 11 个固件工程，审核编写 [host/README.md](../host/README.md) 与 [firmware/README.md](../firmware/README.md)，并同步更新 [目录结构.md](../目录结构.md)。
  - 分两笔提交建立干净软件基线（Commit A：`host/` + 规则；Commit B：`firmware/` + 文档与交接）。
- **关键提醒 / 踩坑预防**：
  - `firmware/ST_F4/` 中有 3 个参考工程与当前库存 `MCU-26F4`（100P F407VE/VG）封装不匹配：`INV3PH_BigBoard_F407ZG`（144P）、`PFC_SINV_V5_F401CCU6`（48P）、`INV3PH_SourceV4_F401CCU6`（48P），切勿误直接烧录。
  - `PFC_InverterBoardV3_F407VE` 虽然名字含 `InverterBoard`，实为单级 PFC 固件，不要当逆变器使用；PFC 主线参考 `PFC_RectifierV4_F407VE`。
  - `host/` 下 4 个仪器控制包全部零第三方依赖（纯 Python 标准库），注意 `DM3068` 为 TCP 独占连接、`PM9200` 须在面板设“通讯方式=USB”。
- **交接给下一棒的动作**：
  - 全部初期基建（`T-001` ~ `T-005`）收官！等待用户指定首个实战课题与桌面接线后，更新 `docs/HARDWARE_PROFILES.md` 并切新分支开展开发。

---

## 2026-12-10 12:50 | Antigravity（Gemini） → 待接手 AI

- **本次主题**：打通 DeepSeekHarness CLI 端到端自动归档闭环，并将目录结构文件升级为 `目录结构.md`
- **关联分支 / 提交**：`main`（基线 `a32c546`）
- **对话归档**：[2026-12-10_02_deepseek_DSH_CLI闭环验证.md](./logs/2026-12-10_02_deepseek_DSH_CLI闭环验证.md)（脚本自动生成）
- **完成内容**：
  - 将 `目录结构.txt` 升级为 [目录结构.md](../目录结构.md)（仅列详细目录，不列文件），同步更新 [AGENTS.md](../AGENTS.md) 维护铁律。
  - 查明 DSH CLI 报 `401 invalid key (****581b)` 根因：`~/.dsh/profiles/headless/cordis.patch.yml` 开启了本地凭据库（`credentials`），其残留旧 Key 覆盖了 Windows 环境变量 `DEEPSEEK_API_KEY`。
  - 在 [scripts/dispatch-agent.ps1](../scripts/dispatch-agent.ps1) 中固化临时 `--patch`（禁用 `authorization`、`credentials`、`llm-deepseek-account`，强制 `agent-default-model` 走 `provider: deepseek-official` + `model: deepseek-flash`），端到端实测通过（10.6s，退出码 `0`）。
- **交接给下一棒的动作**：
  - 协作基建与双 CLI 调度（Codex + DeepSeek）已 100% 打通；下一步进入 **T-005** 盘点并纳入 `host/` 与 `firmware/` 既有工程。

---

## 2026-12-10 12:40 | Antigravity（Gemini） → 待接手 AI

- **本次主题**：完成 T-003 全量硬件板卡编号、28 份原理图/PCB 归档与 `docs/板卡编号数据库.txt` 生成；复测 DSH CLI
- **关联分支 / 提交**：`main`（基线 `309cf77`，本轮仅提交 T-003 硬件档案与 `.ai/` 状态文档）
- **对话归档**：[2026-12-10_01_antigravity_硬件板卡建档编号与数据库生成.md](./logs/2026-12-10_01_antigravity_硬件板卡建档编号与数据库生成.md)
- **完成内容**：
  - 确立并固化二段式板卡编号规则 `D-004`（`<类别>-<型号>-<实体序号>`：`MCU` / `SMP` / `PWR` / `PSU`）。
  - 在 `docs/boards/` 建立 15 个型号目录，完整归档 28 份原理图/PCB/官方手册 PDF（含补齐的三相逆变资料），为全部 15 个型号编写含实体台账的 `README.md`。
  - 生成纯文本资产总账 [docs/板卡编号数据库.txt](../docs/板卡编号数据库.txt)（4 大类 / 15 型号 / 33 块实体单板），同步更新 [docs/boards/README.md](../docs/boards/README.md) 与 [docs/HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md)（保持“当前未接线”，补全隔离地与已知缺陷安全红线）。
- **关键提醒 / 踩坑记录**：
  - **工作区有意保留的未提交文件**：用户已放入 `host/`（`DHO804` / `DM3068` / `KA6003P` / `PM9200` 四个控制包）、`firmware/ST_F4/`、`firmware/TI_79D/`、`firmware/ST_G4/` 和根目录 `目录结构.txt`，本轮未触碰未提交，接手 AI 切勿误删或盲目 `git add .` 全部塞入杂项。
  - **DSH CLI 复测结论**：用户在 DSH 桌面端填写的 API Key 不会被 `dsh headless` 读取（因官方 `headless` 默认禁用了 `credentials-local`），直接运行仍报 `ACCOUNT_SIGN_IN_REQUIRED`；需将 Key 设置为 Windows 环境变量 `DEEPSEEK_API_KEY` 方可在命令行无界面调用。
  - **硬件安全红线**：`GND1`（3.3V/5V/±15V）与 `GND2`（12V）严禁误短接；`PSU-25-02` 仅支持 DC 严禁接 AC；`PWR-26BB-01~03` 有 12V 向功率回路漏电已知缺陷。
- **交接给下一棒的动作**：
  - 开展 **T-005**：盘点 `host/` 4 个仪器控制包与 `firmware/ST_F4`、`firmware/TI_79D`，核对 `.gitignore` 并提交规范化软件基线；或根据用户后续提供的实物接线更新 `docs/HARDWARE_PROFILES.md`。

---

## 2026-12-08 21:21 | Antigravity（Gemini） → 待接手 AI

- **本次主题**：完成 T-004 双 CLI 实测、定位 Windows 沙盒/鉴权坑并交付统一调度脚本 `scripts/dispatch-agent.ps1`
- **关联分支 / 提交**：`main`（基线 `a03d3be`，本轮提交调度脚本与状态文档）
- **对话归档**：
  - [2026-12-08_04_codex_CLI调度闭环验证.md](./logs/2026-12-08_04_codex_CLI调度闭环验证.md)（脚本自动生成）
  - [2026-12-08_05_antigravity_CLI调度脚本开发与闭环验证.md](./logs/2026-12-08_05_antigravity_CLI调度脚本开发与闭环验证.md)
- **完成内容**：
  - 实测 `codex exec` 与 `dsh headless` 并排查两处 Windows 实测坑。
  - 编写统一调度脚本 [scripts/dispatch-agent.ps1](../scripts/dispatch-agent.ps1)（UTF-8 BOM 保存，兼容 PowerShell 5.1 中文解析）与 [scripts/README.md](../scripts/README.md)。
  - 端到端执行 `dispatch-agent.ps1 -Agent codex -Mode read-only`，退出码 `0`（耗时 26.7s），成功在 `.ai/logs/` 自动按序号归档。
- **关键踩坑记录（务必留存）**：
  1. **Codex CLI 挂起根因与解法**：用户 `~/.codex/config.toml` 中启用了桌面端 MCP（`node_repl`）和 `[windows] sandbox = "elevated"`；在非交互 CLI 下直接运行会因等待桌面提权沙盒助手而无限挂起。解法：固定使用 `--ignore-user-config -c 'windows.sandbox="unelevated"'`，既复用登录态又走官方非提权沙盒，20~40s 稳定返回。
  2. **DeepSeekHarness CLI 鉴权机制**：`dsh.cmd headless`（`0.2.2-rc.5`）的默认配置中明确将 `deepseek-account` 与 `credentials-local` 设为 `disabled: true`，因此不会复用桌面端登录，直接调用报 `ACCOUNT_SIGN_IN_REQUIRED`。如需 CLI 无界面调度 DSH，须设置环境变量 `DEEPSEEK_API_KEY`；若不配 API Key，仍可正常在 DSH 桌面端对话接力。
  3. **PowerShell 5.1 编码与转义坑**：`.ps1` 文件含中文字符串必须以 **UTF-8 with BOM** 保存（`.md` 文件保持 UTF-8 无 BOM），管道传中文给原生 CLI 需将 `$OutputEncoding` 与 `[Console]::OutputEncoding` 设为 UTF-8。
- **交接给下一棒的动作**：
  - 用户提供首批主控板/采样板/功率板编号、原理图及当前桌面接线，推进 **T-003**；同时决定是否为 DSH 配置 `DEEPSEEK_API_KEY`。

---

## 2026-12-08 21:07 | Codex → Antigravity

- 用户在 Codex 中仅输入“继续”。从磁盘读取 `STATE.md`、`TASKS.md`、`DECISIONS.md`、`HANDOFF.md` 与 `HARDWARE_PROFILES.md` 后，确认项目目标、目录分工、硬件登记状态、待验证项与下一步。接手时 `main` 位于 `2d407fd`，Git 工作区及暂存区均干净。
- Codex 侧通过，T-002 两端验真完成。硬件档案仍待登记。此次只回写交接文档和日志，CLI 任务调用及自动归档留待 T-004 实测。
- 下一棒由 Antigravity 接手 T-004。用户确认后，使用上轮记录中的绝对路径分别运行 `dsh headless` 与 `codex exec` 的最小只读任务，核对退出码与输出，再编写调度脚本并验证归档。
- [Codex 对话归档](./logs/2026-12-08_03_codex_接力验真.md)

---

## 2026-12-08 21:05 | DeepSeekHarness（DeepSeek） → 待接手 AI

- **本次主题**：接力验真（仅输入“继续”接手）+ 双 CLI 路径确认
- **关联分支 / 提交**：`main`（基线 `f5d5298`，本轮为文档回写提交）
- **对话归档**：[2026-12-08_02_deepseek_接力验真与双CLI路径确认.md](./logs/2026-12-08_02_deepseek_接力验真与双CLI路径确认.md)
- **完成内容**：
  - 按规则重读 `STATE.md` / `TASKS.md` / `DECISIONS.md` / `HARDWARE_PROFILES.md` 并核对 `git status`（干净、仅基线提交）后接手，读出结论与 `STATE.md` 一致：目标=搭好多 Agent 协作底座并互验接手；硬件=待登记；待验证=双 AI 验真 + CLI 路径；下一步=验真→板卡建档→首个固件工程。
  - **解除 T-004 的关键阻塞**：实测确认两套 CLI 均已安装、只是不在 `PATH`：
    | 工具 | 可执行文件 | 版本 | 派活方式 |
    | :--- | :--- | :--- | :--- |
    | DeepSeekHarness | `%LOCALAPPDATA%\Programs\DeepSeek Harness\resources\runtime\cli\bin\dsh.cmd` | `0.2.2-rc.5`（GUI 版 44.7.0） | `dsh headless "<task>"` |
    | Codex | `%USERPROFILE%\.codex\plugins\.plugin-appserver\codex.exe` | `codex-cli 0.166.0-alpha.6` | `codex exec "<prompt>"` |
  - 补充环境事实：`node`/`npm`/`git` 可用；**全局 `pnpm` 缺失**，DSH 自带 `pnpm 11.28.5`（`resources/runtime/versions.json`），脚本里须用受管路径。
- **关键提醒 / 踩坑预防**：
  - 调用 `codex.exe` 时 stderr 必然出现两条 `WARNING: ... 拒绝访问 (os error 5)`（清理 `~/.codex/tmp` 陈旧 arg0 目录、创建 PATH 别名失败），**命令本身正常**（`--version`/`--help` 均正常返回）。以后写调度脚本要按“WARNING 非失败”处理，避免误判为崩溃。
  - DSH 的 `dsh` 尚未 install 到用户 `PATH`（其 `command-path.ps1` 提供该能力），脚本请用绝对路径，勿假定 `dsh` 可直接调用。
  - 本轮**未**改动任何代码、`docs/boards/`、`docs/HARDWARE_PROFILES.md`、`DECISIONS.md`，也未实际执行 `codex exec` / `dsh headless` 完整任务（会真实消耗额度），留待用户确认后跑最小闭环。
- **交接给下一棒的动作**：
  - Codex：请在同一目录新开会话仅输入“继续”，完成 T-002 的另一半验真，核对本条目与 `STATE.md` 是否一致后回写结论。
  - 主领 AI（Antigravity）：据上表编写统一 CLI 调度脚本（`dsh headless` / `codex exec`），并自动把输出归档到 `.ai/logs/YYYY-MM-DD_NN_<agent>_<主题>.md`。
  - 用户：提供首个桌面平台的主控/采样/功率板编号与接线，推进 T-003。

---

## 2026-12-08 21:00 | Antigravity（Gemini） → 待接手 AI

- **本次主题**：27电赛多 Agent 协作工程初始化
- **关联分支 / 提交**：`main`（Initial commit）
- **对话归档**：[2026-12-08_01_antigravity_工程架构与多Agent协作初始化.md](./logs/2026-12-08_01_antigravity_工程架构与多Agent协作初始化.md)
- **完成内容**：
  - 确立三 AI 分工（Antigravity 主领、Codex 写核心代码、DeepSeek 做批量重复任务）与单目录本地 Git 协作规范。
  - 建立目录结构：`.ai/`（含 `logs/`）、`docs/boards/`、`docs/ref/`、`firmware/`、`host/`。
  - 编写 `AGENTS.md`、`.gitignore`、4 个交接文件及 `docs/HARDWARE_PROFILES.md` 实时接线模板。
  - 初始化本地 Git 仓库（`user.name=hmg`，`user.email=hmg@27ds.local`，默认分支 `main`）。
- **关键提醒 / 踩坑预防**：
  - 原目录 `.AI` 已重命名为小写 `.ai`，以防 Windows/Git 大小写不一致；参考 PDF 已移至 `docs/ref/多agent方案.pdf`。
  - 当前系统 `PATH` 中尚未检测到 `codex` / `deepseek` CLI 命令，后续编写统一 CLI 调度脚本前需先确认安装路径。
  - 当前暂不上云（未配 GitHub remote），也暂不使用 `git worktree`。
- **交接给下一棒的动作**：
  - 如果你是 Codex 或 DeepSeekHarness 正在做**首次接力验真**：请简述你读取到的项目目标、目录分工、待验证项以及下一步建议，不要随意修改现有文件。
