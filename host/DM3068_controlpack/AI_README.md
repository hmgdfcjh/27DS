# AI 接入说明：RIGOL DM3068（LAN / SCPI）

## 事实

- 设备：RIGOL DM3068 六位半万用表，LAN SCPI，默认 `192.168.66.84:5555`。
- 程序：`DM3068_Python_Control.py`，纯标准库（socket + tkinter + threading），
  入口是 `python DM3068_Python_Control.py`（界面）或 `--selftest`（命令行）。
- 连接是**独占**的：同一时间只允许一个客户端。上一个客户端异常断开后，仪表可能
  不再回包（TCP 能连上，但 `*IDN?` 超时），需要断电重启或在面板重初始化。
- 命令集是 **Agilent 方言**：程序连接后先发 `CMDS AGILENT`，再发 `:CONF:...`。
- 仪表 IP 变了用 `--host`，端口变了用 `--port`，界面里也能直接改。

## 界面（给人用）

顶部：标题、状态圆点、IP、端口、**[连接] [断开] [重连]**、采样率；
中部：大字号读数 + 单位、MIN/MAX/AVG/P-P（最近 200 次）、趋势曲线；
右侧：功能下拉、AUTO/FIX 量程、NPLC、单次读取、应用设置、重置统计；
底部：最多 400 行带时间戳的日志。
快捷键：`F5` 重连、`Ctrl+D` 断开、`Ctrl+L` 清空日志、`Ctrl+Enter` 重发设置。

## 命令行

```powershell
python DM3068_Python_Control.py --selftest
python DM3068_Python_Control.py --selftest --host 192.168.66.84 --port 5555
python DM3068_Python_Control.py --host 192.168.1.84 --interval 0.5
```

`--selftest` 不开界面：连接 → 打印 IDN → 配置 DCV/AUTO/NPLC 10 → 读 5 次 →
打印每次的读数（带单位）和 `:SYST:ERR?`。成功返回 0，失败返回 2。

## 程序内复用

```python
import DM3068_Python_Control as dm

link = dm.InstrumentLink("192.168.66.84", 5555)
link.open()
print(link.identify())            # CMDS AGILENT + *CLS + *IDN?
for cmd in dm.build_commands(dm.default_settings()):
    link.write(cmd)               # :CONF:VOLT:DC / :VOLT:DC:NPLC 10 / :VOLT:DC:RANG:AUTO ON
value = dm.parse_reading(link.query(":READ?"))
print(dm.scale_value("voltage", value))   # 例如 (12.8547, 'mV')
print(link.drain_errors())        # :SYST:ERR?，正常返回 []
link.close()
```

自定义设置：

```python
settings = dm.default_settings()
settings.update(function="2WR", auto=False, range_label="200 Ω",
                range_value="200", nplc="1")
for cmd in dm.build_commands(settings):
    print(cmd)   # :CONF:RES / :RES:NPLC 1 / :RES:RANG:AUTO OFF / :RES:RANG 200
```

## SCPI 命令表

| 命令 | 作用 |
|---|---|
| `CMDS AGILENT` | 切到 Agilent 命令集 |
| `*IDN?` | 型号 / 序列号 / 固件 |
| `*CLS` | 清状态和错误队列 |
| `:CONF:VOLT:DC` / `:CONF:VOLT:AC` | 直流 / 交流电压 |
| `:CONF:CURR:DC` / `:CONF:CURR:AC` | 直流 / 交流电流 |
| `:CONF:RES` / `:CONF:FRES` | 两线 / 四线电阻 |
| `:CONF:CAP` / `:CONF:FREQ` / `:CONF:PER` | 电容 / 频率 / 周期 |
| `:<功能>:NPLC 0.02\|0.1\|1\|10` | 积分时间（只 DCV/DCI/RES/FRES） |
| `:<功能>:RANG <值>` | 固定量程（频率/周期用 `:FREQ:VOLT:RANG` / `:PER:VOLT:RANG`） |
| `:<功能>:RANG:AUTO ON\|OFF` | 自动量程 |
| `:READ?` | 触发一次测量并取回读数 |
| `:SYST:ERR?` | 错误队列，`0,"No error"` 为正常 |
| `:FUNC?` | 当前功能，如 `"VOLT"`、`"RES"` |

## 不要这样做

- **不要在电容 / 频率 / 周期模式下、信号不满足条件时反复 `:READ?`**：会让仪表
  SCPI 解释器卡死，只能断电重启。界面已经对这三个功能关闭自动轮询。
- 不要同时开两个客户端（包括本面板 + Ultra Sigma / Java WebControl）。
- 不要假设仪表一定在 Agilent 模式；用 `CMDS AGILENT`（本程序已内置）。
- 不要用 `:FREQ:RANG`（会报 `-110 Command header error`），要用 `:FREQ:VOLT:RANG`。

## 给 AI 的提示词

```text
这是 RIGOL DM3068 万用表控制包（LAN SCPI，默认 192.168.66.84:5555）。
需要一次性读数时运行：python DM3068_Python_Control.py --selftest --host 192.168.66.84
需要复用连接时 import DM3068_Python_Control，用 InstrumentLink + :READ?。
连接是独占的：先确认没有别的程序占着仪表的 LAN 会话。
不要把仪表切到电容/频率/周期后反复读；读数以 :READ? 的返回值为准。
```
