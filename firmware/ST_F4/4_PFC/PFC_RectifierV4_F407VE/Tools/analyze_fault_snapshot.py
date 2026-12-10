"""PFC fault snapshot analyzer.

Usage:
    python Tools/analyze_fault_snapshot.py                    # analyze latest
    python Tools/analyze_fault_snapshot.py path/to/file.csv   # analyze specific
    python Tools/analyze_fault_snapshot.py --no-plot          # skip plotting

Reads CSV + JSON saved by pfc_fault_capture.py and produces:
- Text report with verdict (real fault vs noise spike)
- PNG plots saved alongside CSV (requires matplotlib + numpy)
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path
from typing import Any

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    HAS_PLT = True
except Exception:
    HAS_PLT = False

try:
    import numpy as np
    HAS_NP = True
except Exception:
    HAS_NP = False


FAULT_NAMES = {
    0x00: "manual_stop",
    0x01: "OCP",
    0x02: "PHASE_SYNC",
    0x03: "OVP",
}

# Firmware tuning constants (must match control.h / control_pfc.h)
OCP_PEAK_A = 5.0          # |IAC| trip level (A, peak)
OCP_TRIP_SAMPLES = 20     # consecutive samples
OVP_TRIP_V = 80.0         # VDC trip level (V)
OVP_TRIP_SAMPLES = 2      # consecutive samples
PWM_FREQ_HZ = 20000.0
SAMPLE_TS_US = 1.0e6 / PWM_FREQ_HZ   # 50 us

# Physical limits for "real vs noise" verdict
# C_total = 2200uF (PFC bus) + 440uF (inverter DC link after breaker close)
C_TOTAL_F = 2640e-6
# Worst-case real dV/dt if inductor dumps I_LIM amps into bus
I_INDUCTOR_MAX_A = 10.0
MAX_REAL_DV_PER_SAMPLE = I_INDUCTOR_MAX_A / C_TOTAL_F * (SAMPLE_TS_US * 1e-6)  # V/sample


def load_capture(csv_path: Path):
    rows: list[dict[str, float]] = []
    with open(csv_path, "r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        for r in reader:
            row: dict[str, float] = {}
            for k, v in r.items():
                k = k.strip()
                if v is None or v == "":
                    row[k] = float("nan")
                    continue
                try:
                    if "." in v or "e" in v.lower() or "-" in v[1:]:
                        row[k] = float(v)
                    else:
                        row[k] = int(v)
                except ValueError:
                    row[k] = float(v) if v else float("nan")
            rows.append(row)
    return rows


def load_json(csv_path: Path) -> dict[str, Any]:
    json_path = csv_path.with_suffix(".json")
    if not json_path.exists():
        return {}
    with open(json_path, "r", encoding="utf-8") as f:
        return json.load(f)


def window_stats(rows, t_start_ms, t_end_ms, col):
    vals = [r[col] for r in rows if t_start_ms <= r["time_before_stop_ms"] <= t_end_ms]
    if not vals:
        return None
    n = len(vals)
    mean = sum(vals) / n
    var = sum((v - mean) ** 2 for v in vals) / n
    return {
        "n": n,
        "min": min(vals),
        "max": max(vals),
        "mean": mean,
        "std": math.sqrt(var),
        "p2p": max(vals) - min(vals),
    }


def print_stats_block(rows, label, t_start, t_end, cols):
    print(f"\n[{label}]  窗口 t=[{t_start:.2f}, {t_end:.2f}] ms:")
    header = f"  {'chan':>10} | {'n':>5} | {'min':>10} | {'mean':>10} | {'max':>10} | {'p2p':>9} | {'std':>9}"
    print(header)
    print("  " + "-" * (len(header) - 2))
    for c in cols:
        s = window_stats(rows, t_start, t_end, c)
        if s is None:
            print(f"  {c:>10} |    -- |        -- |        -- |        -- |       -- |       --")
            continue
        print(f"  {c:>10} | {s['n']:>5} | {s['min']:>10.2f} | {s['mean']:>10.2f} | {s['max']:>10.2f} | {s['p2p']:>9.2f} | {s['std']:>9.3f}")


def find_first_above(rows, col, threshold):
    for i, r in enumerate(rows):
        if r[col] >= threshold:
            return i, r
    return -1, None


def find_last_consecutive_above(rows, col, threshold):
    n = 0
    for r in reversed(rows):
        if r[col] >= threshold:
            n += 1
        else:
            break
    return n


def analyze_ovp(rows, json_data, plot_root):
    print("\n" + "=" * 70)
    print(" OVP 分析 (fault_code=0x03)")
    print("=" * 70)

    print(f"\n固件 OVP 阈值: VDC >= {OVP_TRIP_V:.1f}V 连续 {OVP_TRIP_SAMPLES} 样本 "
          f"({OVP_TRIP_SAMPLES * SAMPLE_TS_US:.0f} us)")
    print(f"总线电容 C_total = {C_TOTAL_F * 1e6:.0f} uF (2200 PFC + 440 INV)")
    print(f"物理 dV/dt 上限(10A 充电): {MAX_REAL_DV_PER_SAMPLE:.3f} V/sample "
          f"({MAX_REAL_DV_PER_SAMPLE / (SAMPLE_TS_US * 1e-6):.1f} V/s)")

    # 1) Where did vdc_v cross 80V?
    idx, first_over = find_first_above(rows, "vdc_v", OVP_TRIP_V)

    # 2) Maybe MCU froze before vdc_v was logged >= 80V; also check raw
    if first_over is None:
        # Find max vdc_v anywhere
        vdc_max = max(r["vdc_v"] for r in rows)
        idx_max, _ = max(enumerate(rows), key=lambda x: x[1]["vdc_v"])
        print(f"\nCSV 中没有 vdc_v >= {OVP_TRIP_V:.1f}V 的样本")
        print(f"  CSV 最大 vdc_v = {vdc_max:.3f}V (在 t={rows[idx_max]['time_before_stop_ms']:.3f}ms)")
        print(f"  注意:OVP ISR 在故障锁存瞬间冻结,最后一个 ADC 样本可能刚好被锁")
        print(f"  在阈值之下,但 ISR 内部比较已触发。继续以最大点为触发参考。")
        idx = idx_max
        first_over = rows[idx_max]

    consec = find_last_consecutive_above(rows, "vdc_v", OVP_TRIP_V)
    print(f"\n首次越限(或最高点):")
    print(f"  索引={idx}, t={first_over['time_before_stop_ms']:.3f} ms")
    print(f"  vdc_raw={first_over['vdc_raw']:.0f}, vdc_v={first_over['vdc_v']:.3f} V")
    print(f"  末尾连续 vdc_v >= {OVP_TRIP_V:.0f}V 样本数: {consec}")

    # 3) dV/dt check on the rising edge
    print(f"\n--- 上升沿步进分析 ---")
    if idx > 0:
        prev = rows[idx - 1]
        dv = first_over["vdc_v"] - prev["vdc_v"]
        print(f"  越限前一样本(t={prev['time_before_stop_ms']:.3f}ms): vdc_v={prev['vdc_v']:.3f}V")
        print(f"  越限步进: ΔV = {dv:+.3f} V in 1 sample ({SAMPLE_TS_US:.0f} us)")
        ratio = abs(dv) / MAX_REAL_DV_PER_SAMPLE if MAX_REAL_DV_PER_SAMPLE > 0 else float("inf")
        if abs(dv) > 1.0:
            print(f"  [!] ΔV={abs(dv):.2f}V 是物理上限的 {ratio:.1f}x → 强烈指向噪声/耦合")
        elif abs(dv) > MAX_REAL_DV_PER_SAMPLE:
            print(f"  [!] ΔV={abs(dv):.3f}V 超过物理上限 {MAX_REAL_DV_PER_SAMPLE:.3f}V/sample "
                  f"({ratio:.1f}x) → 真实过压不可能这么快")
        else:
            print(f"  [OK] ΔV 在物理合理范围内(<{MAX_REAL_DV_PER_SAMPLE:.3f}V/sample)")

    # Show 10 samples before trigger
    print(f"\n--- 触发前 10 样本明细 ---")
    print(f"  {'idx':>5} {'t_ms':>9} {'vdc_raw':>8} {'vdc_v':>8} {'vac_raw':>8} {'iac_raw':>8} {'mod':>7}")
    start = max(0, idx - 10)
    for i_local, r in enumerate(rows[start: idx + 1]):
        i_real = start + i_local
        marker = " <-- TRIG" if i_real == idx else ""
        idx_val = r.get("index", i_real)
        try:
            idx_str = f"{int(idx_val):>5}"
        except (TypeError, ValueError):
            idx_str = f"{str(idx_val):>5}"
        print(f"  {idx_str} {r['time_before_stop_ms']:>9.3f} "
              f"{r['vdc_raw']:>8.0f} {r['vdc_v']:>8.3f} "
              f"{r['vac_raw']:>8.0f} {r['iac_raw']:>8.0f} "
              f"{r['modulation']:>7.3f}{marker}")

    # Show actual trigger at END of buffer (real OVP trip point)
    print(f"\n--- 末尾 8 样本(实际触发位置)---")
    print(f"  {'idx':>5} {'t_ms':>9} {'vdc_raw':>8} {'vdc_v':>8} {'vac_raw':>8} {'iac_raw':>8} {'mod':>7}")
    n_total = len(rows)
    end_start = max(0, n_total - 8)
    for i_local, r in enumerate(rows[end_start:]):
        i_real = end_start + i_local
        near_trig = " <-- OVP TRIG" if i_real >= n_total - 2 else ""
        idx_val = r.get("index", i_real)
        try:
            idx_str = f"{int(idx_val):>5}"
        except (TypeError, ValueError):
            idx_str = f"{str(idx_val):>5}"
        print(f"  {idx_str} {r['time_before_stop_ms']:>9.3f} "
              f"{r['vdc_raw']:>8.0f} {r['vdc_v']:>8.3f} "
              f"{r['vac_raw']:>8.0f} {r['iac_raw']:>8.0f} "
              f"{r['modulation']:>7.3f}{near_trig}")

    # Find all vdc_v spikes >= 75V across the whole window (single-channel anomaly scan)
    spike_indices = [(i, r) for i, r in enumerate(rows) if r["vdc_v"] >= 75.0]
    print(f"\n--- 全窗口 vdc_v >= 75V 的样本(共 {len(spike_indices)} 个)---")
    if 0 < len(spike_indices) <= 30:
        for i, r in spike_indices:
            prev = rows[i - 1] if i > 0 else None
            dv = (r["vdc_v"] - prev["vdc_v"]) if prev else 0.0
            print(f"  idx={i:4d} t={r['time_before_stop_ms']:8.3f}ms  vdc_raw={r['vdc_raw']:4.0f}  "
                  f"vdc_v={r['vdc_v']:6.2f}V  ΔV={dv:+7.2f}V")
    elif len(spike_indices) > 30:
        print(f"  (过多,只看前 15 和末 5)")
        for i, r in spike_indices[:15]:
            print(f"  idx={i:4d} t={r['time_before_stop_ms']:8.3f}ms  vdc_v={r['vdc_v']:6.2f}V")
        print("  ...")
        for i, r in spike_indices[-5:]:
            print(f"  idx={i:4d} t={r['time_before_stop_ms']:8.3f}ms  vdc_v={r['vdc_v']:6.2f}V")

    # 4) Cross-channel correlation at trigger (find common jumps)
    print(f"\n--- 跨通道同步性分析(触发前 5ms)---")
    cols_check = ["vdc_raw", "vac_raw", "iac_raw", "idc_raw"]
    if HAS_NP:
        w = [r for r in rows if -5.0 <= r["time_before_stop_ms"] <= 0.0]
        if len(w) > 5:
            arrs = {c: np.array([r[c] for r in w], dtype=float) for c in cols_check}
            diffs = {c: np.diff(arrs[c]) for c in cols_check}
            print(f"  通道间差分绝对值的相关系数(>0.5 表示同步跳变 = 共地/共电源噪声):")
            for i, c1 in enumerate(cols_check):
                for c2 in cols_check[i + 1:]:
                    if len(diffs[c1]) > 2 and np.std(diffs[c1]) > 0 and np.std(diffs[c2]) > 0:
                        corr = float(np.corrcoef(diffs[c1], diffs[c2])[0, 1])
                        flag = " ⚠ 同步" if abs(corr) > 0.5 else ""
                        print(f"    Δ{c1} vs Δ{c2}: {corr:+.3f}{flag}")
            max_jumps = {c: float(np.max(np.abs(diffs[c]))) for c in cols_check}
            print(f"  各通道单步最大跳变(raw counts):")
            for c, m in max_jumps.items():
                flag = " ⚠ 严重跳变" if m > 30 else ""
                print(f"    {c}: {m:.0f}{flag}")

    # 5) Verdict
    print("\n" + "-" * 70)
    print(" 判定结论:")
    print("-" * 70)
    real_vdc_ramp = False
    if idx > 5:
        v_start = rows[idx - 5]["vdc_v"]
        v_end = rows[idx]["vdc_v"]
        ramp_dv_per_samp = (v_end - v_start) / 5.0
        if v_end - v_start > 2.0 and ramp_dv_per_samp < MAX_REAL_DV_PER_SAMPLE:
            real_vdc_ramp = True

    narrow_spike = consec <= 2 and idx > 0 and abs(
        rows[idx]["vdc_v"] - rows[idx - 1]["vdc_v"]) > 1.0

    if real_vdc_ramp:
        print("  ► 真实过压:VDC 在数个样本内连续上升,斜率在物理范围内")
        print("    → 优先怀疑:负载突变/卸载,母线被持续充电")
        print("    → 处理方向:加泄放电阻、检查逆变器是否回灌、调软启动")
    elif narrow_spike:
        print("  ► 噪声假触发:vdc_raw 单步突变,远超物理 dV/dt 上限")
        print("    → 优先怀疑:PA5 ADC 受 PWM 开关噪声/共地弹跳/参考漂移污染")
        print("    → 处理方向:PA5 加 RC 滤波(C10 改 47~100nF)、加 1~4.7uF 母线薄膜电容、")
        print("               改善逆变器与 PFC 共地、必要时把 OVP 去抖从 2 样本增至 4~8 样本")
    else:
        print("  ► 状态不明:既有持续上升又有突变,需结合示波器进一步定位")
        print("    → 用隔离差分探头同时测实际母线、PA5、1V65_REF、3V3")
    print("-" * 70)

    if HAS_PLT:
        plot_ovp(rows, first_over, plot_root)


def analyze_phase_sync(rows, json_data, plot_root):
    print("\n" + "=" * 70)
    print(" PHASE_SYNC 分析 (fault_code=0x02)")
    print("=" * 70)

    vac = [r["vac_v"] for r in rows]
    vac_raw = [r["vac_raw"] for r in rows]
    t = [r["time_before_stop_ms"] for r in rows]

    # Detect positive-going zero crossings
    crossings = []
    for i in range(1, len(rows)):
        if vac[i - 1] <= 0.0 < vac[i]:
            crossings.append((i, t[i]))

    print(f"\n窗口内检测到 {len(crossings)} 次正向过零")
    if len(crossings) >= 2:
        periods_ms = [(crossings[i + 1][1] - crossings[i][1]) for i in range(len(crossings) - 1)]
        print(f"周期序列(ms): {[f'{p:.2f}' for p in periods_ms]}")
        # Allowed: 18.05~22.35 ms (361~447 samples)
        bad_periods = [p for p in periods_ms if not (18.0 <= p <= 22.4)]
        if bad_periods:
            print(f"  ⚠ 越界周期: {[f'{p:.2f}' for p in bad_periods]} "
                  f"(允许 18.05~22.35ms)")
        else:
            print(f"  ✓ 所有周期在 18.05~22.35ms 内")
    elif len(crossings) == 1:
        print("  只有 1 次过零,无法计算周期 → 可能丢失过零")
    else:
        print("  ⚠ 整段窗口没有检测到正向过零 → 信号丢失/饱和/无输入")

    # Check saturation/clipping
    raw_max = max(vac_raw)
    raw_min = min(vac_raw)
    print(f"\nvac_raw 范围: [{raw_min:.0f}, {raw_max:.0f}] "
          f"(ADC 量程 0~4095;严重接近边界 = 削顶)")
    if raw_max >= 4080 or raw_min <= 15:
        print("  ⚠ vac_raw 接近 ADC 削顶,PWM 噪声可能注入 PA4")

    # Last 10 samples
    print(f"\n--- 最后 10 样本 ---")
    print(f"  {'idx':>5} {'t_ms':>9} {'vac_raw':>8} {'vac_v':>8} {'phase':>7} {'mod':>7}")
    for r in rows[-10:]:
        print(f"  {int(r['index']):>5} {r['time_before_stop_ms']:>9.3f} "
              f"{r['vac_raw']:>8.0f} {r['vac_v']:>8.3f} "
              f"{r['phase']:>7.3f} {r['modulation']:>7.3f}")

    print("\n" + "-" * 70)
    print(" 判定结论:")
    print("-" * 70)
    if len(crossings) == 0:
        print("  ► 整窗口无正向过零 → PA4 信号被 PWM 噪声淹没/输入掉电")
    elif bad_periods:
        print(f"  ► 周期越界({len(bad_periods)} 次) → 过零被 PWM 干扰产生假越限")
        print("    → 处理方向:PA4 加 RC 滤波、改善共地、增加过零去抖")
    elif raw_max >= 4080 or raw_min <= 15:
        print("  ► PA4 削顶 → 运放/参考被 PWM 扰动")
    else:
        print("  ► 周期正常但触发失锁 → 可能丢失单次过零或频率漂移")
    print("-" * 70)

    if HAS_PLT:
        plot_phase(rows, plot_root)


def analyze_ocp(rows, json_data, plot_root):
    print("\n" + "=" * 70)
    print(f" OCP 分析 (fault_code=0x01)  阈值 |IAC|>={OCP_PEAK_A}A 连续 {OCP_TRIP_SAMPLES} 样本")
    print("=" * 70)
    print(f"\n末尾连续 |iac_a| >= {OCP_PEAK_A} 样本数: ",
          find_last_consecutive_above(
              [{"x": abs(r["iac_a"])} for r in rows], "x", OCP_PEAK_A))
    idx_over = -1
    for i, r in enumerate(rows):
        if abs(r["iac_a"]) >= OCP_PEAK_A:
            idx_over = i
            break
    if idx_over > 0:
        prev = rows[idx_over - 1]
        cur = rows[idx_over]
        print(f"首次越限: t={cur['time_before_stop_ms']:.3f}ms "
              f"iac_a={cur['iac_a']:.3f}A (前一样本 {prev['iac_a']:.3f}A, "
              f"步进 {cur['iac_a'] - prev['iac_a']:+.3f}A)")
    print(f"\n窗口 IAC 统计:")
    print_stats_block(rows, "IAC full", -200, 0, ["iac_raw", "iac_a"])
    if HAS_PLT:
        plot_ocp(rows, plot_root)


def plot_ovp(rows, trig_row, plot_root):
    t = [r["time_before_stop_ms"] for r in rows]
    fig, axes = plt.subplots(4, 1, figsize=(12, 12), sharex=True)
    axes[0].plot(t, [r["vdc_v"] for r in rows], color="red", lw=0.8, label="vdc_v")
    axes[0].axhline(OVP_TRIP_V, color="k", ls="--", lw=0.5, label=f"OVP={OVP_TRIP_V}V")
    axes[0].axvline(trig_row["time_before_stop_ms"], color="g", ls=":", lw=0.5)
    axes[0].set_ylabel("VDC (V)")
    axes[0].legend(loc="upper left")
    axes[0].set_title(f"{plot_root.name} - OVP analysis")

    axes[1].plot(t, [r["vdc_raw"] for r in rows], color="darkred", lw=0.8, label="vdc_raw")
    axes[1].set_ylabel("vdc_raw (count)")
    axes[1].legend(loc="upper left")

    axes[2].plot(t, [r["vac_raw"] for r in rows], color="blue", lw=0.6, label="vac_raw")
    axes[2].plot(t, [r["iac_raw"] for r in rows], color="orange", lw=0.6, label="iac_raw")
    axes[2].set_ylabel("raw ADC")
    axes[2].legend(loc="upper left")

    axes[3].plot(t, [r["modulation"] for r in rows], color="purple", lw=0.8, label="mod")
    axes[3].plot(t, [r["iamp_a"] for r in rows], color="green", lw=0.6, label="iamp_a")
    axes[3].set_ylabel("mod / iamp")
    axes[3].set_xlabel("time before stop (ms)")
    axes[3].legend(loc="upper left")

    plt.tight_layout()
    out = plot_root.with_suffix(".png")
    plt.savefig(out, dpi=110)
    plt.close()
    print(f"\n图已保存: {out}")

    # Zoom last 5ms
    fig, axes = plt.subplots(3, 1, figsize=(10, 8), sharex=True)
    zoom = [r for r in rows if r["time_before_stop_ms"] >= -5.0]
    tz = [r["time_before_stop_ms"] for r in zoom]
    axes[0].plot(tz, [r["vdc_v"] for r in zoom], "ro-", lw=0.8, ms=2)
    axes[0].axhline(OVP_TRIP_V, color="k", ls="--", lw=0.5)
    axes[0].set_ylabel("VDC (V)")
    axes[0].set_title(f"{plot_root.name} - last 5ms zoom")
    axes[1].plot(tz, [r["vdc_raw"] for r in zoom], "o-", color="darkred", lw=0.8, ms=2)
    axes[1].set_ylabel("vdc_raw")
    axes[2].plot(tz, [r["vac_raw"] for r in zoom], "o-", color="blue", lw=0.6, ms=2, label="vac_raw")
    axes[2].plot(tz, [r["iac_raw"] for r in zoom], "o-", color="orange", lw=0.6, ms=2, label="iac_raw")
    axes[2].set_ylabel("raw ADC")
    axes[2].set_xlabel("time before stop (ms)")
    axes[2].legend()
    plt.tight_layout()
    out2 = plot_root.with_name(plot_root.name + "_zoom5ms.png")
    plt.savefig(out2, dpi=110)
    plt.close()
    print(f"细节图已保存: {out2}")


def plot_phase(rows, plot_root):
    t = [r["time_before_stop_ms"] for r in rows]
    fig, axes = plt.subplots(3, 1, figsize=(12, 9), sharex=True)
    axes[0].plot(t, [r["vac_v"] for r in rows], color="blue", lw=0.8)
    axes[0].axhline(0, color="k", lw=0.4)
    axes[0].set_ylabel("VAC (V)")
    axes[0].set_title(f"{plot_root.name} - PHASE_SYNC analysis")
    axes[1].plot(t, [r["vac_raw"] for r in rows], color="navy", lw=0.6)
    axes[1].set_ylabel("vac_raw")
    axes[2].plot(t, [r["phase"] for r in rows], color="teal", lw=0.8, label="phase")
    axes[2].plot(t, [r["iref_a"] for r in rows], color="green", lw=0.6, label="iref")
    axes[2].set_ylabel("phase / iref")
    axes[2].set_xlabel("time before stop (ms)")
    axes[2].legend()
    plt.tight_layout()
    out = plot_root.with_suffix(".png")
    plt.savefig(out, dpi=110)
    plt.close()
    print(f"\n图已保存: {out}")


def plot_ocp(rows, plot_root):
    t = [r["time_before_stop_ms"] for r in rows]
    fig, axes = plt.subplots(2, 1, figsize=(12, 7), sharex=True)
    axes[0].plot(t, [r["iac_a"] for r in rows], color="orange", lw=0.8)
    axes[0].axhline(OCP_PEAK_A, color="r", ls="--", lw=0.5)
    axes[0].axhline(-OCP_PEAK_A, color="r", ls="--", lw=0.5)
    axes[0].set_ylabel("IAC (A)")
    axes[0].set_title(f"{plot_root.name} - OCP analysis")
    axes[1].plot(t, [r["iac_raw"] for r in rows], color="darkorange", lw=0.6)
    axes[1].set_ylabel("iac_raw")
    axes[1].set_xlabel("time before stop (ms)")
    plt.tight_layout()
    out = plot_root.with_suffix(".png")
    plt.savefig(out, dpi=110)
    plt.close()
    print(f"\n图已保存: {out}")


def main():
    ap = argparse.ArgumentParser(description="PFC fault snapshot analyzer")
    ap.add_argument("csv", nargs="?", help="path to CSV (default: latest in debug_captures/)")
    ap.add_argument("--no-plot", action="store_true", help="skip plot generation")
    args = ap.parse_args()

    if args.no_plot:
        global HAS_PLT
        HAS_PLT = False

    if args.csv:
        csv_path = Path(args.csv).expanduser().resolve()
    else:
        cap_dir = Path(__file__).resolve().parent.parent / "debug_captures"
        csvs = sorted(cap_dir.glob("pfc_fault_*.csv"),
                      key=lambda p: p.stat().st_mtime)
        if not csvs:
            print("No pfc_fault_*.csv found in debug_captures/. "
                  "Pass a path explicitly.")
            sys.exit(1)
        csv_path = csvs[-1]

    if not csv_path.exists():
        print(f"CSV not found: {csv_path}")
        sys.exit(1)

    print(f"分析文件: {csv_path}")
    print(f"matplotlib: {'available' if HAS_PLT else 'MISSING (no plots)'}")
    print(f"numpy: {'available' if HAS_NP else 'MISSING (limited stats)'}")

    rows = load_capture(csv_path)
    json_data = load_json(csv_path)
    if not rows:
        print("CSV is empty.")
        sys.exit(1)

    fault_code = 0
    if json_data:
        fault_code = int(json_data.get("fault_code", 0))
        hdr = json_data.get("header", {})
        last = json_data.get("last_telemetry", {})
        print(f"\nJSON 摘要:")
        print(f"  fault_code        = 0x{fault_code:02X} ({FAULT_NAMES.get(fault_code, '?')})")
        print(f"  sample_count      = {hdr.get('sample_count')}")
        print(f"  sample_rate_hz    = {hdr.get('sample_rate_hz')}")
        print(f"  freeze_uptime_ms  = {hdr.get('freeze_uptime_ms')}")
        print(f"  vdc_reference_v   = {hdr.get('vdc_reference_v')}")
        print(f"  last VAC_RMS      = {last.get('vac_rms_v')} V")
        print(f"  last VDC          = {last.get('vdc_v')} V")
        print(f"  last IAC_RMS      = {last.get('iac_rms_a')} A")
        print(f"  last modulation   = {last.get('modulation')}")
        print(f"  wire_crc_errors   = {json_data.get('wire_crc_errors')}")
    else:
        print("\n(无 JSON 元数据,仅做 CSV 分析)")

    print(f"\nCSV 行数: {len(rows)}")
    if rows:
        print(f"  时间范围: {rows[0]['time_before_stop_ms']:.3f} ~ "
              f"{rows[-1]['time_before_stop_ms']:.3f} ms")

    print_stats_block(rows, "全窗口", -200, 0,
                      ["vdc_raw", "vdc_v", "vac_raw", "vac_v",
                       "iac_raw", "iac_a", "idc_raw", "modulation"])
    print_stats_block(rows, "末 20ms", -20, 0,
                      ["vdc_raw", "vdc_v", "vac_raw", "iac_raw"])
    print_stats_block(rows, "末 5ms", -5, 0,
                      ["vdc_raw", "vdc_v", "vac_raw", "iac_raw"])
    print_stats_block(rows, "末 1ms", -1, 0,
                      ["vdc_raw", "vdc_v", "vac_raw", "iac_raw"])

    plot_root = csv_path.with_suffix("")

    if fault_code == 0x03:
        analyze_ovp(rows, json_data, plot_root)
    elif fault_code == 0x02:
        analyze_phase_sync(rows, json_data, plot_root)
    elif fault_code == 0x01:
        analyze_ocp(rows, json_data, plot_root)
    elif fault_code == 0x00:
        print("\n(fault_code=0x00 manual_stop,只输出统计;不进行故障诊断)")
    else:
        print(f"\n(未知 fault_code=0x{fault_code:02X},只输出统计)")


if __name__ == "__main__":
    main()
