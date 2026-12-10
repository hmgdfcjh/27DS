# KORAD KA6003P 可编程电源控制面板

双击 **`启动_KA6003P控制面板.cmd`** 即可打开（自动找 Python：`py` → `pythonw` →
DeepSeek Harness 自带运行时），串口自动识别，连上就能用。

## 界面

```
KA6003P  可编程电源 · 0~60 V / 0~3 A   ● 已连接 COM6   端口[COM6 ▾] [刷新] [断开]
KORAD KA6003P V5.9 SN:03118866
┌ 实际输出（回读） ──────────────────────────────── 设定 12.00 V ┐
│   12.013 V                                          限流 0.500 A │
│    0.000 A                                                      │
└─────────────────────────────────────────────────────────────────┘
设定电压 [12.00] [-1][-0.1][+0.1][+1] [设定] [5V][12V][24V][60V]
设定限流 [0.500] [设定] [0.1A][0.5A][1A]            [OCP 开] [输出 关]
日志：→ VSET1:12.00 …
```

- **实际输出是回读值**（`VOUT1?` / `IOUT1?`），不是“只代表发过命令”；
  连接后每 300 ms 刷新一次。
- 顶部会显示 `*IDN?` 回包，能确认连的是哪台电源。
- 端口自动识别：程序对每个 COM 口发 `*IDN?`，只接受回包含 `KORAD`/`KA6003` 的那个，
  所以不会误连 DAPLink（COM11）或 ST-Link（COM5）。

## 重要坑：输出开着时改电压不生效

KA6003P V5.9 的固件在**输出打开状态**下收到 `VSET1:` 只会改设定值（`VSET1?` 会变），
但实际输出不会跟着变，必须 `OUT0` → `OUT1` 重新使能才生效。

本面板已经处理：输出开着时点“设定”，会自动关一下输出再打开，并在日志里写
`（已关-开输出，让新电压生效）`。命令行和校准脚本也走同样的逻辑。

## 命令（KORAD KA 系列，9600 8N1，`\n` 结尾）

| 命令 | 作用 |
|---|---|
| `VSET1:xx.xx` | 设定电压 0~60 V |
| `ISET1:x.xxx` | 设定限流 0~3 A |
| `OUT0` / `OUT1` | 输出关/开 |
| `OCP0` / `OCP1` | OCP 关/开 |
| `VSET1?` `ISET1?` `VOUT1?` `IOUT1?` `*IDN?` | 查询（V5.9 实测都支持） |

`STAT1?` / `OCP1?` / `OVP1?` 在 V5.9 上**没有回包**，面板不使用它们。

## 命令行

```powershell
python KA6003P_Control.py --idn
python KA6003P_Control.py --set-voltage 12.5
python KA6003P_Control.py --set-current 0.5
python KA6003P_Control.py --output on
python KA6003P_Control.py --output off
python KA6003P_Control.py --ocp on
python KA6003P_Control.py --port COM6 --set-voltage 12.5 --output on
```

每条设定命令都会打印回读值，最后打印 `实际输出`，例如：

```text
已连接 COM6：KORAD KA6003P V5.9 SN:03118866
VSET1:12.50 -> 回读 12.50
实际输出：12.5 V / 0.0 A
```

## 依赖

只用 Python 3 标准库（`ctypes` 调 Win32 串口 + `tkinter`），**不需要 pyserial**，
也不需要 `pip install`。文件位于本目录：

```
KA6003P_Control.py              面板 + 命令行（本文件）
启动_KA6003P控制面板.cmd          双击启动
KA6003P_Control_old_oneway.py   旧版“只发不收”脚本，留档
```

## 排错

- **打不开端口**：面板会占着 COM 口，先关掉再开别的程序（校准脚本也一样）。
- **找不到设备**：点“刷新”，手动选端口后点“连接”；确认 USB 线是带数据的那种。
- **回包是乱码/没有回包**：确认波特率 9600，且电源后面板显示的不是“远程”锁死状态。
