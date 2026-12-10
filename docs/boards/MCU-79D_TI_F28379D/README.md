# MCU-79D：TI LaunchPad F28379D 主控开发板

- **型号编号**：`MCU-79D`
- **类型**：主控板（DSP）
- **总数量**：1 块
- **核心芯片**：TI TMS320F28379D（双核 C28x + CLA，适合高精度数字电源/逆变/PFC 控制）
- **归档资料**：
  - [LaunchPAD-F28379D快速入门指南.pdf](./LaunchPAD-F28379D快速入门指南.pdf)
  - [LaunchPAD-F28379D快速入门指南_英.pdf](./LaunchPAD-F28379D快速入门指南_英.pdf)
  - [LaunchPAD-F28379D详细指南.pdf](./LaunchPAD-F28379D详细指南.pdf)
  - [LaunchPAD-F28379D详细指南_英.pdf](./LaunchPAD-F28379D详细指南_英.pdf)

## 实体单板台账

| 实体编号 | 状态 | 备注 |
| :--- | :--- | :--- |
| `MCU-79D-01` | 新到研究中 | 官方开发板，待整理常用 ePWM / ADC / UART 引脚映射表 |

## 板载指示灯约定

在本板上编写或修改固件时，统一使用下面的分工。GPIO 初始化时先写入高电平，再设为输出，使两灯从熄灭状态启动。

| 灯 | MCU 引脚 | 点亮电平 | 用途 |
| --- | --- | --- | --- |
| 蓝灯 `D10` | `GPIO31` | 低 | 运行灯。程序运行时以 `2 Hz` 闪烁，每 `250 ms` 翻转一次，亮灭周期 `500 ms`。 |
| 红灯 `D9` | `GPIO34` | 低 | 故障灯。固件检测到故障后点亮，正常时熄灭。故障条件及清除逻辑由各工程定义。 |

引脚、颜色和驱动电路见 [TI LaunchPad 用户指南第 13 页](https://www.ti.com/lit/ug/sprui77c/sprui77c.pdf#page=13)。
