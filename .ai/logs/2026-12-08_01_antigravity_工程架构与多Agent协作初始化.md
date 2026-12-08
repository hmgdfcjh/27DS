# 对话归档：2026-12-08_01 | Antigravity | 工程架构与多 Agent 协作初始化

- **时间**：2026-12-08 20:33 ~ 21:01
- **AI 客户端**：Antigravity（Gemini，主领 AI）
- **分支 / 提交**：`main`（Initial commit）

## 1. 用户诉求与背景
- 筹备 27电赛软件工程，在 `C:\Users\hmg\Desktop\27DS` 搭建基于 **Antigravity（Gemini）+ Codex（GPT）+ DeepSeekHarness（DeepSeek）** 的多 Agent 协作工程。
- 基于参考文档 [多agent方案.pdf](../../docs/ref/多agent方案.pdf) 建立 5 个交接文件与本地 Git 协作机制。
- 需要适配电赛场景：多套独立编号板卡（主控板、采样板、功率板）、实时接线切换、多版本软件、通用仪器控制包与工程专属上位机。

## 2. 本轮达成的关键结论
1. **Git 策略**：先纯本地运行（签名 `hmg <hmg@27ds.local>`，默认分支 `main`），暂不上云、暂不用 `git worktree`；后续按需关联用户现有 GitHub 私有仓库备份。
2. **规则统一入口**：三端共用根目录同一个 `AGENTS.md`；暂不做自动 `git commit` 类 Hook，后续 CLI 调用采用统一包装脚本注入状态并自动归档日志。
3. **团队分工**：Antigravity 主领统筹与 CLI 调度；Codex 负责主力编码；DeepSeek 负责量大、重复、单一型任务。
4. **目录定案**：
   - `.ai/` 存 4 个交接文件 + `.ai/logs/` 存每次对话记录；
   - `docs/HARDWARE_PROFILES.md` 代表当前实时接线状态，`docs/boards/` 按独立编号归档板卡说明与原理图，`docs/ref/` 存参考资料；
   - `firmware/` 存固件仓库且对应上位机放在各自工程目录内；
   - `host/` 专门存放通用仪器控制包。

## 3. 本轮实际落地动作
- 重命名 `.AI` → `.ai`，移动 `多agent方案.pdf` → `docs/ref/多agent方案.pdf`。
- 初始化本地 Git 仓库（`main` 分支）并配置全局 `user.name` / `user.email`。
- 创建 `AGENTS.md`、`.gitignore`、`.ai/{STATE,TASKS,HANDOFF,DECISIONS}.md`、`.ai/logs/{README,本日志}.md`、`docs/HARDWARE_PROFILES.md`、`docs/boards/README.md`、`firmware/README.md`、`host/README.md`。
- 完成本地仓库首次基线提交。

## 4. 下一步建议
- 执行双 AI 接力验真：在 Codex 或 DeepSeekHarness 中打开本工程并发送“继续”，确认其能准确读取当前状态与待验证项。
