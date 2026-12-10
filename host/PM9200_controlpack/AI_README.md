# AI 接入说明：PM9200 数字功率计（只读测量与配置）

## 事实

- 设备：纳普科技（NAPUI）PM9200 高精度数字功率计（单相交直流）。
- 接口：USB 虚拟串口（STM32 VCP，`USB\VID_0483&PID_5740`，本机 `COM17`），默认 `9600 8N1`，从机地址 `1`。
- **前提条件（务必检查）**：仪器出厂默认通讯方式为 `RS485`，且仅支持 `NAPUI` 协议。使用 USB 线接 `COM17` 前，必须在仪器前面板触摸屏确认：
  **`系统` → `系统设置` → `通讯方式` = `USB`**（波特率 `9600`、地址 `1`）。
- 支持功能（本包聚焦只读监控）：
  - `NapiProtocol`（NAPUI，`0x55`/`0xAA` + `sum8` 校验，payload 为 IEEE-754 `float32` 小端 `<f`，基础 SI 单位 `V/A/W/Hz`）：
    - `0x10`（`Get基本数据`，24B）：电压、电流、有功功率、频率、功率因数
    - `0x11`（`Get所有数据`，72B）：含上述 5 项 + 电压/电流 THD（% 及绝对值）+ 仪器测量上下限（实机验证：`PM9200` 固件在 `0x11` 中偏移 `15` 为频率、偏移 `19` 为功率因数，与 `0x10` 一致；官方 `Protocol.dll` 反编译中曾将两者写反）
    - `0x39`（`Get所有配置`，76B/88B 兼容）：`PM9200` 实机返回 76 字节（18 项，含电压/电流倍率、报警开关与上下限门限、蜂鸣长度），同时兼容 `Protocol.dll` 定义的 88 字节帧（含更新速率 0..5 -> `0.1s..5s`）
  - `NapiModbus`（兼容参考，Modbus RTU FC `0x03` + CRC16 + `Covert32` 大端字序 `>f`/`>I`）：自动兜底探测。
- 空载/超限安全：`NaN`/`Inf` 浮点（如空载时的功率因数 `error`）会清洗为 Python `None` / JSON `null`（严格 RFC 8259 `allow_nan=False`）。

## 串口与硬件坑（务必遵守）

1. **禁止盲扫其它 COM 口**：指定 `--port COM17` 时（以及 `find_power_meter(..., allow_scan=False)`），程序绝不会打开 `COM18`（F28379D）等其他仪器串口。
2. **STM32 VCP 必须置位 DTR/RTS**：`Win32Serial.open()` 已强制设置 28 字节 `DCBlength`、`fBinary=1`、`fDtrControl=1`、`fRtsControl=1` 并调用 `EscapeCommFunction(SETDTR/SETRTS)`。

## 允许的调用方式

```powershell
python PM9200_Control.py --port COM17 --basic
python PM9200_Control.py --port COM17 --basic --json
python PM9200_Control.py --port COM17 --all --json
python PM9200_Control.py --port COM17 --config --json
python PM9200_Control.py --port COM17 --watch 0.5
python PM9200_Control.py --port COM17 --baud 9600 --addr 1 --protocol napui --basic
```

程序内也可以 `import PM9200_Control` 复用：

```python
import PM9200_Control as PM

port, meter = PM.find_power_meter("COM17", baud=9600, addr=1, allow_scan=False)
if meter is not None:
    basic = meter.read_basic()       # {"voltage", "current", "power", "frequency", "power_factor", ...}
    all_d = meter.read_all_data()    # 含 v_thd / i_thd / 限值
    cfg   = meter.read_config()      # 含倍率 / display_update_rate_text / 报警配置
    meter.close()
```

## 提示词

```text
这是纳普 PM9200 数字功率计控制包（只读监控，COM17，默认 9600 8N1 地址 1）。
调用 CLI 或 import PM9200_Control 时务必传入 --port COM17 / allow_scan=False，不要扫描 COM18 等其他端口。
若串口返回 0 字节超时，提示用户在仪器触摸屏将“系统->系统设置->通讯方式”切换为 USB。
功率因数在空载时可能返回 NaN，代码已转为 None/null，请勿把 None 当作异常崩溃。
```
