# 当前进度（STATE）

> 所有 AI 开工前必读，收工或遇到阻塞时必须更新本文件。

- **当前阶段**：全部初期建库与基线整理任务（`T-001` ~ `T-005`）已 100% 完成，仓库处于干净基线状态，随时可进入具体课题开发或实机调试。
- **当前分支**：`main`
- **当前激活硬件平台**：当前未接线（已完成 4 大类 / 15 型号 / 33 块实体板卡建档，见 [HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md) 与 [板卡编号数据库.txt](../docs/板卡编号数据库.txt)）
- **当前目标**：新会话中由用户提供当前桌面实物接线与首个实战课题，主领 AI 更新 `docs/HARDWARE_PROFILES.md` 并切出开发分支开工。
- **最近改动**：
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
  - **【云端备份已到位】**：`origin`（`git@github.com:hmgdfcjh/27DS.git`）已成功接收 `main` 与 `v0.1-baseline`；`git ls-remote origin` 与 `git push` 走 SSH-443 + Windows OpenSSH 秒通。
  - **【全仓工作区干净】**：`T-001` ~ `T-005` 全部完成，双 CLI（Codex + DeepSeek）调度与自动日志归档均经实战验证。
  - **【源码防误杀核验】**：确认 `PFC_SinglePhaseACDC_F407VG/SYSTEM/DEBUG/serial_debug.c` 与 `.h` 已正确纳入 Git 跟踪，且 Keil/CubeIDE/CCS 编译产物均被有效过滤。
- **待验证**：
  - **【实物接线与首个课题】** 下一次上电搭线前，由用户在新会话告知所用板卡编号及引脚连线，主领 AI 更新 `docs/HARDWARE_PROFILES.md` 后再切新分支 `feat/<课题>` 启动编码。
- **当前阻塞**：无
- **下一步**：
  1. 新会话接收用户提供的桌面接线组合与目标课题，更新 `docs/HARDWARE_PROFILES.md`（核对板卡原理图、隔离地 `GND1/GND2` 与已知缺陷）。
  2. 基于 `main` 切出独立功能分支（`feat/<课题>`）启动开发，并在阶段完成后同步 `git push` 备份至云端。
- **更新人与时间**：Antigravity（Gemini） | 2026-12-10 16:29
