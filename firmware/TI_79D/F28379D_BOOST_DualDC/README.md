# 79D_BOOST 双路直流采样

本工程用于 `MCU-79D-01` 上的两块 `SMP-27AD` 直流采样板。两块板同测 `KA6003P` 的电压输出，上位机显示两路电压、压差、ADC 原始码值、有效采样数和串口状态。电流输入未接，界面只显示电流输出的诊断码值。供电和测点见[硬件接线档案](../../../docs/HARDWARE_PROFILES.md)。

| 采样板 | 电压差分输出 + / − | 电流差分输出 + / − |
| --- | --- | --- |
| `SMP-27AD-03` | `J21-1 ADCIND0` / `J21-3 ADCIND1` | `J21-5 ADCIND2` / `J21-7 ADCIND3` |
| `SMP-27AD-04` | `J3` 排内第 `9/6` 脚 `ADCINA2/3`（TI 编号 `29/26`） | `J3` 排内第 `8/5` 脚 `ADCINB2/3`（TI 编号 `28/25`） |

## 编译和运行

1. 在 CCS 原位导入 `F28379D_BOOST_DualDC`，取消勾选 **Copy projects into workspace**。工程通过相对路径引用旁边 `F28379D_DC_AC_DiffSample` 的启动代码、链接脚本与 DriverLib 静态库。本机使用 C2000 CGT `25.11.1.LTS`。若 C2000Ware 安装位置不同，在 CCS 的 Include Options 更新 DriverLib 头文件路径。
2. 构建 `CPU1_LAUNCHXL_FLASH`，生成 `CPU1_LAUNCHXL_FLASH/F28379D_BOOST_DualDC.out`。使用本工程的 `TMS320F28379D.ccxml` 通过板载 XDS100v2 加载到 CPU1。实测前按硬件档案核对 MCU 供电回流和 ADC 参考地。若 LaunchPad 是 Rev 1.1，先核对 `ADCINA2` 的已知板级问题。 [TI LaunchPad 修订说明](https://www.ti.com/lit/ug/sprui77c/sprui77c.pdf#page=3)
3. 双击 [start_monitor.bat](./start_monitor.bat)，选择 `XDS100 Class USB Serial Port` 后单击 **连接**。本机枚举为 `COM18`，以刷新后的设备列表为准。串口为 `115200 8N1`。上位机需要 Python 3.9 或更新版本及 `pyserial`，可用 `py -3 -m pip install pyserial` 安装依赖。

出现「等待 BOOSTDC1 采样帧」时，确认 MCU 已运行本工程固件，并核对板载 XDS100 串口通路。`KA6003P` 程控和主控遥测各走自己的串口。

## 采样与换算

- CPU Timer1 以 `10 kHz` 调度三个 ADC 模块的 16 位差分转换。每对输入先预充电一次，再读取第二次转换。每 `100 ms` 输出各通道的码值总和、最小值、最大值以及窗口有效样本数。
- `SMP-27AD-03` 沿用原 `J21` 拟合参数作参考，需复核。`SMP-27AD-04` 使用 `50.9:1` 标称分压、`3.000 V` ADC 基准及 `32768` 标称零点估算，待实测标定。两组参数位于 [monitor.pyw](./monitor.pyw) 的 `SCALE_03` 和 `SCALE_04`。
- 本工程为采样与只读遥测，功率板与电流输入的接线状态以硬件档案为准。

## 串口帧

每行是以 `CRLF` 结束的 ASCII CSV。将窗口内有效码值的总和 `sum` 除以样本数可得均值，`max − min` 为峰峰值。样本数为 `0` 时，四组统计字段均为 `0`。

```text
BOOSTDC1,序号,样本数,V03_sum,V03_min,V03_max,I03_sum,I03_min,I03_max,V04_sum,V04_min,V04_max,I04_sum,I04_min,I04_max
```
