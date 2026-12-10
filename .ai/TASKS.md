# 任务看板（TASKS）

> 状态约定：`待开始` / `进行中` / `待验证` / `已完成` / `阻塞`
> 负责人约定：`Antigravity`（主领）/ `Codex`（主力写代码）/ `DeepSeek`（批量重复任务）/ `User`（硬件操作与实测）

| 任务 ID | 任务名称 | 所属模块 | 负责人 | 状态 | 依赖 | 备注 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| T-001 | 搭建 27DS 目录骨架、交接文档与本地 Git 基线 | 基建 | Antigravity | 已完成 | 无 | 基线提交 `f5d5298` |
| T-002 | 双 AI 接力验真测试（Codex / DeepSeek 读状态） | 基建 | User + Codex/DeepSeek | 已完成 | T-001 | DeepSeek 21:03 通过，Codex 21:07 通过 |
| T-003 | 登记独立板卡编号与原理图，建立板卡数据库总表 | 硬件档案 | User + Antigravity | 已完成 | T-001 | 已完成 4 大类 / 15 型号 / 33 块单板编号、28 份 PDF 归档及 `docs/板卡编号数据库.txt`；当前桌面未接线，后续接线再更新 `HARDWARE_PROFILES.md` |
| T-004 | 确认 Codex / DeepSeekHarness 本机 CLI 路径并建立调度脚本 | 基建 | Antigravity + User | 已完成 | T-002 | 已建 `scripts/dispatch-agent.ps1`；Codex CLI 端到端通过。DSH `headless` 需系统环境变量 `DEEPSEEK_API_KEY`（桌面端配置不会同步至 headless） |
| T-005 | 盘点并纳入已有固件工程与 4 个通用仪器控制包 | 软件 | Antigravity + Codex | 待开始 | T-003 | 用户已拷贝 `host/` 4 个仪器控制包及 `firmware/ST_F4`、`firmware/TI_79D`，待盘点清理并建立基线提交 |
