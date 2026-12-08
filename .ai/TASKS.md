# 任务看板（TASKS）

> 状态约定：`待开始` / `进行中` / `待验证` / `已完成` / `阻塞`
> 负责人约定：`Antigravity`（主领）/ `Codex`（主力写代码）/ `DeepSeek`（批量重复任务）/ `User`（硬件操作与实测）

| 任务 ID | 任务名称 | 所属模块 | 负责人 | 状态 | 依赖 | 备注 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| T-001 | 搭建 27DS 目录骨架、交接文档与本地 Git 基线 | 基建 | Antigravity | 已完成 | 无 | 已完成初始提交 |
| T-002 | 双 AI 接力验真测试（Codex / DeepSeek 读状态） | 基建 | User + Codex/DeepSeek | 待开始 | T-001 | 新会话输入“继续”验证接手效果 |
| T-003 | 登记独立板卡编号与原理图，更新当前桌面接线状态 | 硬件档案 | User + Antigravity | 待开始 | T-001 | 补充 `docs/boards/` 与 `docs/HARDWARE_PROFILES.md` |
| T-004 | 确认 Codex / DeepSeekHarness 本机 CLI 路径并建立调度脚本 | 基建 | Antigravity + User | 待开始 | T-002 | 便于主领 AI 通过 CLI 派活并自动归档日志 |
| T-005 | 导入或初始化首个固件工程与仪器控制包 | 软件 | Antigravity + Codex | 待开始 | T-003 | `firmware/` + `host/` |
