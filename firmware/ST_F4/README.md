# ST_F4 —— STM32F4 单拓扑工程库

从 `J:\27电赛\26电赛` 与 `J:\27电赛\27电赛采样板V1.0校准` 中批量解构、筛选而来的 **STM32F4 单拓扑** 工程集合。
只收录"一个工程只做一种功率变换"的项；级联/整合工程（如 PFC 接 DC-三相AC）全部剔除。

- 扫描范围：47 个最小可编译单元（含嵌套子工程）
- 去重后：22 个唯一工程（按源码内容 SHA256 聚类）
- **最终收录：10 个工程，381.1 MB / 3146 个文件**
- 目录名全 ASCII；工程内部原有中文文件名 **保留未改**（共 25 个，均为文档/备份/Keil 用户布局，不参与编译）

---

## 目录结构

```
ST_F4\
├─ 1_BOOST\        BOOST 升压
├─ 2_BUCK\         BUCK 降压
├─ 3_DC_1PH_AC\    DC → 单相AC（本批未发现，空）
├─ 4_PFC\          单相有源整流 / PFC
├─ 5_DC_3PH_AC\    DC → 三相AC 逆变
├─ 6_AC_3PH_DC\    三相AC → DC（预留，空）
├─ _selection_manifest.csv   47 个单元逐条判定表
└─ README.md                  本文件
```

## 收录明细

| 分类 | 工程目录 | 原文件夹 | MCU | 拓扑 | 置信度 |
|---|---|---|---|---|---|
| 1_BOOST | `BOOST_DCDC_F407VG` | `DC-DC升压` | STM32F407VG | BOOST | 高 |
| 2_BUCK | `BUCK_DCDC_F407VG` | `DC-DC降压` | STM32F407VG | BUCK | 高 |
| 4_PFC | `PFC_RectifierV4_F407VE` | `PFC整流器V4 26.8.5` | STM32F407VE | PFC | 高 |
| 4_PFC | `PFC_InverterBoardV3_F407VE` | `逆变器V3固件` | STM32F407VE | PFC | 高 |
| 4_PFC | `PFC_SinglePhaseACDC_F407VG` | `单相整流` | STM32F407VG | PFC | 高 |
| 4_PFC | `PFC_SINV_V5_F401CCU6` | `单相整流器源码V5\SINV` | STM32F401CCU6 | PFC | 中 |
| 5_DC_3PH_AC | `INV3PH_BigBoard_F407ZG` | `DC-AC三相逆变` | STM32F407ZG | DC→三相AC | 高 |
| 5_DC_3PH_AC | `INV3PH_SmallBoard_F407VE` | `DC-AC三相逆变小板` | STM32F407VE | DC→三相AC | 高 |
| 5_DC_3PH_AC | `INV3PH_SmallBoard_NewACSense_F407VE` | `DC-AC三相逆变小板+新交流采样` | STM32F407VE | DC→三相AC | 高 |
| 5_DC_3PH_AC | `INV3PH_SourceV4_F401CCU6` | `三相电压源逆变器源码V4\INV3P` | STM32F401CCU6 | DC→三相AC | 高 |

---

## 各工程要点（使用前必读）

### 1_BOOST / `BOOST_DCDC_F407VG`
- `USER\main.c` 里 `dcdc_mode` 默认 `DCDC_MODE_BOOST`，BOOST 目标 7–55 V，带软启动、输入欠压/输出过压保护
- ⚠ 这是**双向同步 buck/boost** 板子的固件，串口输 `mode buck` 仍可切到降压模式；只当 BOOST 用时不要下发该命令
- 目录下有 3 个 `.uvprojx`：`DCDC_F407.uvprojx`（主工程，F407VG）、`BKM32.uvprojx` / `LED.uvprojx`（F103C8 小辅助板，非 F4，可忽略）

### 2_BUCK / `BUCK_DCDC_F407VG`
- 纯降压版本：`main.c` 明确 `BUCK step-down only; mode switch removed`，目标 5–40 V
- 硬件映射：输入 PA2 / 输出 PA0（与 BOOST 相反）
- 同样带 F103C8 辅助 target

### 4_PFC
| 工程 | 说明 |
|---|---|
| `PFC_RectifierV4_F407VE` | CubeMX+HAL 工程。`control_pfc.c` + `pfc_pll.c` + `pfc_phase_lut.c`，TIM8 只开 CH1/CH2 两路，经 `inverter_link.c` 串口与逆变级通信（本工程自身不含逆变控制） |
| `PFC_InverterBoardV3_F407VE` | **名字叫"逆变器V3固件"，实测只跑 PFC 级**：OLED 显示 ACVIN / DCVOUT，TIM8 双通道，无任何 SVPWM / dq 三相代码。用时不要被名字误导 |
| `PFC_SinglePhaseACDC_F407VG` | 标准库工程。单相有源整流：`SYSTEM/SPWM` + `PR` 谐振电流环 + `getsin` 正弦表，`Tar_Ua=65V` 直流母线闭环（41 Vrms 输入留 12% 升压余量） |
| `PFC_SINV_V5_F401CCU6` | 赛博电子 V5 单相整流器。`debug_gui.py` 标题即"单相整流器调试"；母线指令被强制 `≥ vacPeak+5`，编码器可调"整流输出 DC 指令 / 整流无功电流" |

### 5_DC_3PH_AC
| 工程 | 说明 |
|---|---|
| `INV3PH_BigBoard_F407ZG` | 三相逆变大板。TIM8 CH1/CH2 + TIM1 CH3 输出三相 SPWM，相移 133/400，瞬时电压环；含电流采样 |
| `INV3PH_SmallBoard_F407VE` | 小板版本，增加 UCC21520 门极驱动与继电器；⚠ 目录里带 `HARDWARE/pfc/pfc.c`，但 `main.c` 只调用 `pfc_init()`，控制环从未执行，**实际仍是单拓扑逆变** |
| `INV3PH_SmallBoard_NewACSense_F407VE` | 同上 + 新交流采样通道 |
| `INV3PH_SourceV4_F401CCU6` | 赛博电子 V4 三相电压源逆变。TIM1 CH1/2/3 互补输出 + 0.5 µs 死区 + 三次谐波注入，`vacRef` 电压环 |

---

## 为什么 `3_DC_1PH_AC` 是空的

47 个单元全部读过主程序后确认：本批**没有单相逆变（DC→单相AC）工程**。
所有单相侧工程都工作在整流方向——直流母线电压被闭环到设定值，且母线指令强制高于交流峰值（`vdcRef ≥ vacPeak + 5 V`），这是有源 PFC/整流的典型特征，因此按约定归入 `4_PFC`。
详见 `3_DC_1PH_AC\_NOTE.md`。

## 为什么 `6_AC_3PH_DC` 是空的

预留给"三相AC→DC"（三相 PFC / 三相主动整流）。本批扫描到的都是**单相** PFC 与**三相逆变**，没有三相整流工程。
详见 `6_AC_3PH_DC\_NOTE.md`。

---

## 剔除项概览（完整逐条见 `_selection_manifest.csv`）

| 判定 | 数量 | 说明 |
|---|---|---|
| `EXCLUDED_MULTI` | 18 | 多拓扑级联/整合，见下 |
| `EXCLUDED_VERSION` | 5 | 同一 PFC 代码的旧版本（`AC-DC单相整流`、`参考_AC-DC单相整流` 4 份），按"只留最新"约定剔除 |
| `DUPLICATE` | 9 | 与已收录工程源码字节完全一致的副本 |
| `DUPLICATE_VARIANT` | 5 | 与已收录 BUCK 同源、仅非源码文件有差的副本 |
| `SELECTED` | 10 | 已收录 |

**多拓扑剔除的 4 类**：
1. `SMT32F407_TP_Droop` ×4 — PFC 与三相 DQ 逆变**在同一个 ADC 中断里同时执行**（`CTRL_ENABLE_PFC_1PH=1` 且 `CTRL_ENABLE_DQ_INV=1`）
2. `…\整合` ×5 — BOOST + BUCK 双模整合固件
3. `主控固件` ×5 — 整流桥 + 升压 + 三相逆变的统一调度主控
4. `整合工程` ×4 — PFC 级 + 三相逆变级（+ 交流采样 / UI）整合工程

---

## 判定方法

**MCU 判定（三路交叉）**
1. `.ioc` 的 `Mcu.Family` / `ProjectManager.DeviceId`
2. `.uvprojx` 的 `<Device>`
3. 源码痕迹：`startup_stm32f4xx.s`、`system_stm32f4xx.c`、`STM32F4xx_HAL_Driver`、`STM32F4xxxx.ld`

**拓扑判定（证据优先于文件夹名）**
- PWM 输出组数（TIM8 CH1/CH2 → 单相 PFC；三条互补桥臂 → 三相逆变）
- 采样对象与被控量（母线电压闭环 = 整流/PFC；三相 sin 参考 + 相移 = 逆变）
- 主循环/中断里是否**同时**初始化并闭环控制两套功率级
- 特征模块：`pfc_pll` / `pfc_phase_lut` / PR 谐振环 / SVPWM / 三次谐波注入

> 结论已逐条写入 `_selection_manifest.csv` 的 `note` 列，可复核。

---

## 使用提示

- CubeMX 工程：直接打开 `<工程>\*.ioc` 或 `<工程>\MDK-ARM\*.uvprojx`
- 标准库工程：打开 `<工程>\USER\*.uvprojx`
- 复制时目录已改名，工程内均为相对路径，MDK / CubeMX 可直接打开；若 Keil 报找不到文件，检查是否残留旧绝对路径
- 父目录 `J:\27电赛` 为原有中文路径，未做改动
