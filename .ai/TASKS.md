# 任务看板（TASKS）

> 状态约定：`待开始` / `进行中` / `待验证` / `已完成` / `阻塞`
> 负责人约定：`Antigravity`（主领）/ `Codex`（主力写代码）/ `DeepSeek`（批量重复任务）/ `User`（硬件操作与实测）

| 任务 ID | 任务名称 | 所属模块 | 负责人 | 状态 | 依赖 | 备注 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| T-001 | 搭建 27DS 目录骨架、交接文档与本地 Git 基线 | 基建 | Antigravity | 已完成 | 无 | 基线提交 `f5d5298` |
| T-002 | 双 AI 接力验真测试（Codex / DeepSeek 读状态） | 基建 | User + Codex/DeepSeek | 已完成 | T-001 | DeepSeek 21:03 通过，Codex 21:07 通过 |
| T-003 | 登记独立板卡编号与原理图，建立板卡数据库总表 | 硬件档案 | User + Antigravity | 已完成 | T-001 | 4 大类 / 15 型号 / 33 块单板，28 份 PDF 归档及 `docs/板卡编号数据库.txt` |
| T-004 | 确认 Codex / DeepSeekHarness 本机 CLI 路径并建立调度脚本 | 基建 | Antigravity + User | 已完成 | T-002 | `scripts/dispatch-agent.ps1`：Codex CLI（26.7s）与 DeepSeek CLI（10.6s）双端自动归档闭环均实测通过 |
| T-005 | 盘点并纳入已有固件工程与 4 个通用仪器控制包 | 软件 | Antigravity + DeepSeek | 已完成 | T-003 | 清理约 160 MB 冗余大文件，升级 `.gitignore`/`.gitattributes`，由 DeepSeek CLI 盘点并生成 `host/README.md` 与 `firmware/README.md`，分两笔提交建立完整软件基线 |
| T-006 | 79D_BOOST 台架双路直流采样与上位机 | TI_79D | Codex + User | 已完成 | 当前台架接线已登记 | CPU1 Flash 标定、COM18 遥测及 7 点独立复测完成，04 通道的原始码值波动仍可单独排查 |
| T-007 | 79D_BOOST 台架 Buck 开环联调 | TI_79D | Codex + User | 待验证 | T-006 | MCU 侧 PWM 与死区、新 `12 V` 驱动、`8 V` 与 `20 V` 输入下 `200 Ω` 短时带载已实测。`20 V/50%` 实测 `9.512 V`，残压、功率管驱动波形及持续运行待验证 |
| T-008 | 79D_BOOST `60 V → 30 V` 开环联调 | TI_79D | Codex + User | 待验证 | T-007 | DM3068 已复核 `30、45、60 V`，最大偏差 `10.6 mV`。高压固件烧录校验通过、COM18 确认关断，开关尖峰与功率级带载待验证 |
| T-009 | 79D_BOOST Buck 输出电压闭环 | TI_79D | Codex + User | 待验证 | T-008 高压采样 | `BUCKCL1` 已烧录校验，`COM18` 已核对默认关断与新版调压滑块。带电滑块量程、闭环带载和保护待测 |
| T-010 | 79D_BOOST 闭环双档过流与占空比保护 | TI_79D | Codex + User | 待验证 | T-009 | `BUCKCL2` 已烧录校验，`COM18` 实机确认 `80%` 上限和默认关断。`3 A / 4 A` 及占空比越限的实际触发与大电流带载待测 |
| T-011 | 79D_BOOST `60 V → 45 V` 闭环与过压保护 | TI_79D | Codex + User | 待验证 | T-010 | `BUCKCL3` 已烧录校验，`COM18` 核对识别和默认关断，离线回放验证 `45 V` 滑块。实机带载、`48 V` 过压与 `80%` 越限关断待测 |
| T-012 | 79D Buck `5 A / 7 A` 输出过流保护 | TI_79D | Codex + User | 待验证 | T-011 | `BUCKCL4` 保护逻辑离线验证通过，已烧录校验并核对 `COM18` 默认关断。实际电流触发值待测 |
| T-013 | DM40A 蓝牙实时读数上位机与精密仪器 HMI 同步 | host/DM40A | Codex + Antigravity + User | 已完成 | 本机 BLE、DM40A 实测协议 | BAT 静默退出、自动扫描连接、直流电压实时曲线和电阻开路 `OL` 实机验证通过；已按全仓 HMI 规范重构并合入 `main` |
| T-014 | 79D Buck 上位机精密仪器 HMI 重构与全仓 UI 规范固化 | 全仓上位机 | Antigravity | 已完成 | T-012 | 完成 `F28379D_BUCK_DualDC/monitor.pyw` 与 `host/DM40A/DM40A_Control.pyw` 重构，固化 `docs/HOST_GUI_STYLE_GUIDE.md`、`AGENTS.md` 红线与 `D-014` |
| T-015 | 27全桥功率板 P1 原理图只读审查 | 嘉立创EDA | Codex | 已完成 | 当前 P1 | [审查记录](logs/2026-12-12_02_codex_27全桥功率板原理图审查.md)含两种网表比对、默认 BOM 与严格 DRC。改图、保护及自举实测尚未执行。 |
| T-016 | 全桥审查报告修订与过流、泄放方案比较 | 27全桥功率板 | Codex | 已完成 | T-015 | [修订记录](logs/2026-12-12_03_codex_全桥改图要求与泄放选值.md)含 D-016 范围和算例。仅更新文档。 |
| T-017 | 27全桥功率板第二轮原理图落地修改与验收 | 嘉立创EDA | Antigravity | 已完成 | T-016 | 按 D-016 删 U1/U2、清 U4 错料、加双侧 20kΩ 泄放、换双 B1212S-1WR3 隔离高侧供电、修 DIS/200W 图注；全网表与严格 DRC（0 错误、0 错料）验收通过 |
| T-018 | 27全桥功率板第三轮修订（按 Codex 独立复查补齐最低负载与输入去耦） | 嘉立创EDA | Antigravity | 已完成 | T-017 | `R25/R26` 升级为 `1kΩ/2W ±1%`（`C51905071`），补齐 `U9/U10` 输入去耦 `C26~C29`（`2.2µF/50V + 100nF/50V`），`U9/U10` 显示名改为 `={Manufacturer Part}` 并更新图注；全网表 95 器件 35 网 0 错误验收通过 |
| T-018 | 全桥第二轮改图独立复查 | 27全桥功率板 | Codex | 已完成 | T-017 | [复查报告](logs/2026-12-12_05_codex_全桥第二轮独立复查.md)核对网表、BOM、严格 DRC 和易川手册。R25/R26 与输入滤波建议未实施。 |
| T-019 | 全桥第三轮改图独立复查 | 27全桥功率板 | Codex | 已完成 | 第三轮修订 ea0ee7c | [复查报告](logs/2026-12-12_07_codex_全桥第三轮独立复查.md)确认负载与输入去耦已落实，未改 EDA。 |
| T-020 | 自研 TI 79D 主控板（`MCU-27TI`）架构定案、仓库注册、外围报告与全引脚规划 | 硬件档案 / 嘉立创EDA | Antigravity + User | 已完成 | `27电赛主控_TI` | 已完成 `MCU-27TI` 建档、176-pin 精确引脚核验、核心外围报告及对齐 `MCU-27` 的全 97 GPIO/12 PWM/9 差分 ADC/双硬件 I2C/ISO7240+7231 最终定案（`D-017`） |
| T-021 | 注册 `PWR-27FB` 全桥功率板目录并导出嘉立创原理图 PDF 归档 | 硬件档案 / 嘉立创EDA | Antigravity | 已完成 | T-019 | 注册 `docs/boards/PWR-27FB_27电赛全桥功率板/`（预留 `PWR-27FB-01`），导出并目视校验 2 页矢量原理图 PDF，同步全仓板卡台账与 `目录结构.md` |
| T-022 | 在嘉立创EDA `27电赛主控_TI / Board1` 绘制 `MCU-27TI` P1~P6 原理图与 DRC/网表验收 | 嘉立创EDA / `MCU-27TI` | Codex | P1～P4 已完成，P5、P6 待续 | T-020, `D-017` | [A3 四页核验](logs/2026-12-13_04_codex_MCU-27TI命令行绘制P3与P4.md)已通过双格式网表逐脚检查。严格 DRC 0 错误，20 条 ADC 输入待接 P5。按 D-018 续绘，严禁改动参考板 `TI LaunchPad F28379D`；完成后执行全网表与严格 DRC（0 错误）验收 |
