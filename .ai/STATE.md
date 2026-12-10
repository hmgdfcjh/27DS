# 当前进度（STATE）

> 所有 AI 开工前必读，收工或遇到阻塞时必须更新本文件。

- **当前阶段**：硬件板卡资产建档与编号已完成（T-003 落地，当前桌面未接线）；准备进入软件工程与仪器控制包整理归档（T-005）。
- **当前分支**：`main`
- **当前激活硬件平台**：当前未接线（已完成 4 大类 / 15 型号 / 33 块实体板卡建档，见 [HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md) 与 [板卡编号数据库.txt](../docs/板卡编号数据库.txt)）
- **当前目标**：整理核查用户已放入工作区的 4 个仪器控制包（`host/`）及 `firmware/ST_F4`、`firmware/TI_79D` 既有程序并纳入 Git 管理（T-005）；待实物接线后更新 `docs/HARDWARE_PROFILES.md`。
- **最近改动**：
  - **[2026-12-10 12:50 | Antigravity]** 将根目录目录树迁移为 [目录结构.md](../目录结构.md)（删除旧 `目录结构.txt`）并同步写入 [AGENTS.md](../AGENTS.md)；彻底打通 DeepSeekHarness CLI 调度——在 [scripts/dispatch-agent.ps1](../scripts/dispatch-agent.ps1) 中内置临时 `--patch` 禁用本地旧凭据库（`credentials`）与账号通道（`llm-deepseek-account`），固定走 Windows 环境变量 `DEEPSEEK_API_KEY` 官方通道（`deepseek-official` / `deepseek-flash`），端到端实测通过（10.6s，退出码 `0`），自动归档 [2026-12-10_02_deepseek_DSH_CLI闭环验证.md](./logs/2026-12-10_02_deepseek_DSH_CLI闭环验证.md)。
  - **[2026-12-10 12:40 | Antigravity]** 完成 T-003 全量硬件板卡建档与编号：
    - 在 `docs/boards/` 创建 15 个型号目录，完整归档 28 份原理图 / PCB / 官方手册 PDF（含刚补齐的 `PWR-25INV3` 三相逆变资料），并为每类板卡生成含单板台账的 `README.md`。
    - 更新 [docs/boards/README.md](../docs/boards/README.md) 总索引、新增纯文本资产总账 [docs/板卡编号数据库.txt](../docs/板卡编号数据库.txt)，同步更新 [docs/HARDWARE_PROFILES.md](../docs/HARDWARE_PROFILES.md)（保持未接线状态，补充 `GND1/GND2` 与已知板卡安全红线）。
    - 新增决策 `D-004` 至 `.ai/DECISIONS.md`；复测 DSH CLI 连通性并记录诊断结论；归档日志 [2026-12-10_01_antigravity_硬件板卡建档编号与数据库生成.md](./logs/2026-12-10_01_antigravity_硬件板卡建档编号与数据库生成.md)。
  - [2026-12-08 21:21 | Antigravity] 完成 T-004 统一 CLI 调度脚本 `scripts/dispatch-agent.ps1` 及 Codex 端到端闭环验证。
- **已验证**：
  - `docs/boards/` 15 个型号目录、28 份原始手册/原理图/PCB PDF、15 份板卡 `README.md`、总索引与 `docs/板卡编号数据库.txt` 完整核对无遗漏。
  - **【双 CLI 调度全部端到端通过】**：
    - `dispatch-agent.ps1 -Agent codex`：通过（26.7s，退出码 `0`）。
    - `dispatch-agent.ps1 -Agent deepseek`：通过（10.6s，退出码 `0`，走 `DEEPSEEK_API_KEY` 官方通道 + 自动归档）。
  - **【工作区未提交改动说明（保留未动）】**：用户已预先拷贝至工作区的 `host/`（4 个仪器控制包：`DHO804`、`DM3068`、`KA6003P`、`PM9200`）、`firmware/ST_F4/`、`firmware/TI_79D/`、`firmware/ST_G4/` 本轮未改动也未提交，留待 T-005 专项验收整理。
- **待验证**：
  - **【实物接线】** 下一次上电搭线前，由用户告知所用板卡编号及引脚连线，更新 `docs/HARDWARE_PROFILES.md`。
  - **【T-005 软件整理】** 盘点 `host/` 4 个仪器控制包及 `firmware/ST_F4`、`firmware/TI_79D` 的工程结构、编译产物清理（配合 `.gitignore`）并建立软件初始基线提交。
- **当前阻塞**：无
- **下一步**：
  1. 开展 T-005：盘点并整理 `host/` 4 个仪器控制包与 `firmware/ST_F4`、`firmware/TI_79D` 现有代码（核对 `.gitignore` 防止编译产物入库），确认后纳入 Git 管理。
  2. 后续补板子或实物接线时，同步更新 `docs/boards/`、`docs/板卡编号数据库.txt`、`目录结构.md` 与 `docs/HARDWARE_PROFILES.md`。
- **更新人与时间**：Antigravity（Gemini） | 2026-12-10 12:50
