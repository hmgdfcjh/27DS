# DM40A 联调接口

## 文件与入口

- `DM40A_Control.pyw` 是 Tkinter 图形上位机，BLE 后台线程只通过队列向 Tk 主线程传递读数和状态。
- `dm40a.py` 提供 `scan_meters()`、`stream_readings(device, on_reading, on_ready)` 和独立的 `decode_reading(frame)`。扫描返回设备名和 Bleak `BLEDevice`，传入设备对象可直接连接。取消轮询协程会退出 BLE 上下文并释放连接。
- `requirements.txt` 固定本机验证用的 Bleak 版本。Windows 使用 Bleak 的 WinRT 后端。

## 实机协议

本机 DM40A 使用 BLE GATT 服务 `FFF0`。打开 `FFF1` 通知后，通过 `FFF3` 无响应写入。以下为同一台表验证过的命令和帧格式。

| 用途 | 主机发送 | 万用表回复 |
| --- | --- | --- |
| 识别设备 | `AF FF FF 00 00 53` | `DF FF FF 00 03 05 03 41 D7`，其中 `05 03 41` 表示 DM40A |
| 读取主显示 | `AF 05 03 09 00 40` | `DF 05 03 09 0B` 加 11 字节载荷和 1 字节校验 |

轮询一问一答，正常间隔约 250 ms。接收端支持分段和连续帧，检查长度以及全帧字节和模 256 为零。小端载荷含档位、状态、主读数的符号与小数位。计数 `0xFFFF` 显示为 `OL`。真实直流电压帧 `DF 05 03 09 0B 30 04 00 00 19 FF FF FF FF 00 00 BC` 解码为 `-0.0000 V`。

UUID 对照了 [DM40 Wireless 的实机配置](https://github.com/Urobotos/DM40-Wireless/blob/b6dd1edef882bc283086a638b03d7e9872306b30/core/config.py)，主读数的字段布局参照 [社区协议分析的 DM40 章节](https://gist.github.com/holly-hacker/dfa54111cbdbe72f97bf5fcd02441307#dm40--digital-multimeter)。本程序通过广播名称和识别响应选择 DM40A，扫描结果里的设备地址仅用于当次连接。
