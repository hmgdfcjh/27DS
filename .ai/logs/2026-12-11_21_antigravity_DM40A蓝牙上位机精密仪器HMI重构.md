# 2026-12-11_21 | Antigravity | DM40A 蓝牙上位机精密仪器 HMI 重构

## 背景与目标
- 用户要求按刚固化的全仓精密仪器 HMI 规范重写 DM40A 蓝牙万用表上位机，使其与 `79D Buck` 上位机视觉完全统一。
- 原 `host/DM40A/` 位于 `codex/dm40a-host` 分支（基于公共祖先 `b791607`）；本轮先将其文件检出至当前 `79D_BOOST` 分支并同步目录索引，再重写 `DM40A_Control.pyw`，不触碰已实机验证的 `dm40a.py` 与启动 BAT。

## 关键改动
1. **视觉与系统融合**：
   - Win32 HiDPI 感知与按 DPI 统一像素缩放；DWM 深/浅色标题栏融色；程序化矢量万用表图标替换默认 Tk 羽毛。
   - 默认 Obsidian Lab Dark 暗色主题，右上角一键切换 Swiss Lab Light 浅色主题，支持 `--theme dark|light` 与 `--no-autoscan` 参数。
   - 全自绘 `ModernButton` 与 `DeviceSelector` 蓝牙设备下拉框，彻底消除原生 `ttk` 风格割裂。
2. **仪表与波形增强**：
   - 按测量类型动态切换顶部色条、主读数与波形配色（电压天蓝 / 电流琥珀 / 电阻通断翡翠绿 / 电容频率温度紫 / 过载 `OL` 警示红）。
   - `Cascadia Mono` 50 pt 等宽主读数 + `Bahnschrift` 基线对齐单位，消除数字跳动；右侧以独立彩色胶囊显示 `HOLD`、`REL`、`锁定`、`充电中` 及 `▲ 过载 OL`。
   - 底部 4 槽凹陷统计卡：`最小值 MIN`、`平均值 AVG`、`最大值 MAX`、`峰峰值 P-P`。
   - 60 秒趋势图升级为带柔和阴影填充、虚线网格、带微底色 `AVG` 均值浮标及发光端点，且严格保持 `OL` 与超时断口不跨空连线。

## 验证记录
- `python -m py_compile host/DM40A/DM40A_Control.pyw` 通过。
- 模拟读数测试覆盖单设备自动连接判定、180 点 DCV 统计、切档自动重置、电阻 `OL` 断口、DCI 琥珀色与浅色切换及清空统计。
- Win32 实窗截图验收三态（深色 DCV、深色电阻 `OL`、浅色 DCI），修复 `AVG` 浮标曾被波形填充遮挡的细节后复测通过。
