# RIGOL DM3068 万用表控制面板（LAN / SCPI，深色）

双击 **`启动_DM3068控制面板.cmd`** 即可打开。启动器会自动找 Python：
`pyw -3`（无黑窗）→ `py -3` → `pythonw` → DeepSeek Harness 自带 `pythonw.exe`。
本机没有系统 Python，会走最后一条，不需要安装任何东西。

打开后约 0.4 s 自动连接 `192.168.66.84:5555`，顶部状态点变绿、IDN 显示出来即成功。

## 界面

```text
DM3068  六位半万用表 · LAN SCPI   ● 已连接   IP[192.168.66.84] 端口[5555]  [连接][断开][重连]   采样 3.2 次/秒
Rigol Technologies,DM3068,DM3O253901793,01.01.00.01.11.00 · 192.168.66.84:5555
┌ DCV 直流电压 (VOLT:DC)                                :CONF:VOLT:DC ┐
│   12.97753 mV                                                        │
│   MIN 12.694   MAX 12.978   AVG 12.835   P-P 0.28333 mV              │
│   趋势 · 最近 200 点                                   AUTO · NPLC 10 │
│   ──────────────  一条曲线（最近 200 点）  ──────────────            │
└──────────────────────────────────────────────────────────────────────┘
日志
[17:20:01] 控制面板就绪：RIGOL DM3068 · LAN SCPI · 默认 192.168.66.84:5555
[17:20:02] 已连接 192.168.66.84:5555（0.18 s）
[17:20:02] IDN: Rigol Technologies,DM3068,DM3O253901793,01.01.00.01.11.00
[17:20:02] 设置已下发：:CONF:VOLT:DC · :VOLT:DC:NPLC 10 · :VOLT:DC:RANG:AUTO ON
```

- **大字号读数**：`Segoe UI Semibold 34`，单位单独显示。单位按量级自动切换：
  mV / V、µA / mA / A、Ω / kΩ / MΩ、pF / nF / µF / mF、Hz / kHz / MHz、µs / ms / s。
- **统计行**：最近 200 次读数的 MIN / MAX / AVG / P-P（峰峰值），随读数实时刷新。
- **趋势图**：左侧 Canvas 画最近 200 点，深色背景、一条青色曲线，左上/左下是窗口内最大值/最小值。
- **日志**：最多 400 行，带 `[HH:MM:SS]` 时间戳。连接信息、下发命令、`:SYST:ERR?`
  错误、超时提示都会写进来；绿色=成功、黄色=警告、红色=错误、蓝色=命令。
- **状态点**：灰=未连接，黄=连接中，绿=已连接，红=异常/已断开。

## 操作

| 位置 | 操作 |
|---|---|
| 顶部 | 填 IP / 端口后回车或点 **[连接]**；**[断开]** 主动断开；**[重连]** 先断开再连 |
| 测量功能 | 下拉切换 9 种功能，立即下发 `:CONF:<功能>` |
| 量程 | 点 **[AUTO]** 变 **[FIX]** 后用下拉选固定量程；再点回 **[AUTO]** 恢复自动量程 |
| NPLC | 0.02 / 0.1 / 1 / 10，修改立即下发 `:<功能>:NPLC`（只有 DCV / DCI / 2W / 4W 支持） |
| 单次读取 | 立刻发一次 `:READ?`。**电容 / 频率 / 周期不自动轮询，只能用这个读** |
| 应用设置 | 按当前界面重新下发一遍 `:CONF` / `:NPLC` / `:RANG` |
| 重置统计 | 清空 MIN / MAX / AVG / P-P 和趋势曲线 |
| 清空日志 | 清空日志区 |

快捷键：`F5` 重连、`Ctrl+D` 断开、`Ctrl+L` 清空日志、`Ctrl+Enter` 重新下发设置。

切到电容 / 频率 / 周期时，自动轮询会停止，日志里会给出黄色提示；这是为了保护仪表
（见下面“已知坑”）。

## 采样

连接后每 **300 ms** 发一次 `:READ?`（`--interval` 可改，最小 0.05 s）。实际速度受
量程和 NPLC 影响，顶部右侧显示实测的“采样 N 次/秒”。

## 命令行

```powershell
# 自检：不开界面，连上后打印 IDN、功能、5 次读数
python DM3068_Python_Control.py --selftest

# 换地址 / 端口
python DM3068_Python_Control.py --host 192.168.1.84 --port 5555

# 换采样间隔（界面模式）
python DM3068_Python_Control.py --interval 0.5
```

`--selftest` 输出示例（实测数值会不同）：

```text
==== RIGOL DM3068 自检 ====
目标      : 192.168.66.84:5555
IDN       : Rigol Technologies,DM3068,DM3O253901793,01.01.00.01.11.00
连接耗时  : 0.21 s
功能      : DCV 直流电压 (VOLT:DC)（:CONF:VOLT:DC）
仪表回显  : FUNC? -> VOLT
量程/NPLC : AUTO / 10
----------------------------------------------------------------
#1     0.21s  12.854678 mV   (raw   1.28546780e-02)
#2     0.20s  12.855031 mV   (raw   1.28550312e-02)
#3     0.21s  12.854922 mV   (raw   1.28549220e-02)
#4     0.20s  12.854799 mV   (raw   1.28547990e-02)
#5     0.21s  12.854612 mV   (raw   1.28546120e-02)
----------------------------------------------------------------
自检通过：5/5 次读数，单次平均 0.21 s，总耗时 1.55 s。
```

## SCPI 命令表（DM3068，Agilent 方言）

| 命令 | 作用 |
|---|---|
| `CMDS AGILENT` | 切到 Agilent 命令集（面板连接后先发这一条） |
| `*IDN?` | 读型号 / 序列号 / 固件 |
| `*CLS` | 清状态和错误队列 |
| `:CONF:VOLT:DC` / `:CONF:VOLT:AC` | 直流 / 交流电压 |
| `:CONF:CURR:DC` / `:CONF:CURR:AC` | 直流 / 交流电流 |
| `:CONF:RES` / `:CONF:FRES` | 两线 / 四线电阻 |
| `:CONF:CAP` / `:CONF:FREQ` / `:CONF:PER` | 电容 / 频率 / 周期 |
| `:VOLT:DC:NPLC 10` | 积分时间（0.02 / 0.1 / 1 / 10） |
| `:VOLT:DC:RANG 0.2` | 固定量程 |
| `:VOLT:DC:RANG:AUTO ON` | 自动量程 |
| `:READ?` | 触发一次测量并取回读数 |
| `:SYST:ERR?` | 读错误队列（`0,"No error"` 为正常） |
| `:FUNC?` | 读当前功能（如 `"VOLT"`） |

频率 / 周期的量程前缀是 `:FREQ:VOLT` / `:PER:VOLT`，例如
`:FREQ:VOLT:RANG 20`、`:PER:VOLT:RANG:AUTO ON`。

## 本机 Python 说明

这台机器**没有系统 Python**——`where python` 只会命中 Microsoft Store 的占位程序，
所以旧版 `.bat` 双击打不开。新的 `.cmd` 启动器优先用系统 Python，找不到就用
DeepSeek Harness 自带运行时：

```text
C:\Users\12469\AppData\Local\Programs\DeepSeek Harness\resources\runtime\primary-runtime\dependencies\python\pythonw.exe
```

该运行时是 Python 3.12 + tkinter。程序只用标准库（socket / tkinter / threading），
**不需要 pip install，也不需要 pyserial / numpy / VISA**。

## 已知坑

1. **电容 / 频率 / 周期不要随便发 `:READ?`**：DM3068 在输入不满足测量条件时，
   `:READ?` 会一直等，把 SCPI 解释器占住——之后 `*IDN?`、`*RST`、`:ABOR` 都不再回包，
   ping 通、5555 能连上，但永远等不到回复。只能给仪表**断电重启**或到前面板按一下
   功能键恢复。
   本面板对这三个功能**关闭自动轮询**，只允许“单次读取”，日志里会有提示。
2. NPLC 只对 DCV / DCI / 2W / 4W 有效；ACV / ACI / CAP / FREQ / PER 发 `:NPLC`
   会返回 `-113 Undefined header`，面板会自动禁用该下拉。
3. 同一时间只能有一个程序连仪表；别的上位机（Ultra Sigma、Java WebControl）开着时
   会连不上。本面板 socket 超时 3 s，超时自动断开并把原因写进日志，界面不会卡死。
4. 窗口按 900×600 物理像素渲染（DPI-aware），高分屏上文字清晰；内容不够时可拖大，
   最小 860×560。

## 文件清单

- `DM3068_Python_Control.py`：面板 + 命令行，纯标准库
- `启动_DM3068控制面板.cmd`：双击启动（GBK + CRLF，自动找 Python）
- `README_使用说明.md`：本文件
- `AI_README.md`：给 AI / 自动化脚本用的接口说明

> 旧版的 `dm3068_latest.json` / `http://127.0.0.1:30680/reading` 轮询接口已随本次
> 重写移除；需要程序化取值时请用 `--selftest` 或直接 import 本文件（见 AI_README.md）。
