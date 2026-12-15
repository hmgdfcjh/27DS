# 2026-12-15_08 | Antigravity | MCU-27-01 (STM32G474) Buck 双模固件与双屏 OLED 控制台

## 1. 任务目标
将当前 79D 主控板上的双模 Buck（`BUCKCL5`，支持开环占空比与闭环稳压切换）控制程序移植至自画 STM32G474VET6 主控板 **`MCU-27-01`**，严格按原理图配置 `ADC4`/`ADC8` 与 `PWM1`（含 `DIS`），并充分利用双 OLED、4 按键与旋转编码器编写本地交互 UI，完成编译、无线 DAPLink 烧录与串口回读验收。

## 2. 硬件引脚与寄存器核对依据
- 原理图：`docs/boards/MCU-27_27电赛主控核心板/SCH_Schematic1_2026-12-08.pdf`
- STM32G474 官方寄存器头文件：`stm32g474xx.h`（核验 `HRTIM1`、`ADC4`、`LPUART1`、`TIM4`、`I2C1`、`PWR`、`VREFBUF` 全部位偏移）
- 映射结果：
  - `ADC4`（`CN17`）：`PE14+ / PE15−`（`ADC4_IN1/IN2` 差分）→ 输入电压 `Vin`
  - `ADC8`（`CN14`）：`PD10+ / PD11−`（`ADC4_IN7/IN8` 差分）→ 输出电压 `Vout`（无电流采样通道，`BUCK_HAS_CURRENT_SENSE = 0`）
  - `PWM1`（`CN3`）：`PA8`（`HRTIM1_CHA1`, AF13, `PH`）、`PA9`（`HRTIM1_CHA2`, AF13, `PL`）、`PD3`（`PWM1_DIS`, 高有效关断）；上电优先执行 `PWR_CR3.UCPD1_DBDIS = 1`、`VREFBUF_CSR = 0x2 (HIZ)` 与 10 路 `PWM_DIS` 全拉高
  - `HRTIM1_TIMA`：`CK_PSC = 2`（×8 = `1.36 GHz`）、`PER = 13600`（`100.000 kHz`）、`DTPRSC = 3` + `DTR = DTF = 85`（硬件双向死区 `500.0 ns`）
  - `LPUART1`（`H6` 无线 DAPLink `COM4`）：`PB10 RX / PB11 TX`（AF8, `115200 8N1`, 开启 `FIFOEN` 并在 `10 kHz SysTick` 抽干至 64B 环缓冲防止 OLED 刷屏期间 `ORE`）
  - 双 OLED（`I2C1: PA15 SCL / PB9 SDA`）：`0x3C` 1.3" SH1106（`col_offset = 2`）显示输入/输出电压电流；`0x3D` 0.96" SSD1306（`col_offset = 0`）显示控制菜单与操作提示
  - 4 按键 + 编码器：`LEFT=SW3/PE0`（开环）、`RIGHT=SW6/PE6`（闭环）、`UP=SW4/PE2`（启动/确认）、`DOWN=SW5/PE1`（最高优先级急停/故障复位）；`SW7` `PB6/PB7`（`TIM4` ×4）调占空比/电压、`PD2` 按压切换精调/粗调

## 3. 新建与更新文件
- 新建 `firmware/ST_G4/MCU27_BUCK_DualDC/` 完整工程：
  - `CMakeLists.txt`、`stm32g474vet6.ld`、`startup_stm32g474.s`
  - `src/stm32g474_regs.h`、`src/voltage_calibration.h`、`src/buck.h`、`src/buck.c`、`src/oled.h`、`src/oled.c`、`src/main.c`
  - `monitor.pyw`、`start_monitor.bat`、`build_and_flash.ps1`、`README.md`
- 同步更新 `目录结构.md`、`firmware/README.md`、`.ai/STATE.md`、`.ai/HANDOFF.md`。

## 4. 编译、烧录与实机验证
- `cmake` + `ninja`（`arm-none-eabi-gcc 15.2.1`, `-O2 -Wall -Wextra -Werror -nostdlib`）：0 错误 0 警告，`FLASH = 15456 B (2.95%)`，`RAM = 1252 B (1.27%)`。
- OpenOCD 经无线 CMSIS-DAP（`serial=8f79d186`）烧录并校验 `MCU27_BUCK_DualDC.elf` 至 `MCU-27-01` 成功（`Verified OK`）。
- `COM4`（`115200 8N1`）只读捕获连续 8 帧 `BUCKCL5`（序号 `2–9`）：全部 `1000/1000` 点、`run=0`、`tgt=0`、`app=0`、`flt=0`、`vtgt=0`、`vref=0`；未接采样板时 `ADC4`/`ADC8` 悬空 RC 缓慢放电属正常现象。
- `monitor.pyw` 经 `py_compile` 及实机 `COM4` 帧解析测试通过。

## 5. 上功率电前必查项
1. 断开功率级主电，用示波器在 `CN3`（`PWM1`）核验 `PA8/PA9` `100 kHz` 互补波形、`500 ns` 死区及 `PD3` 默认 `3.3 V` 高电平关断。
2. 接入 `SMP-27AD` 至 `CN17`（`ADC4=Vin`）和 `CN14`（`ADC8=Vout`）后核对极性，并以万用表做两点标定更新 `src/voltage_calibration.h`。
3. 当前无电流采样通道（`BUCK_HAS_CURRENT_SENSE = 0`），带载测试务必通过程控电源硬件限流保护。

## 6. 20:28 补充迭代：极简大字双 OLED UI + ADC10(Iin) / ADC9(Iout) 四路采样与过流保护
- 按实机观感重构双屏排版（`oled.c/.h` 新增 `2×/3×` 大字、1 px 细分割线、圆角反白胶囊）：
  - 左屏（`0x3C` SH1106）：上栏 `IN` 胶囊 + **2× 大字输入电压 (`V`)** + **1× 小字输入电流 (`A`)**，中间 1 px 分割线，下栏 `OUT` 胶囊 + **2× 大字输出电压 (`V`)** + **1× 小字输出电流 (`A`)** + 左下角 `STOP/RUN/FLT` 胶囊。
  - 右屏（`0x3D` SSD1306）：顶栏模式/步进/状态，中央 **3× 超大字（21 px 高）居中显示占空比 `%` 或目标电压 `V`**，底栏极简按键提示。
- 严格对照原理图 P2/P5 与 STM32G474 通道表补齐两路电流差分通道（均在 `ADC4` 上，改为 4 通道 × 4× 硬件过采样，耗时约 `22.6 µs / 100 µs`）：
  - `ADC10`（`CN22`：`PD14+ / PD8−`，`ADC4_IN11/12`）→ `Iin`
  - `ADC9`（`CN18`：`PD12+ / PD13−`，`ADC4_IN9/10`）→ `Iout`（`buck.c` 启用 `5 A` 连续 3 点 / `7 A` 单点两档软件过流保护）
- 重编 0 错误 0 警告（`FLASH = 15688 B`, `RAM = 1292 B`），无线 CMSIS-DAP 烧录校验通过，`COM4` 连续 `BUCKCL5` 帧已输出全部 4 路实时通道数据且默认停机无故障。

## 7. 21:22 四路 0 V / 0 A 零点校准与无线 DAPLink “死机”根因排查
- **无线 DAPLink 死机根因（已实测坐实）**：
  - `DTR=0, RTS=0` → 8 帧 / 0.8 s（正常）；`DTR=1, RTS=0` → 9 帧 / 0.8 s（正常）；**`DTR=0, RTS=1` → 0 帧**；**`DTR=1, RTS=1` → 0 帧**。
  - 原因：`Horco V208` 无线 DAPLink 将 USB-CDC `RTS` 直接映射到目标板 `H6-5 (NRST)`；PySerial/串口工具默认 `RTS=True` 打开 `COM4` 时持续拉低 `NRST`，使主控停在硬复位态。
  - 修复：`monitor.pyw` 与 `build_and_flash.ps1` 打开串口前强制 `rts=False, dtr=False`，OpenOCD 改用显式 `init; reset halt; program ... verify; reset run; shutdown`；已写入 `docs/boards/MCU-27_27电赛主控核心板/README.md` 警示。
- **ADC4 重启零点漂移根治与四路零点校准**：
  - 发现每次重启执行 `ADCALDIF` 时 `ADC4->CALFACT_D` 会在 `0x3D..0x3F` 间随机跳动 `±1~2 LSB`（折算 `1:50.9` 分压为 `±75~150 mV`）。
  - 在 `adc4_init()` 使能 `ADEN=1` 并等 `ADRDY` 后固定写入 `ADC4->CALFACT = (0x3FUL << 16)`，配合 15,000 点零点均值写入 `src/voltage_calibration.h`（`Vin=+103534.5 uV`, `Iin=+15436.7 uA`, `Vout=+104890.5 uV`, `Iout=+14625.2 uA`, `CAL_IOUT_ZERO_CODE=32735`），同步更新 `buck.c` 与 `monitor.pyw`。
  - 烧录后连续 10 窗（`seq 5..14`）实测：`Vin = -0.0015 V`、`Iin = -0.0004 A`、`Vout = -0.0009 V`、`Iout = -0.0004 A`，`run=0, flt=0`。

## 8. 21:37 双路采压模块 DM3068 全量程（5–60 V）线性标定与独立复测
- 使用 `KA6003P`（`COM7`，硬件限流 `0.100 A` + 软件 `20 mA` 电流哨兵）+ `DM3068`（`192.168.66.84:5555`，NPLC 10）+ `MCU-27-01`（`COM4`，`rts=False, dtr=False`，`ADC4->CALFACT_D = 0x3F` 锁定）完成 `0/5/10/15/20/30/45/60 V` 八点同步采集。
- 避开 `0 V` 附近 `AMC1311` 零点非线性区，采用 `5–60 V` 七点 OLS 拟合：
  - `CAL_VIN_ADC4`（`CN17`）：`slope = 4647.417768 uV/code`，`offset = +48563.01 uV`（拟合最大残差 `18.37 mV`）
  - `CAL_VOUT_ADC8`（`CN14`）：`slope = 4641.518798 uV/code`，`offset = +79687.00 uV`（拟合最大残差 `14.65 mV`）
- 写入 `src/voltage_calibration.h` 并重编烧录校验（Flash `15792 B`）后，执行 `12 / 24 / 36 / 48 V` 四点样本外独立复测：
  - `12.0 V`（`DM3068 = 12.01032 V`）：`ADC4 = 12.00414 V`（`-6.17 mV`），`ADC8 = 12.00543 V`（`-4.89 mV`）
  - `24.0 V`（`DM3068 = 23.99807 V`）：`ADC4 = 23.99895 V`（`+0.88 mV`），`ADC8 = 24.00728 V`（`+9.20 mV`）
  - `36.0 V`（`DM3068 = 36.01011 V`）：`ADC4 = 36.00591 V`（`-4.20 mV`），`ADC8 = 36.02573 V`（`+15.63 mV`）
  - `48.0 V`（`DM3068 = 48.00982 V`）：`ADC4 = 48.01289 V`（`+3.08 mV`），`ADC8 = 48.03385 V`（`+24.04 mV`）
- 测毕确认 `KA6003P` 输出关闭（`VOUT = 0.000 V, IOUT = 0.000 A`）。

## 9. 21:44 双 OLED 偶发卡屏软硬件排查与 I2C1 自愈升级
- **现场排查结论（以软件 I2C1 容错缺失为主因，叠加双屏硬件上拉裕量）**：
  - 实测屏幕卡住时 `COM4` 仍正常 10 Hz 输出 `BUCKCL5`（CPU 未死机），`I2C1->ISR` 停在 `BUSY=1` 事务中。
  - 根因：① 旧版 `oled.c` 遇单次 NACK/BERR/超时时仅清 `ICR` 返回 `0`，**未置 `I2C1->CR1.PE=0` 也未发 9 个 SCL 脉冲解锁卡在半字节的 OLED 从机**，一次偶发干扰就会让 `I2C1` 永久卡死在 `BUSY=1`；② 启动检测若恰好遇到复位打断半字节、`SDA=0`，直接永久放弃两块屏；③ `200 kHz` 频率叠加板载 `4.7 kΩ` 上拉与双屏并联电容，连续整帧 `2064 B / 150 ms` 刷屏抗干扰裕量偏紧。
- **固件根治措施**（`oled.h`、`oled.c`、`main.c`）：
  1. 新增 `oled_i2c1_recover()`（`PE=0` + 最多 9 个 50 kHz SCL 脉冲 + 标准 STOP + 重新使能 `I2C1`），开机及任何一次 I2C 报错/超时自动执行。
  2. `I2C1` 降至 `100 kHz`（`TIMINGR = 0x30420F13`）并开启模拟 + 1-tick 数字抗毛刺滤波（`DNF=1`），单字节超时收紧至 ~0.8 ms。
  3. 升级按页差分刷屏 `oled_flush_slot()`（只刷变化页，I2C 占用直降 ~80%；每 2 s 全帧兜底同步一次），任意屏刷屏失败自动标记并在 300 ms~1 s 内重新 `oled_init()` 自愈（支持热插拔恢复）。
- 编译 0 错误 0 警告（Flash `16676 B`, RAM `3352 B`），已烧录校验并验证 `COM4` 8/8 帧稳定流畅。
