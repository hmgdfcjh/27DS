# 2026-12-11_22 | Antigravity | 重命名 BUCK 工程并合并 main 推送上云

## 背景与目标
- 用户确认 `79D_BOOST` 分支实际固件为 Buck 拓扑，要求先将 `F28379D_BOOST_DualDC` 重命名为 `F28379D_BUCK_DualDC` 防止误导其他 AI，再连同 `host/DM40A` 一起合并到 `main`，删除旧分支、打里程碑标签并推送 GitHub `origin`。

## 执行记录
1. **目录与配置重命名**：
   - 优雅关闭原运行中的旧路径 `monitor.pyw`（PID 31832），清理旧 `CPU1_LAUNCHXL_FLASH/` 与 `__pycache__/` 缓存，通过 `git mv` 将 `firmware/TI_79D/F28379D_BOOST_DualDC` 重命名为 `F28379D_BUCK_DualDC`。
   - 更新 `.project`、`.cproject`、`README.md`、`AGENTS.md`、`docs/HOST_GUI_STYLE_GUIDE.md`、`docs/HARDWARE_PROFILES.md`、`docs/boards/SMP-27AD_27电赛交直流采样板/README.md`、`firmware/README.md`、`目录结构.md` 与 `.ai/DECISIONS.md` 全部路径引用。
   - 验证 `.project`/`.cproject` XML 解析正常，`py_compile` 检查 `monitor.pyw`、`DM40A_Control.pyw`、`dm40a.py` 全通过。
2. **补全 `codex/dm40a-host` 历史协作文档**：
   - 补回 `.ai/logs/2026-12-10_13_codex_DM40A蓝牙上位机.md` 与 `HANDOFF.md` 实机联调记录；
   - 顺延补录 `TASKS.md`（`T-013`、`T-014`）与 `DECISIONS.md`（`D-015`），无编号冲突。
3. **合并、打标签、清理分支与上云**：
   - 快进合并至 `main`，打里程碑标签 `v0.2-79d-buck-hmi-dm40a`，删除 `79D_BOOST` 与 `codex/dm40a-host`，推送 `main` 与标签至 `origin`。
   - 提示：后续若在 CCS 中继续编译，需重新原位导入 `firmware/TI_79D/F28379D_BUCK_DualDC`（取消勾选 Copy projects into workspace）。
