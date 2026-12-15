#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
KORAD KA6003P 精密仪器风格可编程直流电源控制面板（零卡顿后台串口线程 + 完整回读）

功能特性
--------
* 零卡顿架构：串口扫描、*IDN? 识别、300 ms 实时轮询与指令下发全部运行在后台独立线程，
  窗口启动即现，拖拽与操作全程流畅。
* 智能端口识别：优先匹配 KORAD USB VID/PID (0416:5011 / USB-K-R-Com)，自动跳过蓝牙串口、
  无线 DAPLink (FAED:4873) 与 TI XDS100 (0403:A6D0)，不会误触或复位单片机。
* 精密仪器 HMI：默认石板暗色 / 浅色双主题切换、Win32 HiDPI 与 DWM 标题栏融色、
  实时电压/电流双大字仪表卡 + 滚动趋势曲线 + 功率/等效负载桥接条 + 防误触设定区。
* 硬件安全联动：遵循 KA6003P V5.9 固件特性，输出开启状态下改电压自动执行
  OUT0 → VSET1 → OUT1 安全重载；微调与预设仅修改待设值，显式点击「应用」才下发。

命令行（兼容原有全部参数）
--------------------------
    python KA6003P_Control.py --idn
    python KA6003P_Control.py --set-voltage 12.5 --set-current 0.5
    python KA6003P_Control.py --output on
    python KA6003P_Control.py --output off
    python KA6003P_Control.py --ocp on
    python KA6003P_Control.py --port COM7 --set-voltage 12.5 --output on
    python KA6003P_Control.py --theme light
"""

from collections import deque
import ctypes
from ctypes import wintypes
import math
import os
from queue import Empty, Queue
import sys
import threading
import time
import traceback
from typing import Callable, Optional
import winreg

try:
    from serial.tools import list_ports as _pyserial_list_ports
except Exception:
    _pyserial_list_ports = None

BAUDRATE = 9600
MAX_VOLTAGE = 60.0
MAX_CURRENT = 3.0
SPARKLINE_POINTS = 150

VOLTAGE_PRESETS = (5.0, 12.0, 20.0, 30.0, 45.0, 60.0)
CURRENT_PRESETS = (0.1, 0.2, 0.5, 1.0, 2.0, 3.0)


# ---------------------------------------------------------------------------
# Win32 串口驱动（纯标准库，不强制依赖 pyserial，对外接口完全兼容旧版）
# ---------------------------------------------------------------------------

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
PURGE_TXCLEAR = 0x0004
PURGE_RXCLEAR = 0x0008
MAXDWORD = 0xFFFFFFFF
ERROR_OPERATION_ABORTED = 995


class DCB(ctypes.Structure):
    _fields_ = [("raw", ctypes.c_ubyte * 28)]


class COMMTIMEOUTS(ctypes.Structure):
    _fields_ = [
        ("ReadIntervalTimeout", wintypes.DWORD),
        ("ReadTotalTimeoutMultiplier", wintypes.DWORD),
        ("ReadTotalTimeoutConstant", wintypes.DWORD),
        ("WriteTotalTimeoutMultiplier", wintypes.DWORD),
        ("WriteTotalTimeoutConstant", wintypes.DWORD),
    ]


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateFileW.restype = wintypes.HANDLE
kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR,
    wintypes.DWORD,
    wintypes.DWORD,
    ctypes.c_void_p,
    wintypes.DWORD,
    wintypes.DWORD,
    wintypes.HANDLE,
]
kernel32.BuildCommDCBW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(DCB)]
kernel32.SetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
kernel32.SetCommTimeouts.argtypes = [wintypes.HANDLE, ctypes.POINTER(COMMTIMEOUTS)]
kernel32.SetupComm.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
kernel32.PurgeComm.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.ReadFile.argtypes = [
    wintypes.HANDLE,
    ctypes.c_void_p,
    wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD),
    ctypes.c_void_p,
]
kernel32.WriteFile.argtypes = [
    wintypes.HANDLE,
    ctypes.c_void_p,
    wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD),
    ctypes.c_void_p,
]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]


class Win32Serial:
    def __init__(self, port: str, baud: int = BAUDRATE) -> None:
        self.port = port
        self.baud = baud
        self.handle = None
        self.error = ""

    def open(self) -> bool:
        path = "\\\\.\\%s" % self.port
        handle = kernel32.CreateFileW(
            path, GENERIC_READ | GENERIC_WRITE, 0, None, OPEN_EXISTING, 0, None
        )
        if handle in (None, wintypes.HANDLE(-1).value):
            self.error = "打不开 %s（被占用或不存在）" % self.port
            return False
        self.handle = handle
        dcb = DCB()
        if not kernel32.BuildCommDCBW(
            "baud=%d parity=N data=8 stop=1" % self.baud, ctypes.byref(dcb)
        ):
            self.error = "BuildCommDCB 失败"
            self.close()
            return False
        if not kernel32.SetCommState(handle, ctypes.byref(dcb)):
            self.error = "SetCommState 失败"
            self.close()
            return False
        kernel32.SetCommTimeouts(
            handle, ctypes.byref(COMMTIMEOUTS(MAXDWORD, 0, 50, 0, 400))
        )
        kernel32.SetupComm(handle, 4096, 4096)
        kernel32.PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR)
        return True

    def read(self, size: int = 256) -> Optional[bytes]:
        if self.handle is None:
            return None
        buf = ctypes.create_string_buffer(size)
        got = wintypes.DWORD(0)
        if not kernel32.ReadFile(self.handle, buf, size, ctypes.byref(got), None):
            code = ctypes.get_last_error()
            if code in (0, ERROR_OPERATION_ABORTED):
                return b""
            self.error = "读串口失败（%d）" % code
            return None
        return buf.raw[: got.value]

    def write(self, data: bytes) -> int:
        if self.handle is None:
            return 0
        done = wintypes.DWORD(0)
        if not kernel32.WriteFile(
            self.handle, data, len(data), ctypes.byref(done), None
        ):
            return 0
        return done.value

    def close(self) -> None:
        if self.handle is not None:
            kernel32.CloseHandle(self.handle)
            self.handle = None


def _port_sort_key(name: str) -> tuple[int, str]:
    digits = "".join(ch for ch in name if ch.isdigit())
    return (int(digits) if digits else 0, name)


def list_port_infos() -> list[dict]:
    """返回串口详细信息列表：[{device, description, hwid, is_korad, skip_auto}]。"""
    infos: list[dict] = []
    if _pyserial_list_ports is not None:
        try:
            for p in _pyserial_list_ports.comports():
                hwid = (p.hwid or "").upper()
                desc = p.description or p.device
                is_korad = ("VID:PID=0416:5011" in hwid) or ("USB-K-R-COM" in desc.upper())
                # 自动扫描时跳过蓝牙串口、无线 DAPLink（RTS 会复位 MCU-27!）与 XDS100
                skip_auto = (
                    ("BTHENUM" in hwid)
                    or ("VID:PID=FAED:4873" in hwid)
                    or ("VID:PID=0403:A6D0" in hwid)
                    or ("XDS100" in desc.upper())
                    or ("蓝牙" in desc)
                    or ("BLUETOOTH" in desc.upper())
                )
                infos.append(
                    {
                        "device": str(p.device),
                        "description": str(desc),
                        "hwid": hwid,
                        "is_korad": is_korad,
                        "skip_auto": skip_auto,
                    }
                )
        except Exception:
            infos = []

    if not infos:
        try:
            key = winreg.OpenKey(
                winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM"
            )
            try:
                idx = 0
                while True:
                    try:
                        _, value, _ = winreg.EnumValue(key, idx)
                    except OSError:
                        break
                    dev = str(value)
                    infos.append(
                        {
                            "device": dev,
                            "description": dev,
                            "hwid": "",
                            "is_korad": False,
                            "skip_auto": False,
                        }
                    )
                    idx += 1
            finally:
                winreg.CloseKey(key)
        except OSError:
            pass

    seen = set()
    unique = []
    for item in sorted(infos, key=lambda x: _port_sort_key(x["device"])):
        if item["device"] not in seen:
            seen.add(item["device"])
            unique.append(item)
    return unique


def list_ports() -> list[str]:
    return [item["device"] for item in list_port_infos()]


# ---------------------------------------------------------------------------
# KA6003P 硬件驱动（保持 100% 向后兼容）
# ---------------------------------------------------------------------------

class KA6003P:
    """KORAD KA6003P 驱动：写命令 + 读回 ASCII 行。"""

    def __init__(self, port: str) -> None:
        self.serial = Win32Serial(port, BAUDRATE)
        self.port = port
        self.identity = ""

    def open(self) -> bool:
        if not self.serial.open():
            return False
        reply = self.query("*IDN?", timeout=0.6)
        upper = reply.upper()
        if "KORAD" not in upper and "KA6003" not in upper:
            self.serial.close()
            self.serial.error = "%s 不是 KORAD 电源（回包：%s）" % (
                self.port,
                reply or "无",
            )
            return False
        self.identity = reply
        return True

    def close(self) -> None:
        self.serial.close()

    def write(self, command: str) -> int:
        return self.serial.write((command + "\n").encode("ascii"))

    def query(self, command: str, timeout: float = 0.5) -> str:
        self.serial.write((command + "\n").encode("ascii"))
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.serial.read(128)
            if chunk:
                data += chunk
                if data.endswith(b"\n"):
                    break
            elif chunk is None:
                break
            else:
                time.sleep(0.015)
        return data.decode("ascii", "replace").strip()

    def set_voltage(self, volts: float) -> None:
        self.write("VSET1:%.2f" % volts)

    def set_current(self, amps: float) -> None:
        self.write("ISET1:%.3f" % amps)

    def output(self, on: bool) -> None:
        self.write("OUT1" if on else "OUT0")

    def ocp(self, on: bool) -> None:
        self.write("OCP1" if on else "OCP0")

    def apply_voltage(self, volts: float) -> None:
        """设定电压并保证实际输出跟着变（V5.9 固件需关-开输出重载新设定）。"""
        self.output(False)
        time.sleep(0.12)
        self.set_voltage(volts)
        time.sleep(0.12)
        self.output(True)

    def read_voltage(self) -> Optional[float]:
        return self._to_float(self.query("VOUT1?"))

    def read_current(self) -> Optional[float]:
        return self._to_float(self.query("IOUT1?"))

    def read_vset(self) -> Optional[float]:
        return self._to_float(self.query("VSET1?"))

    def read_iset(self) -> Optional[float]:
        return self._to_float(self.query("ISET1?"))

    @staticmethod
    def _to_float(text: str) -> Optional[float]:
        try:
            return float(text)
        except (TypeError, ValueError):
            return None


def find_power_supply(preferred: Optional[str] = None) -> tuple[Optional[str], Optional[KA6003P]]:
    """
    智能查找 KORAD 电源：
    1. 优先尝试用户指定端口；
    2. 其次优先尝试 USB VID:PID=0416:5011 (USB-K-R-Com)；
    3. 跳过蓝牙串口、无线 DAPLink (FAED:4873) 与 XDS100 (0403:A6D0)，杜绝卡顿与误复位。
    """
    infos = list_port_infos()
    candidates: list[str] = []
    if preferred:
        candidates.append(preferred)
    for item in infos:
        if item["is_korad"] and item["device"] not in candidates:
            candidates.append(item["device"])
    for item in infos:
        if not item["skip_auto"] and item["device"] not in candidates:
            candidates.append(item["device"])

    for port in candidates:
        device = KA6003P(port)
        if device.open():
            return port, device
        device.close()
    return None, None


# ---------------------------------------------------------------------------
# 精密仪器 HMI 主题、Win32 HiDPI 与 DWM 标题栏融色（遵循 HOST_GUI_STYLE_GUIDE.md）
# ---------------------------------------------------------------------------

DARK_THEME = {
    "name": "dark",
    "is_dark": True,
    "bg": "#0B0F17",
    "surface": "#121824",
    "surface_alt": "#161E2E",
    "well": "#0D121C",
    "border": "#1F2A3C",
    "border_strong": "#31415A",
    "text": "#F1F5F9",
    "text_secondary": "#94A3B8",
    "text_muted": "#64748B",
    # Channel colors
    "volt_fg": "#F59E0B",
    "volt_soft": "#261B0B",
    "volt_fill": "#22190D",
    "volt_border": "#6B460E",
    "curr_fg": "#38BDF8",
    "curr_soft": "#0B2233",
    "curr_fill": "#0D2335",
    "curr_border": "#144869",
    # Semantics
    "ok": "#10B981",
    "ok_hover": "#059669",
    "ok_press": "#047857",
    "ok_soft": "#0B261E",
    "ok_border": "#115E46",
    "accent": "#3B82F6",
    "accent_hover": "#2563EB",
    "accent_press": "#1D4ED8",
    "accent_soft": "#10213D",
    "accent_border": "#1E4680",
    "danger": "#EF4444",
    "danger_solid": "#DC2626",
    "danger_hover": "#B91C1C",
    "danger_press": "#991B1B",
    "danger_soft": "#2A1215",
    "danger_border": "#7F1D1D",
    "warn": "#F59E0B",
    "warn_soft": "#281D0C",
    "warn_border": "#78490F",
    # Controls
    "btn_bg": "#1A2334",
    "btn_hover": "#233047",
    "btn_press": "#151D2B",
    "btn_disabled_bg": "#141A26",
    "btn_disabled_fg": "#475569",
    "btn_disabled_border": "#1C2434",
    "gridline": "#1B2537",
    "popup_bg": "#141B29",
    "popup_hover": "#1F2B40",
}

LIGHT_THEME = {
    "name": "light",
    "is_dark": False,
    "bg": "#EFF3F8",
    "surface": "#FFFFFF",
    "surface_alt": "#F8FAFC",
    "well": "#F4F7FB",
    "border": "#DCE4F0",
    "border_strong": "#B8C7DC",
    "text": "#0F172A",
    "text_secondary": "#475569",
    "text_muted": "#7C8BA1",
    # Channel colors
    "volt_fg": "#C2590A",
    "volt_soft": "#FFF4E8",
    "volt_fill": "#FDECD6",
    "volt_border": "#F2C694",
    "curr_fg": "#0274B3",
    "curr_soft": "#EAF6FF",
    "curr_fill": "#D7EEFF",
    "curr_border": "#9CD3F5",
    # Semantics
    "ok": "#059669",
    "ok_hover": "#047857",
    "ok_press": "#065F46",
    "ok_soft": "#E8FAF3",
    "ok_border": "#8EE0C1",
    "accent": "#2563EB",
    "accent_hover": "#1D4ED8",
    "accent_press": "#1E40AF",
    "accent_soft": "#EBF2FF",
    "accent_border": "#A5C4FA",
    "danger": "#DC2626",
    "danger_solid": "#DC2626",
    "danger_hover": "#B91C1C",
    "danger_press": "#991B1B",
    "danger_soft": "#FEF0F0",
    "danger_border": "#F5B4B4",
    "warn": "#D97706",
    "warn_soft": "#FEF6E7",
    "warn_border": "#F3CA7A",
    # Controls
    "btn_bg": "#F4F7FB",
    "btn_hover": "#E6EEF8",
    "btn_press": "#D9E4F2",
    "btn_disabled_bg": "#F1F5F9",
    "btn_disabled_fg": "#94A3B8",
    "btn_disabled_border": "#E2E8F0",
    "gridline": "#E5ECF5",
    "popup_bg": "#FFFFFF",
    "popup_hover": "#EEF4FC",
}


class RECT(ctypes.Structure):
    _fields_ = [
        ("left", wintypes.LONG),
        ("top", wintypes.LONG),
        ("right", wintypes.LONG),
        ("bottom", wintypes.LONG),
    ]


def enable_windows_dpi_awareness() -> None:
    if sys.platform != "win32":
        return
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


def work_area() -> tuple[int, int, int, int]:
    try:
        area = RECT()
        user32 = ctypes.windll.user32
        user32.SystemParametersInfoW.argtypes = [
            wintypes.UINT,
            wintypes.UINT,
            ctypes.c_void_p,
            wintypes.UINT,
        ]
        if user32.SystemParametersInfoW(0x0030, 0, ctypes.byref(area), 0):
            return area.left, area.top, area.right, area.bottom
    except Exception:
        pass
    return 0, 0, 1920, 1080


def _hex_to_colorref(hex_color: str) -> int:
    c = hex_color.lstrip("#")
    r, g, b = int(c[0:2], 16), int(c[2:4], 16), int(c[4:6], 16)
    return (b << 16) | (g << 8) | r


def apply_windows_titlebar_theme(root, theme: dict) -> None:
    if sys.platform != "win32":
        return
    try:
        root.update_idletasks()
        hwnd = ctypes.windll.user32.GetParent(root.winfo_id()) or root.winfo_id()
        dwm = ctypes.windll.dwmapi.DwmSetWindowAttribute
        dark_val = ctypes.c_int(1 if theme["is_dark"] else 0)
        for attr in (20, 19):
            dwm(hwnd, attr, ctypes.byref(dark_val), ctypes.sizeof(dark_val))
        caption_color = ctypes.c_int(_hex_to_colorref(theme["bg"]))
        dwm(hwnd, 35, ctypes.byref(caption_color), ctypes.sizeof(caption_color))
        text_color = ctypes.c_int(_hex_to_colorref(theme["text"]))
        dwm(hwnd, 36, ctypes.byref(text_color), ctypes.sizeof(text_color))
    except Exception:
        pass


def build_instrument_icon(tk_mod):
    """程序化生成 32x32 直流电源矢量图标，替换默认 Tkinter 羽毛图标。"""
    img = tk_mod.PhotoImage(width=32, height=32)
    bg = "#0B0F17"
    frame = "#1F2A3C"
    amber = "#F59E0B"
    blue = "#38BDF8"
    img.put(bg, to=(0, 0, 32, 32))
    img.put(frame, to=(2, 2, 30, 4))
    img.put(frame, to=(2, 28, 30, 30))
    img.put(frame, to=(2, 2, 4, 30))
    img.put(frame, to=(28, 2, 30, 30))
    # 电源波纹 / 直流双轨标志
    img.put(amber, to=(6, 9, 26, 13))
    img.put(blue, to=(6, 17, 11, 21))
    img.put(blue, to=(13, 17, 19, 21))
    img.put(blue, to=(21, 17, 26, 21))
    return img


def rounded_rect_points(
    x1: float, y1: float, x2: float, y2: float, radius: float, steps: int = 5
) -> list[float]:
    r = max(0.0, min(radius, (x2 - x1) / 2.0, (y2 - y1) / 2.0))
    if r <= 0.5:
        return [x1, y1, x2, y1, x2, y2, x1, y2]
    pts: list[float] = []
    corners = (
        (x2 - r, y1 + r, -90, 0),
        (x2 - r, y2 - r, 0, 90),
        (x1 + r, y2 - r, 90, 180),
        (x1 + r, y1 + r, 180, 270),
    )
    for cx, cy, start_deg, end_deg in corners:
        for i in range(steps + 1):
            ang = math.radians(start_deg + (end_deg - start_deg) * i / steps)
            pts.extend((cx + r * math.cos(ang), cy + r * math.sin(ang)))
    return pts


def draw_rounded_rect(canvas, x1, y1, x2, y2, radius, *, fill="", outline="", width=1.0):
    pts = rounded_rect_points(x1, y1, x2, y2, radius)
    return canvas.create_polygon(pts, fill=fill, outline=outline, width=width, smooth=False)


# ---------------------------------------------------------------------------
# 后台串口工作线程（彻底消除启动卡顿与轮询阻塞）
# ---------------------------------------------------------------------------

class PowerWorker:
    """后台独占管理 KA6003P 串口通信，主线程全程非阻塞。"""

    POLL_INTERVAL = 0.30

    def __init__(self, event_queue: Queue) -> None:
        self._events = event_queue
        self._cmds: Queue = Queue()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, name="KA6003PWorker", daemon=True)
        self._device: Optional[KA6003P] = None
        self._output_on = False
        self._ocp_on = True

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._cmds.put(("shutdown", None))
        if self._thread.is_alive():
            self._thread.join(timeout=1.0)

    def post(self, action: str, payload=None) -> None:
        self._cmds.put((action, payload))

    def _emit(self, kind: str, payload=None) -> None:
        self._events.put((kind, payload))

    def _log(self, msg: str) -> None:
        self._emit("log", msg)

    def _close_device(self) -> None:
        if self._device is not None:
            try:
                self._device.close()
            except Exception:
                pass
            self._device = None

    def _refresh_setpoints_locked(self) -> None:
        if self._device is None:
            return
        vset = self._device.read_vset()
        iset = self._device.read_iset()
        vout = self._device.read_voltage()
        iout = self._device.read_current()
        if vout is not None and iout is not None:
            if vout >= 0.05 or iout >= 0.005:
                self._output_on = True
        self._emit(
            "setpoints",
            {
                "vset": vset,
                "iset": iset,
                "vout": vout,
                "iout": iout,
                "output_on": self._output_on,
                "ocp_on": self._ocp_on,
            },
        )

    def _run(self) -> None:
        next_poll = time.monotonic() + self.POLL_INTERVAL
        while not self._stop.is_set():
            timeout = 0.05
            if self._device is not None:
                rem = next_poll - time.monotonic()
                timeout = max(0.01, min(0.05, rem))

            try:
                action, payload = self._cmds.get(timeout=timeout)
            except Empty:
                action, payload = None, None

            if action == "shutdown":
                break
            elif action == "scan_ports":
                infos = list_port_infos()
                self._emit("ports", infos)
            elif action == "connect":
                self._handle_connect(payload)
                next_poll = time.monotonic() + self.POLL_INTERVAL
            elif action == "disconnect":
                self._close_device()
                self._output_on = False
                self._emit("disconnected", "已断开串口")
            elif action == "apply_voltage":
                self._handle_apply_voltage(float(payload))
                next_poll = time.monotonic() + self.POLL_INTERVAL
            elif action == "apply_current":
                self._handle_apply_current(float(payload))
                next_poll = time.monotonic() + self.POLL_INTERVAL
            elif action == "output":
                self._handle_output(bool(payload))
                next_poll = time.monotonic() + 0.15
            elif action == "ocp":
                self._handle_ocp(bool(payload))
                next_poll = time.monotonic() + self.POLL_INTERVAL

            if self._device is not None and time.monotonic() >= next_poll:
                self._poll_once()
                next_poll = time.monotonic() + self.POLL_INTERVAL

        self._close_device()

    def _handle_connect(self, preferred: Optional[str]) -> None:
        self._close_device()
        self._emit("connecting", preferred or "自动识别")
        if preferred:
            dev = KA6003P(preferred)
            if dev.open():
                port, device = preferred, dev
            else:
                err = dev.serial.error or f"无法打开 {preferred}"
                dev.close()
                self._emit("connect_failed", err)
                return
        else:
            port, device = find_power_supply(None)
            if device is None:
                self._emit("connect_failed", "未检测到 KORAD KA6003P 电源，可手动选择端口连接")
                return

        self._device = device
        self._output_on = False
        self._emit("connected", {"port": port, "identity": device.identity})
        self._refresh_setpoints_locked()

    def _handle_apply_voltage(self, volts: float) -> None:
        if self._device is None:
            return
        volts = max(0.0, min(MAX_VOLTAGE, volts))
        if self._output_on:
            # KA6003P V5.9 固件要求：输出开启时改电压必须 OUT0 -> VSET1 -> OUT1 重载
            self._device.output(False)
            time.sleep(0.12)
            self._device.set_voltage(volts)
            time.sleep(0.12)
            self._device.output(True)
            self._log(f"→ VSET1:{volts:.2f}（输出开启态已自动关-开重载生效）")
        else:
            self._device.set_voltage(volts)
            time.sleep(0.08)
            self._log(f"→ VSET1:{volts:.2f}")
        self._refresh_setpoints_locked()

    def _handle_apply_current(self, amps: float) -> None:
        if self._device is None:
            return
        amps = max(0.0, min(MAX_CURRENT, amps))
        self._device.set_current(amps)
        time.sleep(0.06)
        self._log(f"→ ISET1:{amps:.3f}")
        self._refresh_setpoints_locked()

    def _handle_output(self, on: bool) -> None:
        if self._device is None:
            return
        self._device.output(on)
        self._output_on = on
        self._log("→ OUT1（开启输出）" if on else "→ OUT0（立即关断）")
        self._emit("output_state", on)
        time.sleep(0.10)
        self._poll_once()

    def _handle_ocp(self, on: bool) -> None:
        if self._device is None:
            return
        self._device.ocp(on)
        self._ocp_on = on
        self._log("→ OCP1（过流保护已开）" if on else "→ OCP0（过流保护已关）")
        self._emit("ocp_state", on)

    def _poll_once(self) -> None:
        if self._device is None:
            return
        try:
            vout = self._device.read_voltage()
            iout = self._device.read_current()
            if vout is None and iout is None:
                if self._device.serial.error:
                    err = self._device.serial.error
                    self._close_device()
                    self._output_on = False
                    self._emit("disconnected", f"串口通信中断：{err}")
                return
            if vout is not None and iout is not None:
                if vout >= 0.08 or iout >= 0.005:
                    self._output_on = True
                elif not self._output_on:
                    self._output_on = False
            self._emit(
                "reading",
                {"vout": vout, "iout": iout, "output_on": self._output_on},
            )
        except Exception as exc:
            self._log(f"轮询异常：{exc}")


# ---------------------------------------------------------------------------
# GUI 构造（延迟导入 tkinter，纯 CLI 调用零 GUI 开销）
# ---------------------------------------------------------------------------

def run_gui(port_hint: Optional[str] = None, theme_name: str = "dark") -> None:
    enable_windows_dpi_awareness()
    import tkinter as tk
    import tkinter.font as tkf

    class FontKit:
        def __init__(self, root: tk.Tk) -> None:
            available = set(tkf.families(root))
            self.ui = "Microsoft YaHei UI" if "Microsoft YaHei UI" in available else "Segoe UI"
            self.mono = (
                "Cascadia Mono"
                if "Cascadia Mono" in available
                else ("Consolas" if "Consolas" in available else "Courier New")
            )
            self.tech = "Bahnschrift" if "Bahnschrift" in available else self.ui

        def ui_font(self, size: int, bold: bool = False) -> tuple:
            return (self.ui, size, "bold") if bold else (self.ui, size)

        def mono_font(self, size: int, bold: bool = False) -> tuple:
            return (self.mono, size, "bold") if bold else (self.mono, size)

        def tech_font(self, size: int, bold: bool = False) -> tuple:
            return (self.tech, size, "bold") if bold else (self.tech, size)

    class ModernButton(tk.Canvas):
        def __init__(
            self,
            parent: tk.Misc,
            text: str,
            command: Optional[Callable[[], None]],
            fonts: FontKit,
            scale: float,
            *,
            variant: str = "neutral",
            width: int = 92,
            height: int = 34,
            radius: int = 8,
            font_size: int = 9,
            bold: bool = True,
        ) -> None:
            self._scale = scale
            self._bw = max(24, round(width * scale))
            self._bh = max(22, round(height * scale))
            self._radius = max(4, round(radius * scale))
            super().__init__(
                parent,
                width=self._bw,
                height=self._bh,
                highlightthickness=0,
                bd=0,
                cursor="hand2",
            )
            self._text = text
            self._command = command
            self._fonts = fonts
            self._variant = variant
            self._font_size = font_size
            self._bold = bold
            self._enabled = True
            self._hovered = False
            self._pressed = False
            self._theme = DARK_THEME
            self._parent_bg = DARK_THEME["bg"]

            self.bind("<Enter>", self._on_enter)
            self.bind("<Leave>", self._on_leave)
            self.bind("<ButtonPress-1>", self._on_press)
            self.bind("<ButtonRelease-1>", self._on_release)

        def set_theme(self, theme: dict, parent_bg: str) -> None:
            self._theme = theme
            self._parent_bg = parent_bg
            self.configure(bg=parent_bg)
            self._redraw()

        def set_text(self, text: str) -> None:
            if text != self._text:
                self._text = text
                self._redraw()

        def set_variant(self, variant: str) -> None:
            if variant != self._variant:
                self._variant = variant
                self._redraw()

        def set_enabled(self, enabled: bool) -> None:
            if enabled != self._enabled:
                self._enabled = enabled
                self.configure(cursor="hand2" if enabled else "arrow")
                if not enabled:
                    self._hovered = False
                    self._pressed = False
                self._redraw()

        def _palette(self) -> tuple[str, str, str]:
            t = self._theme
            if not self._enabled:
                return t["btn_disabled_bg"], t["btn_disabled_border"], t["btn_disabled_fg"]
            v = self._variant
            if v == "primary":
                bg = t["ok_press"] if self._pressed else (t["ok_hover"] if self._hovered else t["ok"])
                return bg, bg, "#FFFFFF"
            if v == "accent":
                bg = t["accent_press"] if self._pressed else (t["accent_hover"] if self._hovered else t["accent"])
                return bg, bg, "#FFFFFF"
            if v == "danger":
                bg = t["danger_press"] if self._pressed else (t["danger_hover"] if self._hovered else t["danger_solid"])
                return bg, bg, "#FFFFFF"
            if v == "warn_soft":
                bg = t["warn_soft"]
                return bg, t["warn_border"], t["warn"]
            if v == "ok_soft":
                bg = t["ok_soft"]
                return bg, t["ok_border"], t["ok"]
            if v == "chip_active":
                return t["accent_soft"], t["accent"], t["accent"]
            bg = t["btn_press"] if self._pressed else (t["btn_hover"] if self._hovered else t["btn_bg"])
            border = t["border_strong"] if self._hovered else t["border"]
            return bg, border, t["text"]

        def _redraw(self) -> None:
            self.delete("all")
            bg, border, fg = self._palette()
            draw_rounded_rect(
                self, 1, 1, self._bw - 1, self._bh - 1, self._radius, fill=bg, outline=border, width=1.0
            )
            self.create_text(
                self._bw / 2,
                self._bh / 2,
                text=self._text,
                fill=fg,
                font=self._fonts.ui_font(self._font_size, bold=self._bold),
            )

        def _on_enter(self, _e) -> None:
            if self._enabled:
                self._hovered = True
                self._redraw()

        def _on_leave(self, _e) -> None:
            self._hovered = False
            self._pressed = False
            self._redraw()

        def _on_press(self, _e) -> None:
            if self._enabled:
                self._pressed = True
                self._redraw()

        def _on_release(self, event) -> None:
            was_pressed = self._pressed
            self._pressed = False
            self._redraw()
            if (
                was_pressed
                and self._enabled
                and self._command is not None
                and 0 <= event.x <= self._bw
                and 0 <= event.y <= self._bh
            ):
                self._command()

    class PortSelector(tk.Canvas):
        """自绘深/浅色串口下拉选择器（替代白底原生 ttk.Combobox）。"""

        def __init__(
            self,
            parent: tk.Misc,
            fonts: FontKit,
            scale: float,
            width: int = 235,
            height: int = 34,
        ) -> None:
            self._scale = scale
            self._bw = round(width * scale)
            self._bh = round(height * scale)
            self._radius = round(8 * scale)
            super().__init__(
                parent, width=self._bw, height=self._bh, highlightthickness=0, bd=0, cursor="hand2"
            )
            self._fonts = fonts
            self._theme = DARK_THEME
            self._parent_bg = DARK_THEME["bg"]
            self._values: list[str] = []
            self._selected = ""
            self._enabled = True
            self._hovered = False
            self._popup: Optional[tk.Toplevel] = None

            self.bind("<Enter>", self._on_enter)
            self.bind("<Leave>", self._on_leave)
            self.bind("<Button-1>", self._toggle_popup)

        def set_theme(self, theme: dict, parent_bg: str) -> None:
            self._theme = theme
            self._parent_bg = parent_bg
            self.configure(bg=parent_bg)
            self._redraw()

        def set_values(self, values: list[str], selected: Optional[str] = None) -> None:
            self._values = list(values)
            if selected is not None:
                self._selected = selected
            elif self._selected not in self._values:
                self._selected = self._values[0] if self._values else ""
            self._redraw()

        def get(self) -> str:
            return self._selected

        def set(self, value: str) -> None:
            self._selected = value
            self._redraw()

        def set_enabled(self, enabled: bool) -> None:
            self._enabled = enabled
            self.configure(cursor="hand2" if enabled else "arrow")
            if not enabled:
                self._close_popup()
            self._redraw()

        def _redraw(self) -> None:
            self.delete("all")
            t = self._theme
            bg = t["surface"] if self._enabled else t["btn_disabled_bg"]
            border = (
                t["border_strong"]
                if (self._hovered and self._enabled)
                else (t["border"] if self._enabled else t["btn_disabled_border"])
            )
            fg = t["text"] if (self._selected and self._enabled) else t["text_muted"]
            draw_rounded_rect(
                self, 1, 1, self._bw - 1, self._bh - 1, self._radius, fill=bg, outline=border, width=1.0
            )
            label = self._selected or "选择电源串口…"
            if len(label) > 28:
                label = label[:27] + "…"
            self.create_text(
                round(11 * self._scale),
                self._bh / 2,
                text=label,
                fill=fg,
                anchor="w",
                font=self._fonts.ui_font(9),
            )
            cx = self._bw - round(14 * self._scale)
            cy = self._bh / 2
            d = round(3.5 * self._scale)
            self.create_polygon(
                cx - d, cy - d * 0.45, cx + d, cy - d * 0.45, cx, cy + d * 0.65,
                fill=t["text_secondary"] if self._enabled else t["text_muted"],
                outline="",
            )

        def _on_enter(self, _e) -> None:
            if self._enabled:
                self._hovered = True
                self._redraw()

        def _on_leave(self, _e) -> None:
            self._hovered = False
            self._redraw()

        def _close_popup(self) -> None:
            if self._popup is not None:
                try:
                    self._popup.destroy()
                except Exception:
                    pass
                self._popup = None

        def _toggle_popup(self, _e) -> None:
            if not self._enabled or not self._values:
                return
            if self._popup is not None:
                self._close_popup()
                return
            t = self._theme
            pop = tk.Toplevel(self)
            pop.overrideredirect(True)
            pop.attributes("-topmost", True)
            pop.configure(bg=t["border_strong"])
            inner = tk.Frame(pop, bg=t["popup_bg"])
            inner.pack(fill="both", expand=True, padx=1, pady=1)

            for item in self._values:
                lbl = tk.Label(
                    inner,
                    text=item,
                    bg=t["popup_hover"] if item == self._selected else t["popup_bg"],
                    fg=t["text"],
                    font=self._fonts.ui_font(9),
                    anchor="w",
                    padx=round(10 * self._scale),
                    pady=round(6 * self._scale),
                    cursor="hand2",
                )
                lbl.pack(fill="x")
                lbl.bind("<Enter>", lambda _ev, w=lbl: w.configure(bg=t["popup_hover"]))
                lbl.bind(
                    "<Leave>",
                    lambda _ev, w=lbl, v=item: w.configure(
                        bg=t["popup_hover"] if v == self._selected else t["popup_bg"]
                    ),
                )
                lbl.bind("<Button-1>", lambda _ev, v=item: self._choose(v))

            x = self.winfo_rootx()
            y = self.winfo_rooty() + self._bh + round(3 * self._scale)
            pop.geometry(f"{max(self._bw, round(260 * self._scale))}x{len(self._values)*round(30*self._scale)+4}+{x}+{y}")
            pop.bind("<FocusOut>", lambda _ev: self._close_popup())
            pop.focus_force()
            self._popup = pop

        def _choose(self, value: str) -> None:
            self._selected = value
            self._close_popup()
            self._redraw()

    class SparklineChart(tk.Canvas):
        """实时滚动趋势图，带参考设定虚线与平滑区域填充。"""

        def __init__(
            self,
            parent: tk.Misc,
            fonts: FontKit,
            scale: float,
            accent_key: str,
            fill_key: str,
            unit: str,
            min_span: float,
            height: int = 62,
        ) -> None:
            self._scale = scale
            self._h = round(height * scale)
            super().__init__(parent, height=self._h, highlightthickness=0, bd=0)
            self._fonts = fonts
            self._accent_key = accent_key
            self._fill_key = fill_key
            self._unit = unit
            self._min_span = min_span
            self._theme = DARK_THEME
            self._points: deque[float] = deque(maxlen=SPARKLINE_POINTS)
            self._target: Optional[float] = None
            self.bind("<Configure>", lambda _e: self._redraw())

        def set_theme(self, theme: dict) -> None:
            self._theme = theme
            self.configure(bg=theme["well"])
            self._redraw()

        def push(self, value: float, target: Optional[float] = None) -> None:
            self._points.append(value)
            self._target = target
            self._redraw()

        def clear(self) -> None:
            self._points.clear()
            self._target = None
            self._redraw()

        def _redraw(self) -> None:
            self.delete("all")
            w = self.winfo_width()
            h = self.winfo_height()
            if w < 30 or h < 20:
                return
            t = self._theme
            pad_x = round(6 * self._scale)
            pad_y = round(8 * self._scale)
            draw_w = max(1, w - 2 * pad_x)
            draw_h = max(1, h - 2 * pad_y)

            for frac in (0.25, 0.5, 0.75):
                gy = pad_y + draw_h * frac
                self.create_line(pad_x, gy, w - pad_x, gy, fill=t["gridline"], dash=(2, 4))

            if len(self._points) < 2:
                self.create_text(
                    w / 2,
                    h / 2,
                    text="等待实时回读曲线…",
                    fill=t["text_muted"],
                    font=self._fonts.ui_font(8),
                )
                return

            vals = list(self._points)
            lo = min(vals)
            hi = max(vals)
            if self._target is not None:
                lo = min(lo, self._target)
                hi = max(hi, self._target)
            if lo >= 0.0:
                lo = max(0.0, lo - self._min_span * 0.15)
            span = max(hi - lo, self._min_span)
            hi = lo + span * 1.10

            def to_y(v: float) -> float:
                ratio = (v - lo) / max(1e-6, hi - lo)
                return pad_y + draw_h * (1.0 - max(0.0, min(1.0, ratio)))

            n = len(vals)
            step = draw_w / max(1, SPARKLINE_POINTS - 1)
            x_start = w - pad_x - (n - 1) * step
            coords: list[float] = []
            for idx, v in enumerate(vals):
                coords.extend((x_start + idx * step, to_y(v)))

            poly = [x_start, h - pad_y] + coords + [w - pad_x, h - pad_y]
            self.create_polygon(poly, fill=t[self._fill_key], outline="")

            if self._target is not None:
                ty = to_y(self._target)
                self.create_line(pad_x, ty, w - pad_x, ty, fill=t["ok"], dash=(4, 3), width=1.0)

            self.create_line(*coords, fill=t[self._accent_key], width=max(1.5, 1.8 * self._scale), smooth=False)
            self.create_text(
                pad_x + 2,
                pad_y + 1,
                text=f"{hi:.2f}{self._unit}",
                fill=t["text_muted"],
                anchor="nw",
                font=self._fonts.mono_font(7),
            )
            self.create_text(
                pad_x + 2,
                h - pad_y - 1,
                text=f"{lo:.2f}{self._unit}",
                fill=t["text_muted"],
                anchor="sw",
                font=self._fonts.mono_font(7),
            )

    class PowerApp:
        def __init__(self, root: tk.Tk, port_hint: Optional[str], initial_theme: str) -> None:
            self.root = root
            self._port_hint = port_hint
            self._dpi = max(1.0, root.winfo_fpixels("1i") / 96.0)
            self._fonts = FontKit(root)
            self._theme = LIGHT_THEME if initial_theme == "light" else DARK_THEME
            self._port_map: dict[str, str] = {}

            self._connected = False
            self._connecting = False
            self._connected_port = ""
            self._identity = ""
            self._output_on = False
            self._ocp_on = True
            self._last_vset: Optional[float] = None
            self._last_iset: Optional[float] = None
            self._last_vout: Optional[float] = None
            self._last_iout: Optional[float] = None

            self._events: Queue = Queue()
            self._worker = PowerWorker(self._events)

            self._icon = build_instrument_icon(tk)
            root.iconphoto(True, self._icon)
            root.title("KA6003P · 精密可编程直流电源")
            w, h = self._px(920), self._px(690)
            root.geometry(f"{w}x{h}")
            root.minsize(self._px(840), self._px(630))

            self._build_ui()
            self._apply_theme()
            self._center_window()

            # 启动后台串口线程（主线程绝不阻塞！）
            self._worker.start()
            self._worker.post("scan_ports")
            # 自动识别并连接 KA6003P（在后台线程运行，界面 0 卡顿）
            self._worker.post("connect", self._port_hint)

            root.after(40, self._drain_events)
            root.protocol("WM_DELETE_WINDOW", self._on_close)

        def _px(self, n: float) -> int:
            return max(1, round(n * self._dpi))

        def _center_window(self) -> None:
            try:
                self.root.update_idletasks()
                left, top, right, bottom = work_area()
                w = self.root.winfo_width()
                h = self.root.winfo_height()
                x = left + max((right - left - w) // 2, 0)
                y = top + max((bottom - top - h) // 2, 0)
                self.root.geometry(f"+{x}+{y}")
            except Exception:
                pass

        # ---------------- UI 构建 ----------------
        def _build_ui(self) -> None:
            self._body = tk.Frame(self.root)
            self._body.pack(fill="both", expand=True, padx=self._px(16), pady=self._px(12))
            self._body.columnconfigure(0, weight=1, uniform="cards")
            self._body.columnconfigure(1, weight=1, uniform="cards")

            # 1. Header Command Bar
            self._hdr = tk.Frame(self._body)
            self._hdr.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(0, self._px(8)))

            self._brand = tk.Frame(self._hdr)
            self._brand.pack(side="left")
            self._brand_title = tk.Label(self._brand, text="KA6003P", font=self._fonts.tech_font(16, bold=True))
            self._brand_title.pack(side="left")
            self._brand_badge = tk.Label(
                self._brand,
                text=" 0–60 V · 3 A ",
                font=self._fonts.mono_font(8, bold=True),
                padx=self._px(6),
                pady=self._px(2),
            )
            self._brand_badge.pack(side="left", padx=(self._px(10), 0))

            self._hdr_right = tk.Frame(self._hdr)
            self._hdr_right.pack(side="right")
            self._baud_lbl = tk.Label(self._hdr_right, text="9600·8N1", font=self._fonts.mono_font(8))
            self._baud_lbl.pack(side="left", padx=(0, self._px(8)))

            self._port_sel = PortSelector(self._hdr_right, self._fonts, self._dpi, width=230, height=32)
            self._port_sel.pack(side="left", padx=(0, self._px(6)))

            self._refresh_btn = ModernButton(
                self._hdr_right, "↻ 刷新", self._on_refresh_ports, self._fonts, self._dpi, width=68, height=32
            )
            self._refresh_btn.pack(side="left", padx=(0, self._px(6)))

            self._conn_btn = ModernButton(
                self._hdr_right, "连接", self._on_toggle_connect, self._fonts, self._dpi,
                variant="accent", width=72, height=32
            )
            self._conn_btn.pack(side="left", padx=(0, self._px(6)))

            self._theme_btn = ModernButton(
                self._hdr_right, "☀ 浅色", self._on_toggle_theme, self._fonts, self._dpi, width=68, height=32
            )
            self._theme_btn.pack(side="left")

            # 2. Link Status Bar
            self._status_bar = tk.Frame(self._body, highlightthickness=1, bd=0)
            self._status_bar.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(0, self._px(10)))
            self._status_dot = tk.Label(self._status_bar, text="●", font=self._fonts.ui_font(10))
            self._status_dot.pack(side="left", padx=(self._px(12), self._px(4)), pady=self._px(6))
            self._status_var = tk.StringVar(self.root, "正在后台识别 KORAD KA6003P…")
            self._status_lbl = tk.Label(
                self._status_bar, textvariable=self._status_var, font=self._fonts.ui_font(9)
            )
            self._status_lbl.pack(side="left")

            self._mode_pill = tk.Label(
                self._status_bar,
                text="  ◌ 离线  ",
                font=self._fonts.ui_font(8, bold=True),
                padx=self._px(8),
                pady=self._px(2),
            )
            self._mode_pill.pack(side="right", padx=self._px(10), pady=self._px(5))

            # 3. Hero Telemetry Cards (Voltage + Current)
            self._v_card = self._build_hero_card(
                col=0,
                badge="VOLT",
                title="实际输出电压",
                unit="V",
                accent_key="volt_fg",
                fill_key="volt_fill",
                well_label="设定电压 VSET",
                min_span=0.5,
                padx=(0, self._px(7)),
            )
            self._i_card = self._build_hero_card(
                col=1,
                badge="CURR",
                title="实际输出电流",
                unit="A",
                accent_key="curr_fg",
                fill_key="curr_fill",
                well_label="限流保护 ISET",
                min_span=0.05,
                padx=(self._px(7), 0),
            )

            # 3b. Derived Power / Resistance / OCP Bridge Strip
            self._bridge = tk.Frame(self._body, highlightthickness=1, bd=0)
            self._bridge.grid(row=3, column=0, columnspan=2, sticky="ew", pady=(self._px(8), self._px(10)))
            self._power_var = tk.StringVar(self.root, "— W")
            self._res_var = tk.StringVar(self.root, "— Ω")
            self._ocp_state_var = tk.StringVar(self.root, "OCP 已开")

            self._bridge_items = []
            for label, var in (("输出功率", self._power_var), ("等效负载", self._res_var), ("过流保护", self._ocp_state_var)):
                cell = tk.Frame(self._bridge)
                cell.pack(side="left", expand=True, fill="x", padx=self._px(12), pady=self._px(7))
                l1 = tk.Label(cell, text=label, font=self._fonts.ui_font(8))
                l1.pack(side="left")
                l2 = tk.Label(cell, textvariable=var, font=self._fonts.mono_font(10, bold=True))
                l2.pack(side="right")
                self._bridge_items.append((cell, l1, l2))

            # 4. Semantic Control Deck
            self._ctrl = tk.Frame(self._body, highlightthickness=1, bd=0)
            self._ctrl.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(0, self._px(10)))
            self._ctrl.columnconfigure(0, weight=1)

            self._ctrl_top = tk.Frame(self._ctrl)
            self._ctrl_top.grid(row=0, column=0, columnspan=2, sticky="ew", padx=self._px(14), pady=(self._px(10), self._px(6)))
            self._ctrl_title = tk.Label(self._ctrl_top, text="电源输出控制", font=self._fonts.ui_font(10, bold=True))
            self._ctrl_title.pack(side="left")
            self._ctrl_sub = tk.Label(
                self._ctrl_top,
                text="微调与预设仅改待设值 · 点击「应用」下发（输出开启时自动关-开重载）",
                font=self._fonts.ui_font(8),
            )
            self._ctrl_sub.pack(side="left", padx=(self._px(10), 0))

            # Left: Voltage + Current Setpoint Rows
            self._set_panel = tk.Frame(self._ctrl)
            self._set_panel.grid(row=1, column=0, sticky="nsew", padx=(self._px(14), self._px(10)), pady=(self._px(4), self._px(12)))

            # Voltage Row
            self._v_row1 = tk.Frame(self._set_panel)
            self._v_row1.pack(fill="x", pady=(0, self._px(6)))
            self._v_lbl = tk.Label(self._v_row1, text="目标电压", font=self._fonts.ui_font(9, bold=True), width=8, anchor="w")
            self._v_lbl.pack(side="left")

            self._v_entry_var = tk.StringVar(self.root, "12.00")
            self._v_entry = tk.Entry(
                self._v_row1,
                textvariable=self._v_entry_var,
                width=8,
                justify="center",
                relief="flat",
                highlightthickness=1,
                font=self._fonts.mono_font(12, bold=True),
            )
            self._v_entry.pack(side="left", ipady=self._px(3), padx=(0, self._px(4)))
            self._v_entry.bind("<Return>", lambda _e: self._on_apply_voltage())
            self._v_unit = tk.Label(self._v_row1, text="V", font=self._fonts.tech_font(10, bold=True))
            self._v_unit.pack(side="left", padx=(0, self._px(8)))

            self._v_step_btns: list[ModernButton] = []
            for label, delta in (("−1", -1.0), ("−0.1", -0.1), ("+0.1", 0.1), ("+1", 1.0)):
                b = ModernButton(
                    self._v_row1, label, lambda d=delta: self._nudge_voltage(d),
                    self._fonts, self._dpi, width=48, height=30, font_size=8
                )
                b.pack(side="left", padx=self._px(2))
                self._v_step_btns.append(b)

            self._v_apply_btn = ModernButton(
                self._v_row1, "✓ 应用电压", self._on_apply_voltage,
                self._fonts, self._dpi, variant="accent", width=96, height=30, font_size=9
            )
            self._v_apply_btn.pack(side="left", padx=(self._px(8), 0))

            self._v_row2 = tk.Frame(self._set_panel)
            self._v_row2.pack(fill="x", pady=(0, self._px(12)))
            self._v_pre_lbl = tk.Label(self._v_row2, text="快捷预设", font=self._fonts.ui_font(8), width=9, anchor="w")
            self._v_pre_lbl.pack(side="left")
            self._v_preset_btns: list[tuple[float, ModernButton]] = []
            for pv in VOLTAGE_PRESETS:
                b = ModernButton(
                    self._v_row2, f"{pv:g} V", lambda v=pv: self._pick_voltage_preset(v),
                    self._fonts, self._dpi, width=54, height=26, radius=6, font_size=8, bold=False
                )
                b.pack(side="left", padx=self._px(2))
                self._v_preset_btns.append((pv, b))

            # Current Row
            self._i_row1 = tk.Frame(self._set_panel)
            self._i_row1.pack(fill="x", pady=(0, self._px(6)))
            self._i_lbl = tk.Label(self._i_row1, text="限流阈值", font=self._fonts.ui_font(9, bold=True), width=8, anchor="w")
            self._i_lbl.pack(side="left")

            self._i_entry_var = tk.StringVar(self.root, "0.500")
            self._i_entry = tk.Entry(
                self._i_row1,
                textvariable=self._i_entry_var,
                width=8,
                justify="center",
                relief="flat",
                highlightthickness=1,
                font=self._fonts.mono_font(12, bold=True),
            )
            self._i_entry.pack(side="left", ipady=self._px(3), padx=(0, self._px(4)))
            self._i_entry.bind("<Return>", lambda _e: self._on_apply_current())
            self._i_unit = tk.Label(self._i_row1, text="A", font=self._fonts.tech_font(10, bold=True))
            self._i_unit.pack(side="left", padx=(0, self._px(8)))

            self._i_step_btns: list[ModernButton] = []
            for label, delta in (("−0.1", -0.1), ("−0.01", -0.01), ("+0.01", 0.01), ("+0.1", 0.1)):
                b = ModernButton(
                    self._i_row1, label, lambda d=delta: self._nudge_current(d),
                    self._fonts, self._dpi, width=48, height=30, font_size=8
                )
                b.pack(side="left", padx=self._px(2))
                self._i_step_btns.append(b)

            self._i_apply_btn = ModernButton(
                self._i_row1, "✓ 应用限流", self._on_apply_current,
                self._fonts, self._dpi, variant="neutral", width=96, height=30, font_size=9
            )
            self._i_apply_btn.pack(side="left", padx=(self._px(8), 0))

            self._i_row2 = tk.Frame(self._set_panel)
            self._i_row2.pack(fill="x")
            self._i_pre_lbl = tk.Label(self._i_row2, text="限流预设", font=self._fonts.ui_font(8), width=9, anchor="w")
            self._i_pre_lbl.pack(side="left")
            self._i_preset_btns: list[tuple[float, ModernButton]] = []
            for pa in CURRENT_PRESETS:
                b = ModernButton(
                    self._i_row2, f"{pa:g} A", lambda a=pa: self._pick_current_preset(a),
                    self._fonts, self._dpi, width=54, height=26, radius=6, font_size=8, bold=False
                )
                b.pack(side="left", padx=self._px(2))
                self._i_preset_btns.append((pa, b))

            # Right: High-Contrast Safety Output Buttons
            self._act_panel = tk.Frame(self._ctrl)
            self._act_panel.grid(row=1, column=1, sticky="ns", padx=(self._px(6), self._px(14)), pady=(self._px(4), self._px(12)))

            self._out_on_btn = ModernButton(
                self._act_panel, "▶ 开启输出", self._on_output_on,
                self._fonts, self._dpi, variant="primary", width=152, height=40, font_size=10
            )
            self._out_on_btn.pack(pady=(0, self._px(8)))

            self._out_off_btn = ModernButton(
                self._act_panel, "■ 立即关断", self._on_output_off,
                self._fonts, self._dpi, variant="danger", width=152, height=40, font_size=10
            )
            self._out_off_btn.pack(pady=(0, self._px(8)))

            self._ocp_btn = ModernButton(
                self._act_panel, "OCP 过流保护：开", self._on_toggle_ocp,
                self._fonts, self._dpi, variant="ok_soft", width=152, height=30, font_size=8
            )
            self._ocp_btn.pack()

            # 5. Compact Timestamped Log Strip
            self._log_box = tk.Frame(self._body, highlightthickness=1, bd=0)
            self._log_box.grid(row=5, column=0, columnspan=2, sticky="nsew")
            self._body.rowconfigure(5, weight=1)
            self._log_text = tk.Text(
                self._log_box,
                bd=0,
                highlightthickness=0,
                wrap="none",
                height=4,
                font=self._fonts.mono_font(8),
                state="disabled",
            )
            self._log_text.pack(fill="both", expand=True, padx=self._px(10), pady=self._px(6))

            self._set_controls_enabled(False)
            self._append_log("界面就绪（零阻塞后台线程模式）")

        def _build_hero_card(
            self,
            *,
            col: int,
            badge: str,
            title: str,
            unit: str,
            accent_key: str,
            fill_key: str,
            well_label: str,
            min_span: float,
            padx: tuple[int, int],
        ) -> dict:
            card = tk.Frame(self._body, highlightthickness=1, bd=0)
            card.grid(row=2, column=col, sticky="nsew", padx=padx)

            top_bar = tk.Frame(card, height=self._px(3))
            top_bar.pack(fill="x")

            inner = tk.Frame(card)
            inner.pack(fill="both", expand=True, padx=self._px(14), pady=self._px(10))

            hdr = tk.Frame(inner)
            hdr.pack(fill="x")
            b_lbl = tk.Label(hdr, text=f" {badge} ", font=self._fonts.mono_font(8, bold=True), padx=self._px(4), pady=self._px(1))
            b_lbl.pack(side="left")
            t_lbl = tk.Label(hdr, text=f"  {title}", font=self._fonts.ui_font(10, bold=True))
            t_lbl.pack(side="left")

            val_row = tk.Frame(inner)
            val_row.pack(fill="x", pady=(self._px(6), self._px(4)))
            num_var = tk.StringVar(self.root, "--.---")
            num_lbl = tk.Label(val_row, textvariable=num_var, font=self._fonts.mono_font(34, bold=True), anchor="w")
            num_lbl.pack(side="left")
            unit_lbl = tk.Label(val_row, text=f" {unit}", font=self._fonts.tech_font(18, bold=True), anchor="sw")
            unit_lbl.pack(side="left", pady=(self._px(12), 0))

            chart = SparklineChart(inner, self._fonts, self._dpi, accent_key, fill_key, unit, min_span)
            chart.pack(fill="x", pady=(self._px(2), self._px(8)))

            well = tk.Frame(inner, highlightthickness=1, bd=0)
            well.pack(fill="x")
            wl1 = tk.Label(well, text=well_label, font=self._fonts.ui_font(8))
            wl1.pack(side="left", padx=self._px(10), pady=self._px(6))
            set_var = tk.StringVar(self.root, f"— {unit}")
            wl2 = tk.Label(well, textvariable=set_var, font=self._fonts.mono_font(10, bold=True))
            wl2.pack(side="right", padx=self._px(10), pady=self._px(6))

            return {
                "card": card,
                "top_bar": top_bar,
                "inner": inner,
                "hdr": hdr,
                "badge": b_lbl,
                "title": t_lbl,
                "val_row": val_row,
                "num_var": num_var,
                "num_lbl": num_lbl,
                "unit_lbl": unit_lbl,
                "chart": chart,
                "well": well,
                "wl1": wl1,
                "wl2": wl2,
                "set_var": set_var,
                "accent_key": accent_key,
                "soft_key": accent_key.replace("_fg", "_soft"),
            }

        # ---------------- 主题应用 ----------------
        def _apply_theme(self) -> None:
            t = self._theme
            bg = t["bg"]
            surf = t["surface"]
            well = t["well"]
            bdr = t["border"]

            self.root.configure(bg=bg)
            apply_windows_titlebar_theme(self.root, t)
            self._body.configure(bg=bg)
            self._hdr.configure(bg=bg)
            self._brand.configure(bg=bg)
            self._hdr_right.configure(bg=bg)

            self._brand_title.configure(bg=bg, fg=t["text"])
            self._brand_badge.configure(bg=t["accent_soft"], fg=t["accent"])
            self._baud_lbl.configure(bg=bg, fg=t["text_muted"])

            self._port_sel.set_theme(t, bg)
            self._refresh_btn.set_theme(t, bg)
            self._conn_btn.set_theme(t, bg)
            self._theme_btn.set_text("☀ 浅色" if t["is_dark"] else "☾ 深色")
            self._theme_btn.set_theme(t, bg)

            self._status_bar.configure(bg=surf, highlightbackground=bdr)
            self._status_dot.configure(bg=surf)
            self._status_lbl.configure(bg=surf, fg=t["text_secondary"])

            for card_d in (self._v_card, self._i_card):
                acc = t[card_d["accent_key"]]
                soft = t[card_d["soft_key"]]
                card_d["card"].configure(bg=surf, highlightbackground=bdr)
                card_d["top_bar"].configure(bg=acc)
                card_d["inner"].configure(bg=surf)
                card_d["hdr"].configure(bg=surf)
                card_d["badge"].configure(bg=soft, fg=acc)
                card_d["title"].configure(bg=surf, fg=t["text"])
                card_d["val_row"].configure(bg=surf)
                card_d["num_lbl"].configure(bg=surf, fg=acc)
                card_d["unit_lbl"].configure(bg=surf, fg=t["text_muted"])
                card_d["chart"].set_theme(t)
                card_d["well"].configure(bg=well, highlightbackground=bdr)
                card_d["wl1"].configure(bg=well, fg=t["text_secondary"])
                card_d["wl2"].configure(bg=well, fg=t["text"])

            self._bridge.configure(bg=surf, highlightbackground=bdr)
            for cell, l1, l2 in self._bridge_items:
                cell.configure(bg=surf)
                l1.configure(bg=surf, fg=t["text_muted"])
                l2.configure(bg=surf, fg=t["text"])

            self._ctrl.configure(bg=surf, highlightbackground=bdr)
            self._ctrl_top.configure(bg=surf)
            self._ctrl_title.configure(bg=surf, fg=t["text"])
            self._ctrl_sub.configure(bg=surf, fg=t["text_muted"])
            self._set_panel.configure(bg=surf)
            self._act_panel.configure(bg=surf)
            for row in (self._v_row1, self._v_row2, self._i_row1, self._i_row2):
                row.configure(bg=surf)
            self._v_lbl.configure(bg=surf, fg=t["text"])
            self._i_lbl.configure(bg=surf, fg=t["text"])
            self._v_unit.configure(bg=surf, fg=t["text_secondary"])
            self._i_unit.configure(bg=surf, fg=t["text_secondary"])
            self._v_pre_lbl.configure(bg=surf, fg=t["text_muted"])
            self._i_pre_lbl.configure(bg=surf, fg=t["text_muted"])

            for ent in (self._v_entry, self._i_entry):
                ent.configure(
                    bg=well,
                    fg=t["text"],
                    insertbackground=t["text"],
                    highlightbackground=bdr,
                    highlightcolor=t["accent"],
                )

            for b in self._v_step_btns + self._i_step_btns:
                b.set_theme(t, surf)
            self._v_apply_btn.set_theme(t, surf)
            self._i_apply_btn.set_theme(t, surf)
            for _, b in self._v_preset_btns + self._i_preset_btns:
                b.set_theme(t, surf)
            self._out_on_btn.set_theme(t, surf)
            self._out_off_btn.set_theme(t, surf)
            self._ocp_btn.set_theme(t, surf)

            self._log_box.configure(bg=well, highlightbackground=bdr)
            self._log_text.configure(bg=well, fg=t["text_secondary"], insertbackground=t["text"])
            self._update_status_pills()

        def _update_status_pills(self) -> None:
            t = self._theme
            if not self._connected:
                self._status_dot.configure(fg=t["warn"] if self._connecting else t["text_muted"])
                self._mode_pill.configure(
                    text="  ◌ 连接中…  " if self._connecting else "  ◌ 离线  ",
                    bg=t["warn_soft"] if self._connecting else t["well"],
                    fg=t["warn"] if self._connecting else t["text_muted"],
                )
                return

            self._status_dot.configure(fg=t["ok"])
            if self._output_on:
                is_cc = (
                    self._last_vset is not None
                    and self._last_vout is not None
                    and self._last_iset is not None
                    and self._last_iout is not None
                    and self._last_vset > 0.2
                    and self._last_vout < self._last_vset - 0.15
                    and self._last_iset > 0.005
                    and self._last_iout >= self._last_iset * 0.90
                )
                if is_cc:
                    self._mode_pill.configure(text="  ▲ 恒流限流 CC  ", bg=t["warn_soft"], fg=t["warn"])
                else:
                    self._mode_pill.configure(text="  ● 输出开启 · CV  ", bg=t["ok_soft"], fg=t["ok"])
            else:
                self._mode_pill.configure(text="  ■ 输出已关断  ", bg=t["danger_soft"], fg=t["danger"])

        def _set_controls_enabled(self, enabled: bool) -> None:
            self._v_apply_btn.set_enabled(enabled)
            self._i_apply_btn.set_enabled(enabled)
            self._out_on_btn.set_enabled(enabled)
            self._out_off_btn.set_enabled(enabled)
            self._ocp_btn.set_enabled(enabled)

        def _append_log(self, msg: str) -> None:
            line = f"[{time.strftime('%H:%M:%S')}] {msg}\n"
            self._log_text.configure(state="normal")
            self._log_text.insert("end", line)
            lines = int(self._log_text.index("end-1c").split(".")[0])
            if lines > 80:
                self._log_text.delete("1.0", "20.0")
            self._log_text.see("end")
            self._log_text.configure(state="disabled")

        # ---------------- 交互回调（全部只投递给后台线程，绝不阻塞 UI） ----------------
        def _on_toggle_theme(self) -> None:
            self._theme = LIGHT_THEME if self._theme["is_dark"] else DARK_THEME
            self._apply_theme()

        def _on_refresh_ports(self) -> None:
            self._worker.post("scan_ports")

        def _on_toggle_connect(self) -> None:
            if self._connected:
                self._worker.post("disconnect")
            elif not self._connecting:
                label = self._port_sel.get()
                device = self._port_map.get(label)
                self._worker.post("connect", device)

        def _nudge_voltage(self, delta: float) -> None:
            try:
                v = float(self._v_entry_var.get())
            except ValueError:
                v = 0.0
            v = max(0.0, min(MAX_VOLTAGE, round(v + delta, 2)))
            self._v_entry_var.set(f"{v:.2f}")
            self._highlight_presets()

        def _nudge_current(self, delta: float) -> None:
            try:
                a = float(self._i_entry_var.get())
            except ValueError:
                a = 0.0
            a = max(0.0, min(MAX_CURRENT, round(a + delta, 3)))
            self._i_entry_var.set(f"{a:.3f}")
            self._highlight_presets()

        def _pick_voltage_preset(self, volts: float) -> None:
            # 防误触发铁律：仅修改待设值，不直接发命令！
            self._v_entry_var.set(f"{volts:.2f}")
            self._highlight_presets()

        def _pick_current_preset(self, amps: float) -> None:
            self._i_entry_var.set(f"{amps:.3f}")
            self._highlight_presets()

        def _highlight_presets(self) -> None:
            try:
                cur_v = float(self._v_entry_var.get())
            except ValueError:
                cur_v = -1.0
            for pv, btn in self._v_preset_btns:
                btn.set_variant("chip_active" if abs(cur_v - pv) < 1e-3 else "neutral")
            try:
                cur_a = float(self._i_entry_var.get())
            except ValueError:
                cur_a = -1.0
            for pa, btn in self._i_preset_btns:
                btn.set_variant("chip_active" if abs(cur_a - pa) < 1e-4 else "neutral")

        def _on_apply_voltage(self) -> None:
            if not self._connected:
                return
            try:
                volts = max(0.0, min(MAX_VOLTAGE, float(self._v_entry_var.get())))
            except ValueError:
                self._append_log("电压输入格式错误")
                return
            self._v_entry_var.set(f"{volts:.2f}")
            self._highlight_presets()
            self._worker.post("apply_voltage", volts)

        def _on_apply_current(self) -> None:
            if not self._connected:
                return
            try:
                amps = max(0.0, min(MAX_CURRENT, float(self._i_entry_var.get())))
            except ValueError:
                self._append_log("限流输入格式错误")
                return
            self._i_entry_var.set(f"{amps:.3f}")
            self._highlight_presets()
            self._worker.post("apply_current", amps)

        def _on_output_on(self) -> None:
            if self._connected:
                self._worker.post("output", True)

        def _on_output_off(self) -> None:
            if self._connected:
                self._worker.post("output", False)

        def _on_toggle_ocp(self) -> None:
            if self._connected:
                self._worker.post("ocp", not self._ocp_on)

        # ---------------- 后台事件消费 ----------------
        def _drain_events(self) -> None:
            try:
                while True:
                    kind, payload = self._events.get_nowait()
                    self._handle_event(kind, payload)
            except Empty:
                pass
            self.root.after(40, self._drain_events)

        def _handle_event(self, kind: str, payload) -> None:
            if kind == "log":
                self._append_log(str(payload))
            elif kind == "ports":
                self._port_map.clear()
                labels: list[str] = []
                preferred_label = None
                for item in payload:
                    label = f"{item['device']} · {item['description']}"
                    self._port_map[label] = item["device"]
                    labels.append(label)
                    if self._port_hint and item["device"].upper() == self._port_hint.upper():
                        preferred_label = label
                    elif preferred_label is None and item["is_korad"]:
                        preferred_label = label
                if self._connected_port:
                    for lbl, dev in self._port_map.items():
                        if dev == self._connected_port:
                            preferred_label = lbl
                            break
                self._port_sel.set_values(labels, selected=preferred_label)
            elif kind == "connecting":
                self._connecting = True
                self._status_var.set(f"正在连接 {payload}…")
                self._conn_btn.set_enabled(False)
                self._update_status_pills()
            elif kind == "connected":
                self._connecting = False
                self._connected = True
                self._connected_port = payload["port"]
                self._identity = payload["identity"]
                for lbl, dev in self._port_map.items():
                    if dev == self._connected_port:
                        self._port_sel.set(lbl)
                        break
                self._port_sel.set_enabled(False)
                self._conn_btn.set_enabled(True)
                self._conn_btn.set_text("断开")
                self._conn_btn.set_variant("danger")
                self._brand_badge.configure(text=f" {self._connected_port} · ONLINE ")
                self._status_var.set(f"{self._connected_port} · {self._identity}")
                self._set_controls_enabled(True)
                self._append_log(f"已连接 {self._connected_port}：{self._identity}")
                self._update_status_pills()
            elif kind == "connect_failed":
                self._connecting = False
                self._connected = False
                self._port_sel.set_enabled(True)
                self._conn_btn.set_enabled(True)
                self._conn_btn.set_text("连接")
                self._conn_btn.set_variant("accent")
                self._status_var.set(str(payload))
                self._append_log(str(payload))
                self._update_status_pills()
            elif kind == "disconnected":
                self._connecting = False
                self._connected = False
                self._connected_port = ""
                self._output_on = False
                self._last_vout = None
                self._last_iout = None
                self._port_sel.set_enabled(True)
                self._conn_btn.set_enabled(True)
                self._conn_btn.set_text("连接")
                self._conn_btn.set_variant("accent")
                self._brand_badge.configure(text=" 0–60 V · 3 A ")
                self._status_var.set(str(payload))
                self._v_card["num_var"].set("--.---")
                self._i_card["num_var"].set("--.---")
                self._v_card["chart"].clear()
                self._i_card["chart"].clear()
                self._power_var.set("— W")
                self._res_var.set("— Ω")
                self._set_controls_enabled(False)
                self._append_log(str(payload))
                self._update_status_pills()
            elif kind == "setpoints":
                vset = payload.get("vset")
                iset = payload.get("iset")
                if vset is not None:
                    self._last_vset = vset
                    self._v_card["set_var"].set(f"{vset:.2f} V")
                    self._v_entry_var.set(f"{vset:.2f}")
                if iset is not None:
                    self._last_iset = iset
                    self._i_card["set_var"].set(f"{iset:.3f} A")
                    self._i_entry_var.set(f"{iset:.3f}")
                self._highlight_presets()
                self._output_on = bool(payload.get("output_on", self._output_on))
                self._update_live_numbers(payload.get("vout"), payload.get("iout"))
            elif kind == "reading":
                self._output_on = bool(payload.get("output_on", self._output_on))
                self._update_live_numbers(payload.get("vout"), payload.get("iout"))
            elif kind == "output_state":
                self._output_on = bool(payload)
                self._update_status_pills()
            elif kind == "ocp_state":
                self._ocp_on = bool(payload)
                self._ocp_btn.set_text("OCP 过流保护：开" if self._ocp_on else "OCP 过流保护：关")
                self._ocp_btn.set_variant("ok_soft" if self._ocp_on else "warn_soft")
                self._ocp_state_var.set("OCP 已开" if self._ocp_on else "OCP 已关")

        def _update_live_numbers(self, vout: Optional[float], iout: Optional[float]) -> None:
            if vout is not None:
                self._last_vout = vout
                self._v_card["num_var"].set(f"{vout:6.2f}".strip())
                self._v_card["chart"].push(vout, target=self._last_vset if self._output_on else None)
            if iout is not None:
                self._last_iout = iout
                self._i_card["num_var"].set(f"{iout:6.3f}".strip())
                self._i_card["chart"].push(iout, target=self._last_iset if self._output_on else None)
            if self._last_vout is not None and self._last_iout is not None:
                p = self._last_vout * self._last_iout
                self._power_var.set(f"{p:.3f} W")
                if self._last_iout >= 0.002 and self._last_vout >= 0.02:
                    r = self._last_vout / self._last_iout
                    self._res_var.set(f"{r:.1f} Ω" if r < 10000.0 else ">10 kΩ")
                else:
                    self._res_var.set("开路 / 空载")
            self._update_status_pills()

        def _on_close(self) -> None:
            self._worker.stop()
            self.root.destroy()

    root = tk.Tk()
    PowerApp(root, port_hint, theme_name)
    root.mainloop()


# ---------------------------------------------------------------------------
# 命令行入口（兼容全部旧版 CLI 参数）
# ---------------------------------------------------------------------------

def main() -> int:
    args = sys.argv[1:]

    def value_of(flag: str) -> Optional[str]:
        if flag in args:
            idx = args.index(flag)
            if idx + 1 < len(args):
                return args[idx + 1]
        return None

    port = value_of("--port")
    theme = (value_of("--theme") or "dark").lower()

    actions = ("--idn", "--set-voltage", "--set-current", "--output", "--ocp")
    if any(flag in args for flag in actions):
        found_port, device = find_power_supply(port)
        if device is None:
            print("未找到 KORAD 电源（可用端口：%s）" % ", ".join(list_ports()))
            return 1
        print("已连接 %s：%s" % (found_port, device.identity))
        volts = value_of("--set-voltage")
        amps = value_of("--set-current")
        output = value_of("--output")
        ocp = value_of("--ocp")
        if volts is not None:
            value = max(0.0, min(MAX_VOLTAGE, float(volts)))
            device.set_voltage(value)
            time.sleep(0.1)
            print("VSET1:%.2f -> 回读 %s" % (value, device.read_vset()))
        if amps is not None:
            value = max(0.0, min(MAX_CURRENT, float(amps)))
            device.set_current(value)
            time.sleep(0.1)
            print("ISET1:%.3f -> 回读 %s" % (value, device.read_iset()))
        if ocp is not None:
            device.ocp(ocp.lower() in ("on", "1", "true"))
            print("OCP %s" % ocp)
        if output is not None:
            device.output(output.lower() in ("on", "1", "true"))
            print("OUT %s" % output)
        time.sleep(0.4)
        print("实际输出：%s V / %s A" % (device.read_voltage(), device.read_current()))
        device.close()
        return 0

    try:
        run_gui(port, theme)
    except Exception:
        detail = traceback.format_exc()
        try:
            with open(
                os.path.join(os.path.expanduser("~"), "KA6003P_crash.log"),
                "a",
                encoding="utf-8",
            ) as handle:
                handle.write(detail + "\n")
        except Exception:
            pass
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main())
