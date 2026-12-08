# AI 对话记录归档（logs）

每次与单个 AI 完成一轮对话或通过 CLI 调用结束后，在此留存独立记录，方便事后溯源和查阅。

## 命名规范
`YYYY-MM-DD_NN_<agent>_<简短主题>.md`

- `YYYY-MM-DD`：日期
- `NN`：当日两位递增序号（`01`、`02`……）
- `<agent>`：`antigravity` / `codex` / `deepseek`
- `<简短主题>`：精炼概括本轮内容

> 每次新增日志后，请在 `.ai/HANDOFF.md` 的对应交接条目中附上本文件的相对链接。
