# AI 接入说明：KA6003P（可回读版）

## 事实

- 设备：KORAD KA6003P，固件 V5.9，USB 串口 9600 8N1（本机 `COM6`，VID_0416&PID_5011）。
- **支持回读**：`*IDN?`、`VSET1?`、`ISET1?`、`VOUT1?`、`IOUT1?` 都有回包。
  旧版“完全不读取电源”的说明已作废。
- 不支持：`STAT1?`、`OCP1?`、`OVP1?`（V5.9 无回包）。

## 已知硬件坑（务必遵守）

> **输出打开时发送 `VSET1:` 不会改变实际输出电压**，只会改设定值；
> 必须 `OUT0` → `VSET1:` → `OUT1` 重新使能。

`KA6003P_Control.py` 的 `KA6003P.apply_voltage()` 与面板按钮都已内置这个“关-开重载”流程；
自写脚本改电压时也必须照做，否则会以为电源没响应。

## 允许的调用方式

```powershell
python KA6003P_Control.py --idn
python KA6003P_Control.py --set-voltage 12.5 --set-current 0.5
python KA6003P_Control.py --output on
python KA6003P_Control.py --output off
python KA6003P_Control.py --ocp on
python KA6003P_Control.py --port COM6 --set-voltage 12.5 --output on
```

程序内也可以 `import KA6003P_Control` 复用：

```python
import KA6003P_Control as P
port, psu = P.find_power_supply("COM6")   # 逐个端口 *IDN? 识别，不会误连 DAPLink
psu.apply_voltage(30.0)                   # 自动关-开重载
print(psu.read_voltage(), psu.read_current())
psu.output(False)
psu.close()
```

## 提示词

```text
这是 KA6003P 电源控制包（可回读）。允许设定电压/限流、开关输出、开关 OCP，
并可读取 VOUT1?/IOUT1? 作为实际输出。注意输出开着时改电压必须关-开重载，
否则实际电压不会变。不要声称 OCP/OVP 具体状态，V5.9 没有对应查询命令。
```
