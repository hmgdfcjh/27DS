# 交接日志与踩坑记录（HANDOFF）

> **按时间倒序记录**（最新交接写在最上方）。每次切换 AI、完成关键阶段或踩到硬件/驱动坑时追加一条，并附上对应 `.ai/logs/` 对话归档链接。

---

## 2026-12-08 21:00 | Antigravity（Gemini） → 待接手 AI

- **本次主题**：27电赛多 Agent 协作工程初始化
- **关联分支 / 提交**：`main`（Initial commit）
- **对话归档**：[2026-12-08_01_antigravity_工程架构与多Agent协作初始化.md](./logs/2026-12-08_01_antigravity_工程架构与多Agent协作初始化.md)
- **完成内容**：
  - 确立三 AI 分工（Antigravity 主领、Codex 写核心代码、DeepSeek 做批量重复任务）与单目录本地 Git 协作规范。
  - 建立目录结构：`.ai/`（含 `logs/`）、`docs/boards/`、`docs/ref/`、`firmware/`、`host/`。
  - 编写 `AGENTS.md`、`.gitignore`、4 个交接文件及 `docs/HARDWARE_PROFILES.md` 实时接线模板。
  - 初始化本地 Git 仓库（`user.name=hmg`，`user.email=hmg@27ds.local`，默认分支 `main`）。
- **关键提醒 / 踩坑预防**：
  - 原目录 `.AI` 已重命名为小写 `.ai`，以防 Windows/Git 大小写不一致；参考 PDF 已移至 `docs/ref/多agent方案.pdf`。
  - 当前系统 `PATH` 中尚未检测到 `codex` / `deepseek` CLI 命令，后续编写统一 CLI 调度脚本前需先确认安装路径。
  - 当前暂不上云（未配 GitHub remote），也暂不使用 `git worktree`。
- **交接给下一棒的动作**：
  - 如果你是 Codex 或 DeepSeekHarness 正在做**首次接力验真**：请简述你读取到的项目目标、目录分工、待验证项以及下一步建议，不要随意修改现有文件。
