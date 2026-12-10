# 当前进度（STATE）

> 所有 AI 开工前必读，收工或遇到阻塞时必须更新本文件。

- **当前阶段**：`79D_BOOST` 双路直流采样台架已登记，待核对供电回流并验证采样。
- **当前分支**：`79D_BOOST`（基于 `main` 的 `aa2b4af`）
- **当前激活硬件平台**：`MCU-79D-01` + `SMP-27AD-03/04`（DC）+ `PSU-26V14-01`。学生电源供辅助电源，两块采样板测同一个 `KA6003P` 输出。功率板和两路电流采样输入未接。详见 [HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md)。
- **当前目标**：统一记录实物接线，并据当前台架准备双路直流采样验证。
- **最近改动**：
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
  - **【文档核对】**：两块采样板的 DC 配置、辅助电源分域和 `J21` / `J3` 的 ADC 映射已对照仓库板卡档案、现有固件及 TI 引脚表核对。上电状态按用户报告登记，实机采样待验证。
  - **【云端备份已到位】**：`origin`（`git@github.com:hmgdfcjh/27DS.git`）已成功接收 `main` 与 `v0.1-baseline`；`git ls-remote origin` 与 `git push` 走 SSH-443 + Windows OpenSSH 秒通。
  - **【分支建立】**：开工时 `main` 工作区干净，`git switch -c 79D_BOOST main` 成功。
  - **【协作基线】**：`T-001` ~ `T-005` 全部完成，双 CLI（Codex + DeepSeek）调度与自动日志归档均经实战验证。
  - **【源码防误杀核验】**：确认 `PFC_SinglePhaseACDC_F407VG/SYSTEM/DEBUG/serial_debug.c` 与 `.h` 已正确纳入 Git 跟踪，且 Keil/CubeIDE/CCS 编译产物均被有效过滤。
- **待验证**：
  - **【供电与地线】**：补录学生电源输出电压和端子、MCU 供电接口及跳线状态，核对 MCU ADC 参考地是否经供电回流与 `GND1` 相连。
  - **【双 DC 采样】**：`J3` 在现有工程中仍按 AC 计算和校准。用于第二路 DC 时需适配并实测读数。
- **当前阻塞**：文档登记已完成，实机验证待核对供电与地线。
- **下一步**：
  1. 核对 MCU 与采样板 ADC 输出侧的参考地及实际供电连接。
  2. 按后续开发目标适配第二路 DC 处理，并用两板同时测量的 `KA6003P` 输出比较读数。
- **更新人与时间**：Codex | 2026-12-10 17:11
