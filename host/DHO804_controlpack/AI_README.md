# AI 接入说明

## 安全边界

本程序只实现 DHO804 截图协议：

1. 连接 `ws://192.168.66.72:9003`。
2. 发送唯一文本消息 `take_screenshot`。
3. 接收 JPEG。

源码中没有 SCPI、远程按键或仪器参数设置功能。

## AI 推荐读取方式

优先读取程序目录中的：

```text
latest.jpg
latest.json
```

`latest.jpg` 是最近一张示波器屏幕截图，`latest.json` 包含时间、尺寸、字节数和文件路径。

需要主动获取一张新截图时，运行：

```powershell
python DHO804_Screenshot.py --once
```

也可指定文件：

```powershell
python DHO804_Screenshot.py --once --output capture.jpg
```

浏览器界面运行时，本机程序可以请求：

```text
POST http://127.0.0.1:30720/api/capture
GET  http://127.0.0.1:30720/api/latest
GET  http://127.0.0.1:30720/latest.jpg
```

## JSON 字段

| 字段 | 含义 |
|---|---|
| `status` | 成功时为 `ok` |
| `timestamp` | 带时区的截图时间 |
| `instrument` | `RIGOL DHO804` |
| `host` / `port` | 截图通道地址 |
| `command` | 固定为 `take_screenshot` |
| `format` | 固定为 `JPEG` |
| `width` / `height` | 图片像素尺寸 |
| `bytes` | JPEG 文件大小 |
| `elapsed_ms` | 获取截图耗时 |
| `file` | 本次带时间戳的文件 |
| `latest_file` | 最近截图固定路径 |

## 可直接交给 AI 的提示词

```text
请查看本目录的 latest.jpg，分析示波器屏幕上的波形、测量值和告警。
可用 latest.json 判断截图时间。若需要新截图，只运行
python DHO804_Screenshot.py --once。
不要向示波器发送 SCPI、远程按键或设置命令。
```
