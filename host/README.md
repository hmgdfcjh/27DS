# 通用仪器控制包（host）

本目录存放可跨工程复用的测试仪器控制脚本与自动化测量工具。DM40A 使用 Bleak 连接蓝牙，其余 4 个控制包均基于 Python 标准库实现。

> 注：某块开发板/单个课题**专属的上位机软件**放在 `firmware/<对应工程名>/` 目录下，不放这里。

---

## 已归档仪器控制包总表（共 5 台）

| 目录 | 仪器型号与核心功能 | 通信方式与本机默认端点 | 主要入口文件 | Python 依赖 |
| :--- | :--- | :--- | :--- | :--- |
| [DHO804_controlpack](./DHO804_controlpack/) | **RIGOL DHO804** 示波器<br>仅用于远程抓取屏幕截图（无 SCPI 参数控制） | LAN WebSocket `ws://192.168.66.72:9003`（发 `take_screenshot` 收 JPEG）；本机服务 `127.0.0.1:30720/api/*` | `DHO804_Screenshot.py`（支持 `--once`）<br>`启动_DHO804截图工具.bat` | 纯标准库（`socket` / `http.server` / `threading`） |
| [DM3068_controlpack](./DM3068_controlpack/) | **RIGOL DM3068** 六位半万用表<br>DCV/ACV/DCI/ACI/2W/4W/电容/频率/周期测量 + 统计与趋势图 | LAN SCPI（Agilent 方言，连上发 `CMDS AGILENT`），`192.168.66.84:5555`（**TCP 独占连接**） | `DM3068_Python_Control.py`（GUI / `--selftest`）<br>`启动_DM3068控制面板.cmd` | 纯标准库（`socket` / `tkinter` / `threading`） |
| [DM40A](./DM40A/README_使用说明.md) | **正点原子 DM40A** 蓝牙手持万用表<br>实时主读数、动态档位配色、60 s 趋势图与 MIN/AVG/MAX/P-P 统计 | BLE GATT，自动扫描 DM40A，服务 `FFF0`，写入 `FFF3`，通知 `FFF1` | `DM40A_Control.pyw`<br>`启动_DM40A上位机.bat` | `tkinter` + `bleak` |
| [KA6003P_controlpack](./KA6003P_controlpack/) | **KORAD KA6003P** 可编程直流电源（0~60V / 0~3A）<br>设压/限流/OCP/输出通断 + 实测电压电流回读 | USB 虚拟串口 `9600 8N1`（本机 `COM6`，`VID_0416&PID_5011`）；KORAD 文本指令 | `KA6003P_Control.py`（GUI / CLI）<br>`启动_KA6003P控制面板.cmd` | 纯标准库（`ctypes` Win32 串口 / `tkinter`） |
| [PM9200_controlpack](./PM9200_controlpack/) | **纳普 NAPUI PM9200** 单相交直流数字功率计<br>V/A/W/Hz/PF/THD 实时采集与配置只读监控 | USB VCP `9600 8N1` 地址 1（本机 `COM17`，`VID_0483&PID_5740`）；NAPUI 私有帧 `0x55/0xAA`（含 Modbus FC03 兜底）；面板须设“通讯方式=USB” | `PM9200_Control.py`（GUI / CLI `--basic --all --config --watch`）<br>`启动_PM9200控制面板.cmd`<br>手册：`PM9200_Manual_V1.1.3.pdf` | 纯标准库（`ctypes` Win32 串口强制 DTR/RTS / `tkinter` / `struct`） |

---

## 使用提醒
- 换电脑或路由器重分配 IP / COM 口时，优先检查各脚本内默认 IP（`192.168.66.x`）与串口号（`COM6` / `COM17`）。
- 示波器运行时产生的 `DHO804_controlpack/screenshots/` 已在 `.gitignore` 中忽略，不会污染 Git 提交。
- `PM9200_controlpack` 原附带的第三方 Windows 软件（`PM98系列通用通讯软件`，72 MB）已在 T-005 清理出仓库，仅保留纯 Python 控制脚本与官方 PDF 手册。
