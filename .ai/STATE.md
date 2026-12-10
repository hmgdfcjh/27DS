# 当前进度（STATE）

> 所有 AI 开工前必读，收工或遇到阻塞时必须更新本文件。

- **当前阶段**：`79D_BOOST` 已登记控制线、双路采样和主回路接线。实际接入方向对应 Buck，目标工作模式待确认。输出空开断开，驱动和主电源的当前输出状态待核对。
- **当前分支**：`79D_BOOST`（基于 `main` 的 `aa2b4af`）
- **当前激活硬件平台**：`MCU-79D-01` + `SMP-27AD-03/04`（DC）+ `PSU-26V14-01` + `PWR-26BB-01`。`03` 测输入，`04` 测输出，两路均在负极回线测电流。`KA6003P` 供主回路，输出经断开的空开接 `200 Ω`。详见 [HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md)。
- **当前目标**：确认目标模式、两个低端电流通道的 `I−` 端点、实际供电接法和上电状态。
- **最近改动**：
  - **[2026-12-10 23:08 | Codex]** 登记 `KA6003P` 正极接 `VIN+`、`03 I+` 接 `VIN−`、`04 I+` 接 `VOUT−`。对照 PCB 丝印和原理图，电源接 `U3/HV+`、负载在 `U5/LV+` 一侧，对应 Buck 端口方向。
  - **[2026-12-10 23:03 | Codex]** 按用户说明记录功率板输入和输出接线端的电压测点、低端电流、`U1/U2` 短接、学生稳压电源和 `KA6003P` 的供电分工，以及空开与 `200 Ω` 负载。
  - **[2026-12-10 22:53 | Codex]** 按用户反馈登记两块采样板的 Boost 测量位置及电流通道接入状态，更新硬件档案的旧同源标定接线描述。
  - **[2026-12-10 22:50 | Codex]** 按用户确认将 `PWR-26BB-01` 的 `PH`、`PL`、`DIS`、控制地登记至 `docs/HARDWARE_PROFILES.md`。驱动和主回路供电线的物理连接待确认。
  - **[2026-12-10 18:04 | Codex]** 修改 `start_monitor.bat`，通过 `start` 异步启动 `pyw.exe`，或用 `pythonw.exe` 作备用。BAT 启动后退出，统一要求已写入 `AGENTS.md`。
  - **[2026-12-10 17:59 | Codex]** `main.c` 增加 79D 板载指示灯。蓝灯 `D10/GPIO31` 每 `250 ms` 翻转，红灯 `D9/GPIO34` 在 ADC 窗口缺点时常亮并在完整窗口后熄灭。后续固件统一要求已写入 `AGENTS.md` 和板卡档案。
  - **[2026-12-10 17:50 | Codex]** 按用户要求重新烧录 `d8025f0` 对应的已标定双路固件。DSLite 校验通过并启动 CPU1，`COM18` 收到连续 5 帧 `BOOSTDC2`，每帧 `1000/1000` 点。详见[重复烧录记录](./logs/2026-12-10_10_codex_79D标定固件重新烧录.md)。
  - **[2026-12-10 17:45 | Codex]** 用 KA6003P 作为电压源，DM3068 实测为参考，对 `03/J21` 与 `04/J3` 各做 8 点拟合。参数写入 `voltage_calibration.h`，`main.c` 输出 `BOOSTDC2` MCU 换算值，`monitor.pyw` 支持直接显示并兼容 `BOOSTDC1`。
  - **[2026-12-10 17:31 | Codex]** 用 XDS100v2 将 `ec4d4ce` 对应的固件烧录至 `C28xx_CPU1`，采用程序所需扇区擦除，烧录后校验通过并启动。上位机已连接 `COM18`。
  - **[2026-12-10 17:27 | Codex]** 新增独立 CCS 工程 `F28379D_BOOST_DualDC`。`main.c` 实现 `10 kHz` 差分采样和每 `100 ms` 的原始 ADC 遥测，`monitor.pyw` 显示两路电压、压差、原始码值和链路状态。同步更新目录结构、接线档案、任务看板和协议记录。
  - **[2026-12-10 17:11 | Codex]** 新增 [实物接线记录模板](../docs/HARDWARE_WIRING_TEMPLATE.md)，在 `AGENTS.md` 添加入口。在硬件档案登记电源、测点与 ADC 映射，将 `J21-5/7` 的信号名校正为 `ADCIND2/3`。
  - **[2026-12-10 16:44 | Codex]** 按用户指定名称从 `main` 建立并切换至本地分支 `79D_BOOST`，同步状态、交接记录和对话归档。
  - **[2026-12-10 16:29 | Antigravity]** 完成首次 GitHub 私有仓库上云备份（`git@github.com:hmgdfcjh/27DS.git`，已推送 `main` 与里程碑标签 `v0.1-baseline`）；固化 SSH-443（`~/.ssh/github_27ds`）+ Windows OpenSSH（`core.sshCommand`）免弹窗推送方案并更新 `D-002`。
  - **[2026-12-10 15:58 | Antigravity + DeepSeek CLI]** 完成 T-005 软件基线排雷、盘点与分批入库：
    - 清理 3 个历史备份 ZIP（70.2 MB）、`PM98系列通用通讯软件`（72.4 MB）、旧 `.codegraph/` / `.omo/`（17+ MB）及两处空 `.agents/` 目录。
    - 升级 [.gitignore](../.gitignore)（过滤 `OBJ/`、`Output/`、`CPU1_LAUNCHXL_FLASH/`、`.clangd/`、`screenshots/`、`debug_captures/` 等，并用 `!**/SYSTEM/DEBUG/**` 保护真实源码 `serial_debug.c/.h`）与 [.gitattributes](../.gitattributes)（标记 `*.lib`/`*.a`/`*.exe`/`*.dll`/`*.png`/`*.jpg` 为 binary）。
    - 通过 [scripts/dispatch-agent.ps1](../scripts/dispatch-agent.ps1) 调用 DeepSeek CLI 完成 4 个仪器控制包 + 11 个固件工程全量盘点（耗时 137.3s，自动归档 [2026-12-10_03_deepseek_T005批量盘点仪器包与固件工程.md](./logs/2026-12-10_03_deepseek_T005批量盘点仪器包与固件工程.md)）。
    - 审校编写 [host/README.md](../host/README.md) 与 [firmware/README.md](../firmware/README.md)，同步更新 [目录结构.md](../目录结构.md)（移除 `PM98系列通用通讯软件` 目录）。
    - 分两笔干净提交：先提交 `.gitignore`/`.gitattributes` + `host/` 仪器包基线，再提交 `firmware/` 11 个既有固件工程基线与交接文档。
  - [2026-12-10 12:50 | Antigravity] 打通 DeepSeekHarness CLI 自动归档闭环并将目录树升级为 `目录结构.md`。
  - [2026-12-10 12:40 | Antigravity] 完成 T-003 全量硬件板卡编号、28 份 PDF 归档与 `docs/板卡编号数据库.txt`。
- **已验证**：
  - **【上位机启动】**：旧上位机退出后，其 CMD 已结束。运行新版 BAT 后，确认启动 CMD 以退出码 `0` 结束，新的 `pythonw.exe` 图形窗口继续运行。
  - **【板载灯现场确认】**：用户确认蓝灯和红灯均正常。
  - **【指示灯固件】**：CPU1 Flash 全量构建 0 错误、0 警告，DSLite 烧录和校验通过。`COM18` 上位机在重启后收到完整的 `1000/1000` 点窗口。
  - **【标定、烧录与独立复测】**：CCS 全量构建 0 错误、0 警告，DSLite 烧录后校验通过。`COM18` 在 7 个独立点（`1/3.3/7.5/10/15/21/23 V`）收到 `BOOSTDC2`，实测相对 DM3068 的最大绝对偏差为 `03` 板 `2.496 mV`、`04` 板 `3.174 mV`。完成后确认 KA6003P 回到 `7.50 V / 0.200 A`、输出关闭。桌面操作由用户 Esc 停止时，原上位机已释放 `COM18` 供脚本使用。详见[标定记录](./logs/2026-12-10_09_codex_79D_BOOST双路电压标定.md)。
  - **【同源电压实测】**：`COM18` 连续窗口 `269–308` 全部有效，每窗 `1000/1000` 个点。`03/J21` 平均 `7.498067 V`，`04/J3` 平均 `7.523285 V`，`04` 高 `25.218 mV`（约 `0.34%`）。两路 ADC 窗口内峰峰值平均为 `6.775/126.55 LSB`，`04` 波动更大。详见[实测记录](./logs/2026-12-10_08_codex_79D_BOOST烧录与双路电压实测.md)。
  - **【构建与串口回环】**：CCS 原位导入并全量构建 `CPU1_LAUNCHXL_FLASH`，0 错误 0 警告，生成 `.out`。Python 语法检查和 Tk/pyserial 回环验证通过，覆盖正常、分段、异常、部分丢样、空窗口、接收超时和断开。系统枚举到 `XDS100 Class USB Serial Port (COM18)`。
  - **【文档核对】**：两块采样板的 DC 配置、辅助电源分域和 `J21` / `J3` 的 ADC 映射已对照仓库板卡档案、现有固件及 TI 引脚表核对。
  - **【云端备份已到位】**：`origin`（`git@github.com:hmgdfcjh/27DS.git`）已成功接收 `main` 与 `v0.1-baseline`；`git ls-remote origin` 与 `git push` 走 SSH-443 + Windows OpenSSH 秒通。
  - **【分支建立】**：开工时 `main` 工作区干净，`git switch -c 79D_BOOST main` 成功。
  - **【协作基线】**：`T-001` ~ `T-005` 全部完成，双 CLI（Codex + DeepSeek）调度与自动日志归档均经实战验证。
  - **【源码防误杀核验】**：确认 `PFC_SinglePhaseACDC_F407VG/SYSTEM/DEBUG/serial_debug.c` 与 `.h` 已正确纳入 Git 跟踪，且 Keil/CubeIDE/CCS 编译产物均被有效过滤。
- **待验证**：
  - **【工作模式】**：当前主回路按丝印从 `VIN` 供电、`VOUT` 取出，对应 Buck。上电前确认目标是 Buck 或按 Boost 方向重新核对接线。
  - **【采样接线】**：补录 `03/04` 低端电流的 `I−` 实际端点，确认电流符号、零点及量程。
  - **【功率板上电前】**：补录逻辑 `5V`、驱动 `12V` 的实际端子，确认 `KA6003P` 的设定电压、限流及输出状态。核对 `GND1` 与 `PV−` 隔离、`DIS` 复位时的关断状态、PWM 死区以及已知的 `12V` 回灌风险。
  - **【LED 故障触发】**：红灯缺样触发条件待实机故障测试。
  - **【供电与地线】**：补录学生电源输出电压和端子、MCU 供电接口及跳线状态，核对 MCU ADC 参考地是否经供电回流与 `GND1` 相连。
  - **【采样稳定性】**：核对 `04/J3` 的 ADC 波动来源。拟合和独立复测均在本次 `0–24 V` 台架范围内。
- **当前阻塞**：无。
- **下一步**：
  1. 确认目标工作模式，补录 `PWR-26BB-01` 供电信息和两路低端电流的 `I−` 端点。
  2. 核对 `DIS` 默认状态、PWM 死区、供电分域及已知回灌风险后，再验证功率级。
- **更新人与时间**：Codex | 2026-12-10 23:08
