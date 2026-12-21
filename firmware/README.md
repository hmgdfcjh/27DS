# 固件与工程仓库（firmware）

本目录存放 27电赛各主控平台的下位机固件仓库。**每个工程专属的上位机、烧录/校准脚本直接放在对应工程目录内部**，与下位机源码统一做 Git 版本管理。

> **安全红线**：上板烧录或改引脚前，务必先核对 [docs/HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md) 实时接线与 [docs/boards/README.md](../docs/boards/README.md) 对应板卡原理图，禁止凭工程名猜测引脚。

---

## 固件工程总表（共 15 个，10 个 `ST_F4`、3 个 `ST_G4` 和 2 个 `TI_79D`）

> 以下为已有工程与旧板的对应关系，挂接板卡仅作历史参考。[重构主控](../docs/79D主控接口清单.md)需另核时钟、引脚、ADC 和保护。重构期间暂停实物调试。

### 1. STM32F4 平台（`ST_F4/`，共 10 个工程）

> `ST_F4/3_DC_1PH_AC/` 与 `ST_F4/6_AC_3PH_DC/` 目前为占位目录（内含 `_NOTE.md`），尚未建工程。

| 工程路径（相对 `firmware/`） | 目标芯片 | 工具链 | 核心功能与拓扑简述 | 工程自带上位机 / 辅助脚本 | 关联参考板卡（仅功能推断，上板必核） |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `ST_F4/1_BOOST/BOOST_DCDC_F407VG` | `STM32F407VGT6` | Keil MDK (AC5) | 同步 Boost 升压（7~55V / 100kHz），TIM1 互补 + UCC21520、软启与欠过压保护；支持 `mode buck` 切换 | `dc_dc_gui.py`、`calibrate.py` | `MCU-26F4` + `PWR-26BB`（关断残压已解释，另有 Q2 发热待查，60 V 带载暂停）+ `SMP-25DC` + `PSU-25` |
| `ST_F4/2_BUCK/BUCK_DCDC_F407VG` | `STM32F407VGT6` | Keil MDK (AC5) | 纯 Buck 降压（5~40V，已移除模式切换），输入 PA2 / 输出 PA0 | `dc_dc_gui.py`、`calibrate.py` | 同上 |
| `ST_F4/4_PFC/PFC_RectifierV4_F407VE` | `STM32F407VET6` | Keil (AC6) + CubeIDE (HAL) | **单相有源 PFC 主线 V4**：TIM8 CH1/CH2、`pfc_pll` 锁相 + `dq_pid`、OLED + USART2 遥测 + `inverter_link` 级联 | `PFC_GUI.pyw`、`Tools/PFC_Monitor/`、`Tools/calibrate_vdc_dm3068.py`、`Tools/pfc_fault_capture.py` 等 | `MCU-26F4` + `PWR-26PFC` + `SMP-27AD`(AC+DC) + `PSU-26V14/15`（仅历史适配，实物故障停用） |
| `ST_F4/4_PFC/PFC_InverterBoardV3_F407VE` | `STM32F407VET6` | Keil (AC6) + CubeIDE (HAL) | **历史变体 V3（实为单级 PFC，非逆变器）**：与 V4 同源，缺少 `pfc_pll` 与 `inverter_link`，勿当逆变器使用 | 同 V4（`PFC_GUI.pyw`、`Tools/PFC_Monitor/` 等） | 同 V4 |
| `ST_F4/4_PFC/PFC_SinglePhaseACDC_F407VG` | `STM32F407VGT6` | Keil (AC6) + StdPeriph | 单相 PWM 整流：SPWM + PR 电流环，母线 65V 闭环；TIM1（PE9/PE8）+ IR2104，USART1 命令行 | `gui_monitor.py`、`calibrate_dc_sampling.ps1` | `MCU-26F4` + `PWR-26PFC`（需核对 TIM1 引脚）+ `SMP-27AD` |
| `ST_F4/4_PFC/PFC_SINV_V5_F401CCU6` | `STM32F401CCU6` | Keil (AC5) + StdPeriph | 赛博电子 V5 单相整流参考工程（母线 ≥ `vacPeak+5V`，编码器 + OLED + IWDG） | 无 | **无库存匹配板**（48P F401 成品板参考源码） |
| `ST_F4/5_DC_3PH_AC/INV3PH_BigBoard_F407ZG` | `STM32F407ZGT6` | Keil (AC6) + StdPeriph | 三相 SPWM 逆变大板（TIM8+TIM1、瞬时电压环 + VOFA 波形） | `inverter_gui.py` | `PWR-25INV3` + `SMP-25AC-S`（**⚠️ 144P F407ZG，与 100P `MCU-26F4` 不兼容**） |
| `ST_F4/5_DC_3PH_AC/INV3PH_SmallBoard_F407VE` | `STM32F407VET6` | Keil (AC6) + StdPeriph | 三相逆变小板（SPWM + 电压环 + UCC21520 门极封锁 PC5 + 继电器） | `inverter_gui.py` | `MCU-26F4` + `PWR-25INV3` + `SMP-25AC-S01/S02` + `PSU-26V14/15`（仅历史适配，实物故障停用） |
| `ST_F4/5_DC_3PH_AC/INV3PH_SmallBoard_NewACSense_F407VE` | `STM32F407VET6` | Keil (AC6) + StdPeriph | 同上三相逆变小板的**新交流采样通道适配版** | `inverter_gui.py` | 同上 |
| `ST_F4/5_DC_3PH_AC/INV3PH_SourceV4_F401CCU6` | `STM32F401CCU6` | Keil (AC5) + StdPeriph | 赛博电子 V4 三相电压源逆变参考工程（TIM1 互补 0.5µs 死区 + 三次谐波注入） | 无 | **无库存匹配板**（48P F401 成品板参考源码） |

### 2. TI C2000 F28379D 平台（`TI_79D/`，共 2 个工程）

| 工程路径（相对 `firmware/`） | 目标芯片 | 工具链 | 核心功能与拓扑简述 | 工程自带上位机 / 辅助脚本 | 关联参考板卡 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `TI_79D/F28379D_DC_AC_DiffSample` | `TMS320F28379D` | TI CCS 7.1 (DriverLib) + XDS100v2 | 双采样板 16-bit 差分同步采样（10kHz 定时中断、ADCA/B 测 AC + ADCD 测 DC，100ms 窗口算 RMS/功率）+ 5 页 OLED + GPIO95 继电器 + SCIA 115200 遥测 | `F28379D_OLED_Monitor.pyw`、`启动上位机.bat`、`flash_xds100v2.ps1`、`sample_ac_point.ps1`、`sample_ac_dm3068.ps1` | `MCU-79D-01` + `SMP-27AD-01`(AC) + `SMP-27AD-03`(DC) + `PSU-26V14/15`（仅历史适配，实物故障停用） |
| [TI_79D/F28379D_BUCK_DualDC](./TI_79D/F28379D_BUCK_DualDC/README.md) | `TMS320F28379D` | CCS (C2000 CGT 25.11.1.LTS) + XDS100v2 | **Buck 开环 + `60 V → 45 V` 输出电压闭环（`BUCKCL5`）与双 DC 16 位差分采样**：`100 kHz` 互补 PWM（`500 ns` 死区）、输入前馈 + PI 闭环、`5 A / 7 A` 过流及 `48 V` 过压保护（原 `F28379D_BOOST_DualDC` 更名） | `start_monitor.bat`、`monitor.pyw`（精密仪器 HMI 基准实现） | `MCU-79D-01` + `PWR-26BB-01` + `SMP-27AD-03/04` |

### 3. STM32G4 平台（`ST_G4/`，共 3 个工程）

| 工程路径（相对 `firmware/`） | 目标芯片 | 工具链 | 核心功能与拓扑简述 | 工程自带上位机 / 辅助脚本 | 关联参考板卡 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [ST_G4/MCU27_BoardSelfTest](./ST_G4/MCU27_BoardSelfTest/README.md) | `STM32G474VET6` | ARM GCC (`CMake + Ninja`) + OpenOCD (CMSIS-DAP) | **MCU-27 首板外设自检固件**：24 MHz HSE Bypass → 170 MHz PLL、外部 3.0 V `REF2030` 核验与 `3V3`/温度 ADC 采样、10 路 `PWM_DIS` 安全高电平回读、`SPI1` `W25Q128` JEDEC/UID、`I2C1` 上拉与扫描、`KEY1~4` + `TIM4` 编码器及 `LPUART1` 无线 DAPLink 串口双向诊断 | `build_and_flash.ps1` | `MCU-27-01` |
| [ST_G4/MCU27_BUCK_DualDC](./ST_G4/MCU27_BUCK_DualDC/README.md) | `STM32G474VET6` | ARM GCC (`CMake + Ninja`) + OpenOCD (CMSIS-DAP) | **MCU-27 Buck 双模（开/闭环 `BUCKCL5`）控制与双屏 OLED 控制台**：`HRTIM1_TIMA` `100 kHz / 500 ns` 互补输出（`PWM1: PA8/PA9/PD7`）、四路差分 4× 过采样（`ADC4=Vin`、`ADC10=Iin`、`ADC8=Vout`、`ADC9=Iout`）+ `5 A / 7 A` 软件过流保护、大字双 OLED 分屏（`0x3C` SH1106 + `0x3D` SSD1306）+ 4 按键 + `TIM4` 编码器 + H6 `LPUART1` `BUCKCL5` 协议 | `start_monitor.bat`、`monitor.pyw`、`build_and_flash.ps1` | `MCU-27-01` + `SMP-27AD`（4 路 V/I）+ `PWR-26BB` |
| [ST_G4/演示](ST_G4/演示/README.md) | STM32G474VET6 | ARM GCC、CMake、Ninja、ST-Link | G4 演示版，H4 / USART3 使用 BUCKCL6，停机同步预设，启动与运行调节须显式确认 | `start_monitor.bat`、`monitor.pyw`、`build_and_flash.ps1` | MCU-27-02，沿用 01 板标定，实物采样待核 |

---

## 版本与构建约定
- 禁止复制 `v1`/`v2`/`final` 文件夹管理版本，统一使用 Git 分支与 Tag。
- 编译产物目录（`OBJ/`、`Output/`、`Debug/`、`CPU1_LAUNCHXL_FLASH/` 等）已由根目录 `.gitignore` 过滤；源码目录 `SYSTEM/DEBUG/` 已通过例外规则保护跟踪。
- 必需静态库（如 `arm_cortexM4lf_math.lib`、`STM32F4xx_StdPeriph_Driver.lib`、`driverlib_eabi.lib`）保留在 Git 中以便拉取即可编译。
