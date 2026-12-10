from __future__ import annotations

"""PFC实时监视器。

双击本文件可启动GUI。GUI独占MCU串口，并将最新数据同时发布到：
  - 工程根目录 pfc_latest.json
  - http://127.0.0.1:40720/reading
外部程序和AI应读取上述共享数据，不要再打开第二条串口连接。
"""

import argparse
import http.server
import json
import struct
import threading
import time
import tkinter as tk
from datetime import datetime
from pathlib import Path
from tkinter import ttk
from typing import Any

import serial
from serial.tools import list_ports


APP_NAME = "PFC实时监视器"
APP_DIR = Path(__file__).resolve().parent
LATEST_PATH = APP_DIR / "pfc_latest.json"
API_PORT = 40720
API_URL = f"http://127.0.0.1:{API_PORT}/reading"
BAUD_RATE = 115200
DEFAULT_PORT = "COM25"
SYNC = b"\xA5\x5A"
FRAME_FORMATS = {
    1: "<2sBBBBIHHhhhHH",      # 旧固件：24字节
    2: "<2sBBBBIHHhhhHHHhHH",  # 当前固件：IAC RMS、PA6及PC4电流数据
    3: "<2sBBBBBBIHHhhhHHHhHhH",  # 串口调试固件：故障码、快照状态、有功功率
    4: "<2sBBBBBBIHHhhhHHHhHhBBH",  # V4：逆变器链路状态(38字节)
}


def iso_now() -> str:
    return datetime.now().astimezone().isoformat(timespec="milliseconds")


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class FrameParser:
    def __init__(self) -> None:
        self.buffer = bytearray()
        self.crc_errors = 0
        self.version_errors = 0

    def feed(self, data: bytes) -> list[dict[str, int | float | None]]:
        self.buffer.extend(data)
        frames: list[dict[str, int | float | None]] = []
        while True:
            start = self.buffer.find(SYNC)
            if start < 0:
                self.buffer[:] = self.buffer[-1:] if self.buffer[-1:] == SYNC[:1] else b""
                break
            if start:
                del self.buffer[:start]
            if len(self.buffer) < 3:
                break

            version = self.buffer[2]
            frame_format = FRAME_FORMATS.get(version)
            if frame_format is None:
                self.version_errors += 1
                del self.buffer[0]
                continue
            frame_size = struct.calcsize(frame_format)
            if len(self.buffer) < frame_size:
                break

            packet = bytes(self.buffer[:frame_size])
            values = struct.unpack(frame_format, packet)
            if crc16_ccitt(packet[:-2]) != values[-1]:
                self.crc_errors += 1
                del self.buffer[0]
                continue
            del self.buffer[:frame_size]

            if version >= 3:
                frame = {
                    "protocol": version,
                    "seq": values[2],
                    "flags": values[3],
                    "keys": values[4],
                    "fault_code": values[5],
                    "capture_state": values[6],
                    "uptime": values[7],
                    "vac_rms": values[8] / 10.0,
                    "vdc": values[9] / 10.0,
                    "iac": values[10] / 100.0,
                    "vac": values[11] / 10.0,
                    "mod": values[12] / 10000.0,
                    "vref": values[13] / 10.0,
                    "iac_rms": values[14] / 100.0,
                    "iac_raw": values[15],
                    "idc": values[16] / 100.0,
                    "idc_raw": values[17],
                    "input_power_w": values[18] / 10.0,
                }
                if version >= 4:
                    inv_byte = values[19]
                    coord_byte = values[20]
                    frame["inv_link_state"] = inv_byte & 0x03
                    frame["inv_link_ok"] = bool(inv_byte & 0x04)
                    frame["inv_running"] = bool(inv_byte & 0x08)
                    frame["coord_graceful_stop"] = bool(coord_byte & 0x01)
                    frame["coord_fault_notify"] = bool(coord_byte & 0x02)
                    frame["coord_start_notify"] = bool(coord_byte & 0x04)
                else:
                    frame["inv_link_state"] = None
                    frame["inv_link_ok"] = None
                    frame["inv_running"] = None
            else:
                frame = {
                    "protocol": version,
                    "seq": values[2],
                    "flags": values[3],
                    "keys": values[4],
                    "fault_code": None,
                    "capture_state": None,
                    "uptime": values[5],
                    "vac_rms": values[6] / 10.0,
                    "vdc": values[7] / 10.0,
                    "iac": values[8] / 100.0,
                    "vac": values[9] / 10.0,
                    "mod": values[10] / 10000.0,
                    "vref": values[11] / 10.0,
                    "iac_rms": None,
                    "iac_raw": None,
                    "idc": None,
                    "idc_raw": None,
                    "input_power_w": None,
                }
                if version >= 2:
                    frame["iac_rms"] = values[12] / 100.0
                    frame["iac_raw"] = values[13]
                    frame["idc"] = values[14] / 100.0
                    frame["idc_raw"] = values[15]
            frames.append(frame)
        return frames


class LatestStore:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.lock = threading.Lock()
        self.data: dict[str, Any] = {
            "app": APP_NAME,
            "status": "ready",
            "connected": False,
            "timestamp": iso_now(),
            "latest_file": str(path),
            "api": API_URL,
        }
        self._write_atomic(self.data)

    def publish(self, **changes: Any) -> dict[str, Any]:
        with self.lock:
            self.data.update(changes)
            self.data["timestamp"] = iso_now()
            snapshot = dict(self.data)
            self._write_atomic(snapshot)
            return snapshot

    def snapshot(self) -> dict[str, Any]:
        with self.lock:
            return dict(self.data)

    def _write_atomic(self, value: dict[str, Any]) -> None:
        temp_path = self.path.with_suffix(self.path.suffix + ".tmp")
        payload = json.dumps(value, ensure_ascii=False, indent=2)
        # Windows readers can briefly hold the destination and make replace()
        # return WinError 5.  A telemetry-cache collision must never be treated
        # as a serial-port failure, so retry briefly and let the next frame
        # publish again if the reader keeps the file open.
        for attempt in range(8):
            try:
                temp_path.write_text(payload, encoding="utf-8")
                temp_path.replace(self.path)
                return
            except PermissionError:
                if attempt == 7:
                    return
                time.sleep(0.005)


class ReadingHandler(http.server.BaseHTTPRequestHandler):
    store: LatestStore

    def do_GET(self) -> None:  # noqa: N802
        if self.path.split("?", 1)[0] not in ("/", "/reading", "/health"):
            self.send_error(404, "Use /reading")
            return
        payload = json.dumps(self.store.snapshot(), ensure_ascii=False).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, _format: str, *args: Any) -> None:
        return


def start_api(store: LatestStore) -> http.server.ThreadingHTTPServer | None:
    handler = type("PfcReadingHandler", (ReadingHandler,), {"store": store})
    try:
        server = http.server.ThreadingHTTPServer(("127.0.0.1", API_PORT), handler)
    except OSError:
        return None
    threading.Thread(target=server.serve_forever, name="pfc-reading-api", daemon=True).start()
    return server


def system_state(flags: int) -> str:
    if not flags & 0x08:
        return "CAL"
    if flags & 0x04:
        return "FAULT"
    if flags & 0x02:
        return "RUN"
    return "READY"


class PfcMonitor:
    BG = "#10151c"
    PANEL = "#19222d"
    TEXT = "#e7edf4"
    MUTED = "#8b99a8"
    GREEN = "#20c997"
    CYAN = "#45c8ff"
    AMBER = "#f6ad55"
    RED = "#ff5d6c"
    OFF = "#46515e"

    # (code, short, 中文名, 触发条件) — 与 control.h 保持同步
    FAULT_INFO = {
        0x01: ("0x01 OCP",  "交流瞬时过流", "|IAC|>=5A 连续 20 样本 (1ms)"),
        0x02: ("0x02 PHASE", "相位同步失锁", "PWM 运行中 PA4 周期非法/丢失"),
        0x03: ("0x03 OVP",  "直流母线过压", "VDC>=80V 连续 2 样本 (100us)"),
    }
    CAPTURE_LABELS = {0: "IDLE", 1: "ARMED", 2: "FROZEN"}

    def __init__(self, root: tk.Tk, store: LatestStore,
                 api_server: http.server.ThreadingHTTPServer | None) -> None:
        self.root = root
        self.store = store
        self.api_server = api_server
        self.port: serial.Serial | None = None
        self.parser = FrameParser()
        self.last_frame_time = 0.0
        self.connection_started = 0.0
        self.last_sequence: int | None = None
        self.frame_count = 0
        self.missed_frames = 0
        self.rate_count = 0
        self.rate_started = time.monotonic()
        self.frame_rate = 0.0
        self.next_reconnect_time = 0.0
        self.closing = False

        root.title(APP_NAME)
        root.geometry("820x640")
        root.minsize(760, 600)
        root.configure(bg=self.BG)
        root.protocol("WM_DELETE_WINDOW", self.close)

        self._build_ui()
        self.root.after(100, self.ensure_connection)
        root.after(20, self.poll_serial)
        root.after(1000, self.periodic_update)

    def _build_ui(self) -> None:
        tk.Label(self.root, text="PFC 固件实时状态", font=("Microsoft YaHei UI", 20, "bold"),
                 bg=self.BG, fg=self.TEXT).pack(pady=(14, 7))

        connection = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=10)
        connection.pack(fill="x", padx=16)
        available_ports = [p.device for p in list_ports.comports()]
        if DEFAULT_PORT not in available_ports:
            available_ports.insert(0, DEFAULT_PORT)
        self.port_var = tk.StringVar(value=DEFAULT_PORT)
        self.port_box = ttk.Combobox(connection, textvariable=self.port_var, state="normal",
                                     width=12, values=available_ports)
        self.port_box.pack(side="left", padx=(0, 4))
        self.refresh_button = ttk.Button(connection, text="刷新端口",
                                         command=self.refresh_ports)
        self.refresh_button.pack(side="left", padx=4)
        self.connect_button = ttk.Button(connection, text="断开/重连",
                                         command=self.manual_reconnect)
        self.connect_button.pack(side="left", padx=4)
        self.connection_label = tk.Label(connection, text="未连接", bg=self.PANEL, fg=self.MUTED,
                                         font=("Microsoft YaHei UI", 10, "bold"))
        self.connection_label.pack(side="right")

        iac_panel = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=10)
        iac_panel.pack(fill="x", padx=16, pady=10)
        tk.Label(iac_panel, text="整流总功耗", bg=self.PANEL, fg=self.MUTED,
                 font=("Microsoft YaHei UI", 11)).pack()
        self.input_power_var = tk.StringVar(value="--.- W")
        tk.Label(iac_panel, textvariable=self.input_power_var, bg=self.PANEL, fg=self.CYAN,
                 font=("Consolas", 34, "bold"), width=14,
                 anchor="center").pack(pady=(2, 0))

        # 故障横幅:故障锁存时显示醒目红条,快照冻结时显示橙条
        self.fault_banner_var = tk.StringVar(value="")
        self.fault_banner = tk.Label(
            self.root, textvariable=self.fault_banner_var,
            bg=self.OFF, fg="white", height=2,
            font=("Microsoft YaHei UI", 13, "bold"),
            padx=12, pady=6,
        )
        self.fault_banner.pack(fill="x", padx=16, pady=(0, 4))

        # 逆变器链路状态面板
        inv_panel = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=8)
        inv_panel.pack(fill="x", padx=16, pady=(0, 4))
        tk.Label(inv_panel, text="逆变器", bg=self.PANEL, fg=self.MUTED,
                 font=("Microsoft YaHei UI", 10)).pack(side="left")
        self.inv_link_var = tk.StringVar(value="链路: --")
        self.inv_state_var = tk.StringVar(value="状态: --")
        self.inv_link_label = tk.Label(inv_panel, textvariable=self.inv_link_var, bg=self.PANEL, fg=self.AMBER,
                 font=("Consolas", 11, "bold"), width=14, anchor="w")
        self.inv_link_label.pack(side="left", padx=(8, 16))
        self.inv_state_label = tk.Label(inv_panel, textvariable=self.inv_state_var, bg=self.PANEL, fg=self.TEXT,
                 font=("Consolas", 11, "bold"), width=22, anchor="w")
        self.inv_state_label.pack(side="left")

        status_panel = tk.Frame(self.root, bg=self.BG)
        status_panel.pack(fill="x", padx=16)
        self.indicators: dict[str, tk.Label] = {}
        for column, name in enumerate(("状态", "PFC", "PWM", "ADC", "故障")):
            tile = tk.Frame(status_panel, bg=self.PANEL, padx=8, pady=7)
            tile.grid(row=0, column=column, sticky="nsew", padx=3)
            tk.Label(tile, text=name, bg=self.PANEL, fg=self.MUTED,
                     font=("Microsoft YaHei UI", 9)).pack()
            label = tk.Label(tile, text="--", bg=self.OFF, fg="white", width=11,
                             font=("Microsoft YaHei UI", 10, "bold"), pady=3)
            label.pack(pady=(4, 0))
            self.indicators[name] = label
            status_panel.grid_columnconfigure(column, weight=1)

        values = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=9)
        values.pack(fill="both", expand=True, padx=16, pady=10)
        self.value_vars: dict[str, tk.StringVar] = {}
        value_items = (
            ("VAC有效值", "0.0 V"), ("VDC", "0.0 V"),
            ("IAC瞬时值", "0.00 A"), ("PA6 ADC", "0 / 0.000 V"),
            ("DCIOUT", "0.00 A"), ("PC4 ADC", "0 / 0.000 V"),
            ("VAC瞬时值", "0.0 V"), ("调制比", "0.00 %"),
            ("VDC给定", "0.0 V"), ("运行时间", "00:00:00"),
            ("数据频率", "0.0 Hz"), ("协议版本", "--"),
        )
        for index, (name, initial) in enumerate(value_items):
            row, column = divmod(index, 2)
            cell = tk.Frame(values, bg=self.PANEL)
            cell.grid(row=row, column=column, sticky="ew", padx=12, pady=5)
            tk.Label(cell, text=name, bg=self.PANEL, fg=self.MUTED,
                     font=("Microsoft YaHei UI", 10)).pack(side="left")
            variable = tk.StringVar(value=initial)
            tk.Label(cell, textvariable=variable, bg=self.PANEL, fg=self.TEXT,
                     font=("Consolas", 14, "bold"), width=18,
                     anchor="e").pack(side="right")
            self.value_vars[name] = variable
            values.grid_columnconfigure(column, weight=1)

        self.footer_var = tk.StringVar(
            value=f"共享文件: {LATEST_PATH.name}  |  API: {API_URL}"
        )
        tk.Label(self.root, textvariable=self.footer_var, bg=self.BG, fg=self.MUTED,
                 font=("Microsoft YaHei UI", 9)).pack(pady=(0, 9))

    def refresh_ports(self) -> None:
        ports = [p.device for p in list_ports.comports()]
        current = self.port_var.get().strip()
        if current and current not in ports:
            ports.insert(0, current)
        self.port_box["values"] = ports

    def manual_reconnect(self) -> None:
        if self.port is not None:
            self.drop_connection("用户手动断开")
        else:
            self.next_reconnect_time = 0.0
            self.ensure_connection()

    def connect(self) -> None:
        if self.port is not None or self.closing:
            return
        device = self.port_var.get().strip() or DEFAULT_PORT
        try:
            self.port = serial.Serial(device, BAUD_RATE, timeout=0)
            self.port.reset_input_buffer()
        except (serial.SerialException, OSError) as exc:
            self.port = None
            self.next_reconnect_time = time.monotonic() + 1.0
            self.connection_label.configure(text=f"{device} 重连中…", fg=self.AMBER)
            self.store.publish(status="reconnecting", connected=False, port=device,
                               baud=BAUD_RATE, error=str(exc))
            return
        self.parser = FrameParser()
        self.last_frame_time = 0.0
        self.connection_started = time.monotonic()
        self.last_sequence = None
        self.connection_label.configure(text=f"{device} 已连接，等待数据", fg=self.AMBER)
        self.store.publish(status="connected", connected=True, port=device, baud=BAUD_RATE, error=None)

    def drop_connection(self, reason: str | None = None) -> None:
        device = self.port_var.get().strip() or DEFAULT_PORT
        if self.port:
            try:
                self.port.close()
            except serial.SerialException:
                pass
        self.port = None
        self.next_reconnect_time = time.monotonic() + 1.0
        self.connection_label.configure(text=f"{device} 重连中…", fg=self.AMBER)
        self.store.publish(status="reconnecting", connected=False, port=device,
                           baud=BAUD_RATE, error=reason)

    def ensure_connection(self) -> None:
        if not self.closing and self.port is None and time.monotonic() >= self.next_reconnect_time:
            self.connect()

    def poll_serial(self) -> None:
        if self.port:
            try:
                waiting = self.port.in_waiting
                data = self.port.read(waiting) if waiting else b""
                for frame in self.parser.feed(data):
                    self.update_frame(frame)
            except (serial.SerialException, OSError) as exc:
                self.drop_connection(str(exc))
        else:
            self.ensure_connection()
        self.root.after(20, self.poll_serial)

    def update_frame(self, frame: dict[str, int | float | None]) -> None:
        sequence = int(frame["seq"] or 0)
        if self.last_sequence is not None:
            delta = (sequence - self.last_sequence) & 0xFF
            if 1 < delta < 128:
                self.missed_frames += delta - 1
        self.last_sequence = sequence
        self.last_frame_time = time.monotonic()
        self.frame_count += 1
        self.rate_count += 1

        flags = int(frame["flags"] or 0)
        state = system_state(flags)
        colors = {"CAL": self.AMBER, "READY": self.GREEN, "RUN": self.CYAN, "FAULT": self.RED}
        self.indicators["状态"].configure(text=state, bg=colors[state])
        self._indicator("PFC", bool(flags & 0x01), "启动", "停止", self.GREEN)
        self._indicator("PWM", bool(flags & 0x02), "输出", "关闭", self.AMBER)
        self._indicator("ADC", bool(flags & 0x08), "就绪", "校准", self.GREEN)

        # 故障代码:0x01 OCP / 0x02 PHASE / 0x03 OVP
        fault_raw = frame.get("fault_code")
        fc = int(fault_raw) if fault_raw is not None else 0
        fault_active = bool(flags & 0x04) and fc != 0
        if fault_active:
            short, name, desc = self.FAULT_INFO.get(fc, (f"0x{fc:02X}", "未知故障", ""))
            self.indicators["故障"].configure(text=short, bg=self.RED, fg="white")
            self.fault_banner_var.set(
                f"⚠ 故障锁存  {short}  {name}    {desc}\n"
                f"已停波锁存 — 按 KEY4 清故障 / KEY3 复位 MCU")
            self.fault_banner.configure(bg=self.RED, fg="white")
        else:
            self.indicators["故障"].configure(text="正常", bg=self.GREEN, fg="white")
            cap_raw = frame.get("capture_state")
            cap_label = self.CAPTURE_LABELS.get(
                int(cap_raw) if cap_raw is not None else 0, "?")
            if cap_label == "FROZEN":
                self.fault_banner_var.set(
                    "快照已冻结 (capture_state=FROZEN, fault_code=0x00 手动停止)\n"
                    "MCU 仍持有 102.4ms 故障前波形,可用 Tools\\pfc_fault_capture.py 下载")
                self.fault_banner.configure(bg=self.AMBER, fg="black")
            else:
                self.fault_banner_var.set(
                    f"系统正常 · 快照 {cap_label} · fault_code=0x{fc:02X}")
                self.fault_banner.configure(bg=self.OFF, fg="white")

        # 逆变器链路状态更新
        inv_link_ok = frame.get("inv_link_ok")
        inv_running = frame.get("inv_running")
        inv_state_val = frame.get("inv_link_state")
        coord_stop = frame.get("coord_graceful_stop")
        coord_fault = frame.get("coord_fault_notify")
        coord_start = frame.get("coord_start_notify")

        if inv_link_ok is None:
            self.inv_link_var.set("链路: 旧固件")
            self.inv_state_var.set("状态: --")
            self.inv_link_label.configure(fg=self.MUTED)
        elif not inv_link_ok:
            self.inv_link_var.set("链路: 未连接")
            self.inv_state_var.set("状态: --")
            self.inv_link_label.configure(fg=self.RED)
        else:
            self.inv_link_var.set("链路: 已连接")
            self.inv_link_label.configure(fg=self.GREEN)
            inv_state_names = {0: "已停止", 1: "等待关断", 2: "等待启动", 3: "搜索中"}
            if inv_running:
                txt = "运行中"
                color = self.CYAN
            elif coord_stop:
                txt = "正在关断"
                color = self.AMBER
            elif coord_fault:
                txt = "故障通知中"
                color = self.RED
            elif coord_start:
                txt = "等待启动"
                color = self.AMBER
            else:
                s = inv_state_names.get(inv_state_val, "未知")
                txt = f"已停止 ({s})"
                color = self.MUTED
            self.inv_state_var.set(f"状态: {txt}")
            self.inv_state_label.configure(fg=color)

        iac_rms = frame.get("iac_rms")
        input_power = frame.get("input_power_w")
        power_estimated = input_power is None
        if input_power is None and iac_rms is not None:
            input_power = abs(float(frame["vac_rms"] or 0) * float(iac_rms))
        if input_power is None:
            self.input_power_var.set("旧固件无功率")
        elif power_estimated:
            self.input_power_var.set(f"≈{float(input_power):.2f} VA")
        else:
            self.input_power_var.set(f"{float(input_power):.2f} W")
        self.value_vars["VAC有效值"].set(f"{float(frame['vac_rms'] or 0):.1f} V")
        self.value_vars["VDC"].set(f"{float(frame['vdc'] or 0):.1f} V")
        self.value_vars["IAC瞬时值"].set(f"{float(frame['iac'] or 0):.2f} A")
        raw = frame.get("iac_raw")
        self.value_vars["PA6 ADC"].set(
            "--" if raw is None else f"{int(raw)} / {int(raw) * 3.3 / 4095.0:.3f} V"
        )
        idc = frame.get("idc")
        idc_raw = frame.get("idc_raw")
        self.value_vars["DCIOUT"].set("--" if idc is None else f"{float(idc):.2f} A")
        self.value_vars["PC4 ADC"].set(
            "--" if idc_raw is None else f"{int(idc_raw)} / {int(idc_raw) * 3.3 / 4095.0:.3f} V"
        )
        self.value_vars["VAC瞬时值"].set(f"{float(frame['vac'] or 0):.1f} V")
        self.value_vars["调制比"].set(f"{float(frame['mod'] or 0) * 100.0:.2f} %")
        self.value_vars["VDC给定"].set(f"{float(frame['vref'] or 0):.1f} V")
        uptime = int(frame["uptime"] or 0)
        self.value_vars["运行时间"].set(
            f"{uptime // 3600:02d}:{uptime // 60 % 60:02d}:{uptime % 60:02d}"
        )
        self.value_vars["协议版本"].set(f"V{int(frame['protocol'] or 0)}")

        device = self.port.port if self.port else ""
        self.connection_label.configure(text=f"{device} 数据正常", fg=self.GREEN)
        self.store.publish(
            status="measuring",
            connected=True,
            port=device,
            baud=BAUD_RATE,
            state=state,
            protocol=int(frame["protocol"] or 0),
            fault_code=None if frame.get("fault_code") is None else int(frame["fault_code"] or 0),
            capture_state=None if frame.get("capture_state") is None else int(frame["capture_state"] or 0),
            sequence=sequence,
            uptime_s=uptime,
            vac_rms_v=float(frame["vac_rms"] or 0),
            vdc_v=float(frame["vdc"] or 0),
            iac_rms_a=None if iac_rms is None else float(iac_rms),
            input_power_w=None if input_power is None else float(input_power),
            input_power_estimated=power_estimated,
            iac_instant_a=float(frame["iac"] or 0),
            iac_adc_raw=None if raw is None else int(raw),
            iac_adc_v=None if raw is None else int(raw) * 3.3 / 4095.0,
            idc_a=None if idc is None else float(idc),
            idc_adc_raw=None if idc_raw is None else int(idc_raw),
            idc_adc_v=None if idc_raw is None else int(idc_raw) * 3.3 / 4095.0,
            vac_instant_v=float(frame["vac"] or 0),
            modulation=float(frame["mod"] or 0),
            vdc_reference_v=float(frame["vref"] or 0),
            flags=flags,
            keys=int(frame["keys"] or 0),
            inv_link_ok=frame.get("inv_link_ok"),
            inv_running=frame.get("inv_running"),
            inv_link_state=frame.get("inv_link_state"),
            frame_rate_hz=self.frame_rate,
            display=(f"Power {float(input_power):.2f} {'VA est' if power_estimated else 'W'}"
                     if input_power is not None else "Power unavailable"),
            error=None,
        )

    def _indicator(self, name: str, active: bool, on_text: str, off_text: str,
                   active_color: str, invert: bool = False) -> None:
        color = active_color if active else (self.GREEN if invert else self.OFF)
        self.indicators[name].configure(text=on_text if active else off_text, bg=color)

    def periodic_update(self) -> None:
        now = time.monotonic()
        elapsed = now - self.rate_started
        if elapsed > 0:
            self.frame_rate = self.rate_count / elapsed
            self.rate_count = 0
            self.rate_started = now
            self.value_vars["数据频率"].set(f"{self.frame_rate:.1f} Hz")
        if self.port and (((self.last_frame_time > 0.0) and (now - self.last_frame_time > 2.0)) or
                          ((self.last_frame_time == 0.0) and (now - self.connection_started > 2.0))):
            self.drop_connection("遥测超时，强制断开重连")
        self.footer_var.set(
            f"帧 {self.frame_count}  丢帧 {self.missed_frames}  CRC {self.parser.crc_errors}  |  "
            f"{LATEST_PATH.name}  |  {API_URL if self.api_server else 'API端口占用'}"
        )
        self.ensure_connection()
        self.root.after(1000, self.periodic_update)

    def close(self) -> None:
        self.closing = True
        if self.port:
            try:
                self.port.close()
            except serial.SerialException:
                pass
        self.port = None
        if self.api_server is not None:
            self.api_server.shutdown()
            self.api_server.server_close()
        self.root.destroy()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument("--print-latest", action="store_true", help="只读取共享JSON，不打开GUI或串口")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.print_latest:
        if not LATEST_PATH.exists():
            print(json.dumps({"status": "missing", "path": str(LATEST_PATH)}, ensure_ascii=False))
            return 1
        print(LATEST_PATH.read_text(encoding="utf-8"))
        return 0

    store = LatestStore(LATEST_PATH)
    api_server = start_api(store)
    root = tk.Tk()
    PfcMonitor(root, store, api_server)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
