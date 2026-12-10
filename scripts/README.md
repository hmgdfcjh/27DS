# 多 Agent CLI 调度脚本（scripts）

## `dispatch-agent.ps1`

用于由主领 AI（Antigravity）或用户统一通过命令行调用 **Codex** / **DeepSeekHarness**，自动处理 UTF-8 编码、注入项目上下文提示，并将结果自动归档到 `.ai/logs/YYYY-MM-DD_NN_<agent>_<主题>.md`。

### 常用示例

1. **派 Codex 执行只读核查任务**（默认 `-Mode read-only`）：
```powershell
.\scripts\dispatch-agent.ps1 -Agent codex -Topic "核对状态" -Task "读取 .ai/STATE.md 并总结下一步"
```

2. **派 Codex 修改代码**（开启工作区写权限）：
```powershell
.\scripts\dispatch-agent.ps1 -Agent codex -Topic "编写ADC驱动" -Mode workspace-write -ReasoningEffort high -Task "在 firmware/... 中实现 DMA 采样并自测编译"
```

3. **派 DeepSeekHarness 执行批量任务**（需先配置 `DEEPSEEK_API_KEY`）：
```powershell
$env:DEEPSEEK_API_KEY = "<你的API Key>"
.\scripts\dispatch-agent.ps1 -Agent deepseek -Topic "批量检查文档" -Mode read-only -Task "检查 docs/ 下所有 Markdown 表格格式"
```

### 实测注意事项
- **Codex CLI**：脚本内部固定使用 `--ignore-user-config -c windows.sandbox="unelevated"`，规避了 `~/.codex/config.toml` 中桌面端管道（`node_repl`）与提权沙盒（`elevated`）在无交互终端下挂起的问题，同时正常复用 Codex 本机登录态。
- **DeepSeekHarness CLI**：脚本自动读取 Windows 环境变量 `DEEPSEEK_API_KEY`，并通过临时 `--patch` 禁用本地凭据库（避免桌面端旧 Key 覆盖）与账号通道，固定走官方 API Key 通道（`provider: deepseek-official`，`model: deepseek-flash`），实测约 5 秒返回。
