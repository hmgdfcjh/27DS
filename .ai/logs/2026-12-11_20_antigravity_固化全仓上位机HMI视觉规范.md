# 2026-12-11_20 | Antigravity | 固化全仓上位机 HMI 视觉规范

## 背景与目标
- 用户认可重构后的 `79D` 精密仪器 HMI 风格上位机，要求将该视觉与交互规范写入仓库约束，让后续所有 AI（Antigravity / Codex / DeepSeek）生成的上位机保持统一水准。

## 落地改动
1. **新增规范文档 `docs/HOST_GUI_STYLE_GUIDE.md`**：
   - 定义默认深色（Obsidian Lab Dark）与浅色（Swiss Lab Light）完整语义色板。
   - 规定等宽数字字体（`Cascadia Mono`）、中文 UI 字体（`Microsoft YaHei UI`）与工业几何单位字体（`Bahnschrift`）。
   - 明确 Windows HiDPI 缩放、DWM 原生深/浅色标题栏融色、内置矢量窗口图标与静默 `start_*.bat` 启动要求。
   - 明确标准四段式布局（顶部命令栏 / 链路状态条 / 双路主仪表+实时趋势图+桥接条 / 语义控制与回读区）及可复用的基准代码入口（`firmware/TI_79D/F28379D_BOOST_DualDC/monitor.pyw`）。
   - 列出禁止反模式清单（禁止默认灰底 `ttk.LabelFrame`、原生 `tk.Scale`、暗色下白底 `ttk.Combobox`、无语义区分按钮、默认 Tk 羽毛图标）以及防误触发铁律与实窗截图验收要求。
2. **写入总规则与决策台账**：
   - `AGENTS.md` 第 2 节登记 `docs/HOST_GUI_STYLE_GUIDE.md`，第 4 节新增第 6 条强制红线，确保三端 AI 开工即自动加载约束。
   - `.ai/DECISIONS.md` 追加 `D-014` 永久记录。
