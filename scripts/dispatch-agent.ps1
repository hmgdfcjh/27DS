<#
.SYNOPSIS
    27电赛（27DS）统一多 Agent CLI 调度与日志自动归档脚本。

.DESCRIPTION
    由主领 AI（Antigravity）或用户在本地调用 Codex / DeepSeekHarness CLI 执行任务，
    自动注入当前项目上下文提示、处理 Windows PowerShell 5.1 UTF-8 编码、
    捕获纯净输出与 Git 变更摘要，并将本轮调用记录自动归档到 .ai/logs/。

.EXAMPLE
    .\scripts\dispatch-agent.ps1 -Agent codex -Topic "状态核对" -Mode read-only -Task "读取 .ai/STATE.md 并复述当前目标"

.EXAMPLE
    .\scripts\dispatch-agent.ps1 -Agent deepseek -Topic "校准脚本整理" -Mode workspace-write -Task "检查 host 目录下脚本注释规范"
#>

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('codex', 'deepseek')]
    [string]$Agent,

    [Parameter(Mandatory = $true)]
    [string]$Topic,

    [string]$Task,

    [string]$TaskFile,

    [ValidateSet('read-only', 'workspace-write')]
    [string]$Mode = 'read-only',

    [ValidateSet('low', 'medium', 'high')]
    [string]$ReasoningEffort = 'medium',

    [switch]$SkipStateHint,

    [switch]$NoLog
)

$ErrorActionPreference = 'Continue'
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
$OutputEncoding = $utf8NoBom
[Console]::OutputEncoding = $utf8NoBom
try { chcp 65001 | Out-Null } catch {}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$LogsDir = Join-Path $RepoRoot '.ai\logs'

# 读取任务文本
if ([string]::IsNullOrWhiteSpace($Task) -and -not [string]::IsNullOrWhiteSpace($TaskFile)) {
    if (-not (Test-Path $TaskFile)) {
        Write-Error "指定的任务文件不存在: $TaskFile"
        exit 2
    }
    $Task = [System.IO.File]::ReadAllText((Resolve-Path $TaskFile).Path, $utf8NoBom)
}
if ([string]::IsNullOrWhiteSpace($Task)) {
    Write-Error '必须通过 -Task 或 -TaskFile 提供任务内容。'
    exit 2
}

# 背景提示可以省略，职责和读写边界始终随任务下发。
$prefixLines = @()
if (-not $SkipStateHint) {
    $prefixLines += "27DS CLI 子任务，工作目录为 $RepoRoot。"
}
$prefixLines += '遵守根目录 AGENTS.md。开工必读 .ai/STATE.md 并检查 Git，涉及硬件时核对 docs/HARDWARE_PROFILES.md，涉及任务或架构时核对任务与决策。'
if ($Mode -eq 'read-only') {
    $prefixLines += '当前为 read-only，只回报结果，不得写入文件或提交 Git。'
} else {
    $prefixLines += '当前为 workspace-write，只修改任务明确分配的文件。'
}
$prefixLines += '主调度者统一负责归档、交接和受控提交，子任务不单独提交或重复写交接。'
$finalPrompt = ($prefixLines + @('--- 实际任务 ---', $Task)) -join "`n"

# 记录执行前 Git 状态
Push-Location $RepoRoot
try {
    $gitBranchBefore = (git rev-parse --abbrev-ref HEAD 2>$null)
    $gitHeadBefore = (git rev-parse --short HEAD 2>$null)
} finally {
    Pop-Location
}

# 准备临时输出文件
$tempDir = Join-Path ([System.IO.Path]::GetTempPath()) ("27ds_dispatch_" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $tempDir | Out-Null
$stdoutFile = Join-Path $tempDir 'stdout.txt'
$stderrFile = Join-Path $tempDir 'stderr.txt'
$lastMsgFile = Join-Path $tempDir 'last_msg.txt'

$startTime = Get-Date
$sw = [System.Diagnostics.Stopwatch]::StartNew()
$exitCode = -1
$cliPath = ''
$commandDesc = ''
$answerText = ''
$stderrText = ''
$noteText = ''

Push-Location $RepoRoot
try {
    if ($Agent -eq 'codex') {
        $codexCandidates = @(
            (Join-Path $env:USERPROFILE '.codex\plugins\.plugin-appserver\codex.exe')
        )
        $winAppsCodex = Get-ChildItem -Path 'C:\Program Files\WindowsApps' -Filter 'OpenAI.Codex_*' -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending |
            Select-Object -First 1
        if ($winAppsCodex) {
            $codexCandidates += (Join-Path $winAppsCodex.FullName 'app\resources\codex.exe')
        }
        $cliPath = $codexCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $cliPath) {
            Write-Error '未找到 codex.exe，请检查 Codex 安装路径。'
            exit 3
        }

        $commandDesc = "codex exec --ignore-user-config -c windows.sandbox=""unelevated"" -c model_reasoning_effort=""$ReasoningEffort"" -C ""$RepoRoot"" -s $Mode --color never --ephemeral -o <last_msg> -"
        $finalPrompt | & $cliPath exec `
            --ignore-user-config `
            -c 'windows.sandbox="unelevated"' `
            -c "model_reasoning_effort=""$ReasoningEffort""" `
            -C $RepoRoot `
            -s $Mode `
            --color never `
            --ephemeral `
            -o $lastMsgFile `
            - 1> $stdoutFile 2> $stderrFile
        $exitCode = $LASTEXITCODE

        if (Test-Path $lastMsgFile) {
            $answerText = [System.IO.File]::ReadAllText($lastMsgFile, $utf8NoBom).Trim()
        } elseif (Test-Path $stdoutFile) {
            $answerText = [System.IO.File]::ReadAllText($stdoutFile, $utf8NoBom).Trim()
        }
        if (Test-Path $stderrFile) {
            $stderrText = [System.IO.File]::ReadAllText($stderrFile, $utf8NoBom)
        }
        $noteText = 'Codex CLI 使用 --ignore-user-config + windows.sandbox="unelevated" 以避免桌面端管道/提权沙盒挂起；stderr 中若出现 arg0 清理 WARNING (os error 5) 属已知噪音。'
    }
    elseif ($Agent -eq 'deepseek') {
        $cliPath = Join-Path $env:LOCALAPPDATA 'Programs\DeepSeek Harness\resources\runtime\cli\bin\dsh.cmd'
        if (-not (Test-Path $cliPath)) {
            Write-Error "未找到 dsh.cmd: $cliPath"
            exit 3
        }

        if ([string]::IsNullOrWhiteSpace($env:DEEPSEEK_API_KEY)) {
            $regKey = [Environment]::GetEnvironmentVariable('DEEPSEEK_API_KEY', 'User')
            if ([string]::IsNullOrWhiteSpace($regKey)) {
                $regKey = [Environment]::GetEnvironmentVariable('DEEPSEEK_API_KEY', 'Machine')
            }
            if (-not [string]::IsNullOrWhiteSpace($regKey)) {
                $env:DEEPSEEK_API_KEY = $regKey
            }
        }
        if ([string]::IsNullOrWhiteSpace($env:DEEPSEEK_API_KEY)) {
            Write-Warning '当前环境未检测到 DEEPSEEK_API_KEY。请先在 Windows 用户环境变量或当前会话中设置 DEEPSEEK_API_KEY。'
        }

        # 生成临时 patch：绕开桌面端残留的旧凭据与账号通道，固定走 DEEPSEEK_API_KEY 官方通道
        $dshPatchFile = Join-Path $tempDir 'dsh_apikey.patch.yml'
        $dshPatchContent = @(
            '- id: authorization',
            '  disabled: true',
            '- id: credentials',
            '  disabled: true',
            '- id: llm-deepseek-account',
            '  disabled: true',
            '- id: agent-default-model',
            '  config:',
            '    provider: deepseek-official',
            '    model: deepseek-flash'
        ) -join "`n"
        [System.IO.File]::WriteAllText($dshPatchFile, $dshPatchContent + "`n", $utf8NoBom)

        $commandDesc = "dsh --profile headless --patch <apikey_patch> --permission-mode $Mode --approval-policy never -"
        $finalPrompt | & $cliPath --profile headless `
            --patch $dshPatchFile `
            --permission-mode $Mode `
            --approval-policy never `
            - 1> $stdoutFile 2> $stderrFile
        $exitCode = $LASTEXITCODE

        if (Test-Path $stdoutFile) {
            $answerText = [System.IO.File]::ReadAllText($stdoutFile, $utf8NoBom).Trim()
        }
        if (Test-Path $stderrFile) {
            $stderrText = [System.IO.File]::ReadAllText($stderrFile, $utf8NoBom)
        }
        $noteText = 'DSH CLI 使用临时 --patch 禁用本地 credentials 与 llm-deepseek-account，固定走 DEEPSEEK_API_KEY 环境变量（provider: deepseek-official, model: deepseek-flash）。'
    }
} finally {
    $sw.Stop()
    $gitBranchAfter = (git rev-parse --abbrev-ref HEAD 2>$null)
    $gitHeadAfter = (git rev-parse --short HEAD 2>$null)
    $gitStatusAfter = (git status --short 2>$null) -join "`n"
    Pop-Location
}

$elapsedSec = [math]::Round($sw.Elapsed.TotalSeconds, 1)

# 自动归档到 .ai/logs/YYYY-MM-DD_NN_<agent>_<topic>.md
$logPath = ''
if (-not $NoLog) {
    [System.IO.Directory]::CreateDirectory($LogsDir) | Out-Null
    $dateStr = $startTime.ToString('yyyy-MM-dd')
    $existing = Get-ChildItem -Path $LogsDir -Filter "${dateStr}_*.md" -File -ErrorAction SilentlyContinue
    $maxSeq = 0
    foreach ($f in $existing) {
        if ($f.Name -match "^${dateStr}_(\d{2})_") {
            $n = [int]$Matches[1]
            if ($n -gt $maxSeq) { $maxSeq = $n }
        }
    }
    $nextSeq = ($maxSeq + 1).ToString('00')
    $safeTopic = ($Topic -replace '[\\/:*?"<>|\s]+', '_').Trim('_')
    if ([string]::IsNullOrWhiteSpace($safeTopic)) { $safeTopic = 'cli_task' }
    $logFileName = "${dateStr}_${nextSeq}_${Agent}_${safeTopic}.md"
    $logPath = Join-Path $LogsDir $logFileName

    $statusBlock = if ([string]::IsNullOrWhiteSpace($gitStatusAfter)) { '（工作区干净）' } else { $gitStatusAfter }
    $answerBlock = if ([string]::IsNullOrWhiteSpace($answerText)) { '（无标准答复输出）' } else { $answerText }

    $stderrTail = ''
    if (-not [string]::IsNullOrWhiteSpace($stderrText)) {
        $lines = $stderrText -split "`r?`n"
        if ($lines.Count -gt 30) {
            $stderrTail = ($lines[($lines.Count - 30)..($lines.Count - 1)] -join "`n")
        } else {
            $stderrTail = $stderrText.Trim()
        }
    }

    $bt = '`'
    $mdLines = @(
        "# CLI 调度归档：${dateStr}_${nextSeq} | $Agent | $Topic",
        '',
        "- **执行时间**：$($startTime.ToString('yyyy-MM-dd HH:mm:ss'))（耗时 ${elapsedSec}s）",
        "- **目标 Agent**：${bt}${Agent}${bt}",
        "- **权限模式**：${bt}${Mode}${bt}",
        "- **退出码**：${bt}${exitCode}${bt}",
        "- **调用方式**：${bt}${commandDesc}${bt}",
        "- **Git 状态变化**：执行前 ${bt}${gitBranchBefore} @ ${gitHeadBefore}${bt} → 执行后 ${bt}${gitBranchAfter} @ ${gitHeadAfter}${bt}",
        ''
    )
    if (-not [string]::IsNullOrWhiteSpace($noteText)) {
        $mdLines += "- **说明**：$noteText"
        $mdLines += ''
    }
    $mdLines += @(
        '## 1. 下发任务',
        '',
        $Task,
        '',
        '## 2. Agent 最终答复',
        '',
        $answerBlock,
        '',
        '## 3. 子任务结束、父脚本归档前的工作区状态（`git status --short`）',
        '',
        '```text',
        $statusBlock,
        '```'
    )
    if ($exitCode -ne 0 -and -not [string]::IsNullOrWhiteSpace($stderrTail)) {
        $mdLines += @(
            '',
            '## 4. 诊断输出（stderr 末尾）',
            '',
            '```text',
            $stderrTail,
            '```'
        )
    }

    [System.IO.File]::WriteAllText($logPath, ($mdLines -join "`n") + "`n", $utf8NoBom)
}

# 清理临时目录
Remove-Item -Recurse -Force $tempDir -ErrorAction SilentlyContinue

# 输出简洁汇总给调用方
Write-Host "=== 27DS CLI Dispatch Result ==="
Write-Host "Agent      : $Agent"
Write-Host "Mode       : $Mode"
Write-Host "ExitCode   : $exitCode"
Write-Host "ElapsedSec : $elapsedSec"
if ($logPath) {
    Write-Host "LogFile    : $logPath"
    Write-Host "Handoff    : [调度记录](logs/$logFileName)"
    Write-Host "主调度者请核对日志，更新 .ai/HANDOFF.md 与 .ai/STATE.md，并复查归档后的 Git 状态。"
}
Write-Host "--- Answer ---"
if ($answerText) {
    Write-Host $answerText
} elseif ($stderrText) {
    Write-Host "(无 stdout 答复，stderr 摘要):"
    ($stderrText -split "`r?`n" | Select-Object -Last 10) | ForEach-Object { Write-Host $_ }
}

exit $exitCode
