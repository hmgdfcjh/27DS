# 2026-12-21 | Codex | 79D 烧录接口与 DAPLink 兼容性

- 用户询问上次 GPIO 分类中遗漏的烧录接口，以及 DAPLink 是否可直接烧录 F28379D。
- [接口清单](../../docs/79D主控接口清单.md#jtag)补入 TI 14 针 JTAG 接法。PTP 物理脚 77～81 为专用 JTAG，XRSn 独立，未改变 GPIO 分配。外接 XDS110 是建议，旧板使用 USB-C 和板载隔离 XDS100v2。
- 标准 DAPLink 面向 Arm Cortex，不能直接用于 C28x 调试和程序下载。若有独立 3.3 V 串口，可配合 TI SCI Flash Kernel 评估串口烧录。GPIO42/43 仅作应用串口，默认 SCI-Boot0 用 84/85。
- 核对 TI 表 5-1、图 6-13、表 7-15、DAPLink 官方说明和 C2000Ware 双核串口烧录示例。Edge 验证三种屏宽及 GPIO 计数。尚未实测调试器、程序烧写、隔离或启动行为。
