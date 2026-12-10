#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
KORAD KA6003P 可编程电源控制面板（带回读，双击即开）

功能
----
* 串口：自动识别 KORAD 设备（逐个端口发 *IDN? 匹配），也可手动选端口。
* 回读：*IDN? / VSET1? / ISET1? / VOUT1? / IOUT1? 都可用，界面上的
  “实际输出”是电源回读值，不再是“只代表发送过”。
* 控制：设定电压（0~60 V）、设定限流（0~3 A）、输出开/关、OCP 开/关。
* 轮询：连接后每 300 ms 读一次 VOUT1?/IOUT1?，界面实时刷新。
* 日志：所有收发都带时间戳。

命令行（不开界面）
------------------
    python KA6003P_Control.py --idn
    python KA6003P_Control.py --set-voltage 5 --set-current 0.2
    python KA6003P_Control.py --output on
    python KA6003P_Control.py --output off
    python KA6003P_Control.py --ocp on
    python KA6003P_Control.py --port COM6 --set-voltage 12.5 --output on

协议（KORAD KA 系列，9600 8N1，命令以 \\n 结尾）
-------------------------------------------------
    VSET1:<0~60>     设定电压
    ISET1:<0~3>      设定限流
    OUT0 / OUT1      输出关/开
    OCP0 / OCP1      OCP 关/开
    VSET1? ISET1? VOUT1? IOUT1? *IDN?   查询
"""

import ctypes
import os
import sys
import time
import traceback
import winreg
from ctypes import wintypes

BAUDRATE = 9600
MAX_VOLTAGE = 60.0
MAX_CURRENT = 3.0

# --------------------------------------------------------------------------
# 配色
# --------------------------------------------------------------------------
BG = "#0d1117"
CARD = "#161b22"
EDGE = "#232a33"
TEXT = "#e6edf3"
MUTED = "#8b949e"
DIM = "#5b6675"
ACCENT = "#38bdf8"
AMBER = "#f59e0b"
OK = "#3fb950"
ERR = "#f85149"
BTN = "#1f2630"
BTN_HOVER = "#2b3542"
FONT = "Microsoft YaHei UI"
MONO = "Consolas"


# --------------------------------------------------------------------------
# win32 串口（不依赖 pyserial）
# --------------------------------------------------------------------------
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
    _fields_ = [("ReadIntervalTimeout", wintypes.DWORD),
                ("ReadTotalTimeoutMultiplier", wintypes.DWORD),
                ("ReadTotalTimeoutConstant", wintypes.DWORD),
                ("WriteTotalTimeoutMultiplier", wintypes.DWORD),
                ("WriteTotalTimeoutConstant", wintypes.DWORD)]


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateFileW.restype = wintypes.HANDLE
kernel32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD,
                                 wintypes.DWORD, ctypes.c_void_p,
                                 wintypes.DWORD, wintypes.DWORD,
                                 wintypes.HANDLE]
kernel32.BuildCommDCBW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(DCB)]
kernel32.SetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
kernel32.SetCommTimeouts.argtypes = [wintypes.HANDLE,
                                     ctypes.POINTER(COMMTIMEOUTS)]
kernel32.SetupComm.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
kernel32.PurgeComm.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.ReadFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
                              ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
kernel32.WriteFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
                               ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]


class Win32Serial(object):
    def __init__(self, port, baud=BAUDRATE):
        self.port = port
        self.baud = baud
        self.handle = None
        self.error = ""

    def open(self):
        path = "\\\\.\\%s" % self.port
        handle = kernel32.CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0,
                                      None, OPEN_EXISTING, 0, None)
        if handle in (None, wintypes.HANDLE(-1).value):
            self.error = "打不开 %s（被占用或不存在）" % self.port
            return False
        self.handle = handle
        dcb = DCB()
        if not kernel32.BuildCommDCBW("baud=%d parity=N data=8 stop=1" % self.baud,
                                      ctypes.byref(dcb)):
            self.error = "BuildCommDCB 失败"
            self.close()
            return False
        if not kernel32.SetCommState(handle, ctypes.byref(dcb)):
            self.error = "SetCommState 失败"
            self.close()
            return False
        kernel32.SetCommTimeouts(handle, ctypes.byref(
            COMMTIMEOUTS(MAXDWORD, 0, 60, 0, 500)))
        kernel32.SetupComm(handle, 4096, 4096)
        kernel32.PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR)
        return True

    def read(self, size=256):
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
        return buf.raw[:got.value]

    def write(self, data):
        if self.handle is None:
            return 0
        done = wintypes.DWORD(0)
        if not kernel32.WriteFile(self.handle, data, len(data),
                                  ctypes.byref(done), None):
            return 0
        return done.value

    def close(self):
        if self.handle is not None:
            kernel32.CloseHandle(self.handle)
            self.handle = None


def list_ports():
    ports = []
    try:
        key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                             r"HARDWARE\DEVICEMAP\SERIALCOMM")
    except OSError:
        return ports
    try:
        index = 0
        while True:
            try:
                _, value, _ = winreg.EnumValue(key, index)
            except OSError:
                break
            ports.append(str(value))
            index += 1
    finally:
        winreg.CloseKey(key)

    def sort_key(name):
        digits = "".join(ch for ch in name if ch.isdigit())
        return (int(digits) if digits else 0, name)

    return sorted(set(ports), key=sort_key)


# --------------------------------------------------------------------------
# KA6003P 驱动
# --------------------------------------------------------------------------
class KA6003P(object):
    """极简 KORAD 驱动：写命令 + 读回 ASCII 行。"""

    def __init__(self, port):
        self.serial = Win32Serial(port, BAUDRATE)
        self.port = port
        self.identity = ""

    def open(self):
        if not self.serial.open():
            return False
        reply = self.query("*IDN?", timeout=0.8)
        upper = reply.upper()
        if "KORAD" not in upper and "KA6003" not in upper:
            self.serial.close()
            self.serial.error = "%s 不是 KORAD 电源（回包：%s）" % (
                self.port, reply or "无")
            return False
        self.identity = reply
        return True

    def close(self):
        self.serial.close()

    def write(self, command):
        return self.serial.write((command + "\n").encode("ascii"))

    def query(self, command, timeout=0.6):
        self.serial.write((command + "\n").encode("ascii"))
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.serial.read(128)
            if chunk:
                data += chunk
                if data.endswith(b"\n"):
                    break
            else:
                time.sleep(0.02)
        return data.decode("ascii", "replace").strip()

    # ---- 便捷封装 ----
    def set_voltage(self, volts):
        self.write("VSET1:%.2f" % volts)

    def set_current(self, amps):
        self.write("ISET1:%.3f" % amps)

    def output(self, on):
        self.write("OUT1" if on else "OUT0")

    def ocp(self, on):
        self.write("OCP1" if on else "OCP0")

    def apply_voltage(self, volts):
        """设定电压并保证实际输出跟着变（该固件需要关-开输出才加载新值）。"""
        self.output(False)
        time.sleep(0.12)
        self.set_voltage(volts)
        time.sleep(0.12)
        self.output(True)

    def read_voltage(self):
        return self._to_float(self.query("VOUT1?"))

    def read_current(self):
        return self._to_float(self.query("IOUT1?"))

    def read_vset(self):
        return self._to_float(self.query("VSET1?"))

    def read_iset(self):
        return self._to_float(self.query("ISET1?"))

    @staticmethod
    def _to_float(text):
        try:
            return float(text)
        except (TypeError, ValueError):
            return None


def find_power_supply(preferred=None):
    """返回 (port, KA6003P)；先试给定端口，再逐个探测 *IDN?。"""
    candidates = []
    if preferred:
        candidates.append(preferred)
    for port in list_ports():
        if port not in candidates:
            candidates.append(port)

    for port in candidates:
        device = KA6003P(port)
        if device.open():
            return port, device
        device.close()
    return None, None


# --------------------------------------------------------------------------
# 窗口定位
# --------------------------------------------------------------------------
class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SystemParametersInfoW.argtypes = [wintypes.UINT, wintypes.UINT,
                                         ctypes.c_void_p, wintypes.UINT]
SPI_GETWORKAREA = 0x0030


def work_area():
    area = RECT()
    if user32.SystemParametersInfoW(SPI_GETWORKAREA, 0, ctypes.byref(area), 0):
        return area.left, area.top, area.right, area.bottom
    return 0, 0, 1920, 1080


# --------------------------------------------------------------------------
# 界面
# --------------------------------------------------------------------------
def apply_theme(root):
    import tkinter as tk
    from tkinter import ttk

    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except Exception:
        pass
    style.configure(".", background=BG, foreground=TEXT, fieldbackground=CARD,
                    bordercolor=EDGE, lightcolor=CARD, darkcolor=CARD,
                    troughcolor=CARD, focuscolor=ACCENT)
    style.configure("TCombobox", background=CARD, foreground=TEXT,
                    arrowcolor=TEXT, padding=4)
    style.map("TCombobox",
              fieldbackground=[("readonly", CARD), ("disabled", BG)],
              foreground=[("readonly", TEXT), ("disabled", DIM)])
    root.option_add("*TCombobox*Listbox.background", CARD)
    root.option_add("*TCombobox*Listbox.foreground", TEXT)
    root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
    root.option_add("*TCombobox*Listbox.selectForeground", BG)
    root.option_add("*TCombobox*Listbox.font", (FONT, 10))


def flat_button(parent, text, command=None, width=None, accent=False,
                danger=False):
    import tkinter as tk
    if accent:
        bg, fg, hover = ACCENT, BG, "#7dd3fc"
    elif danger:
        bg, fg, hover = ERR, "#ffffff", "#ef4444"
    else:
        bg, fg, hover = BTN, TEXT, BTN_HOVER
    button = tk.Button(parent, text=text, command=command, bg=bg, fg=fg,
                       activebackground=hover, activeforeground=fg,
                       relief="flat", bd=0, highlightthickness=0,
                       padx=12, pady=5, cursor="hand2", font=(FONT, 9),
                       disabledforeground=DIM)
    if width:
        button.configure(width=width)
    return button


class PowerApp(object):
    POLL_MS = 300

    def __init__(self, root, port_hint=None):
        import tkinter as tk

        self.root = root
        self.device = None
        self.port_hint = port_hint
        self.output_on = False
        self.ocp_on = True
        self.last_command = "-"

        root.title("KA6003P 可编程电源控制面板")
        root.configure(bg=BG)
        root.geometry("880x600")
        root.minsize(820, 560)
        apply_theme(root)

        self._build_header()
        self._build_readout()
        self._build_controls()
        self._build_log()

        self.log("面板就绪：KORAD KA 系列，9600 8N1，支持回读")
        self.refresh_ports()
        root.after(10, self.center)
        root.after(self.POLL_MS, self.poll)
        root.after(600, self.auto_connect)
        root.protocol("WM_DELETE_WINDOW", self.on_close)

    # ---------------- 布局 ----------------
    def center(self):
        try:
            self.root.update_idletasks()
            left, top, right, bottom = work_area()
            width = self.root.winfo_width()
            height = self.root.winfo_height()
            x = left + max((right - left - width) // 2, 0)
            y = top + max((bottom - top - height) // 2, 0)
            self.root.geometry("+%d+%d" % (x, y))
        except Exception:
            pass

    def _build_header(self):
        import tkinter as tk
        from tkinter import ttk

        bar = tk.Frame(self.root, bg=BG)
        bar.pack(fill="x", padx=16, pady=(14, 6))

        tk.Label(bar, text="KA6003P", bg=BG, fg=TEXT,
                 font=(FONT, 13, "bold")).pack(side="left")
        tk.Label(bar, text="可编程电源 · 0~60 V / 0~3 A", bg=BG, fg=DIM,
                 font=(FONT, 8)).pack(side="left", padx=(8, 18))

        self.dot = tk.Label(bar, text="●", bg=BG, fg=DIM, font=(FONT, 10))
        self.dot.pack(side="left")
        self.status_var = tk.StringVar(value="未连接")
        tk.Label(bar, textvariable=self.status_var, bg=BG, fg=MUTED,
                 font=(FONT, 9)).pack(side="left", padx=(2, 12))

        tk.Label(bar, text="端口", bg=BG, fg=MUTED,
                 font=(FONT, 9)).pack(side="left")
        self.port_var = tk.StringVar(value="")
        self.port_box = ttk.Combobox(bar, textvariable=self.port_var, width=10,
                                     font=(FONT, 9), state="readonly")
        self.port_box.pack(side="left", padx=(6, 4))
        self.refresh_btn = flat_button(bar, "刷新", self.refresh_ports)
        self.refresh_btn.pack(side="left")
        self.connect_btn = flat_button(bar, "连接", self.toggle_connect,
                                       width=6, accent=True)
        self.connect_btn.pack(side="left", padx=(10, 0))

        self.identity_var = tk.StringVar(value="")
        tk.Label(self.root, textvariable=self.identity_var, bg=BG, fg=DIM,
                 font=(MONO, 8), anchor="w").pack(fill="x", padx=18)

    def _build_readout(self):
        import tkinter as tk

        card = tk.Frame(self.root, bg=CARD, highlightbackground=EDGE,
                        highlightthickness=1)
        card.pack(fill="x", padx=16, pady=(8, 8))

        left = tk.Frame(card, bg=CARD)
        left.pack(side="left", fill="both", expand=True, padx=18, pady=12)
        tk.Label(left, text="实际输出（回读）", bg=CARD, fg=MUTED,
                 font=(FONT, 8)).pack(anchor="w")
        self.vout_var = tk.StringVar(value="--.--- V")
        tk.Label(left, textvariable=self.vout_var, bg=CARD, fg=ACCENT,
                 font=("Segoe UI Semibold", 34), anchor="w").pack(anchor="w")
        self.iout_var = tk.StringVar(value="--.--- A")
        tk.Label(left, textvariable=self.iout_var, bg=CARD, fg=AMBER,
                 font=("Segoe UI Semibold", 17), anchor="w").pack(anchor="w")

        right = tk.Frame(card, bg=CARD)
        right.pack(side="left", fill="y", padx=(0, 18), pady=12)
        self.set_v_var = tk.StringVar(value="设定 --.--- V")
        self.set_i_var = tk.StringVar(value="限流 --.--- A")
        tk.Label(right, textvariable=self.set_v_var, bg=CARD, fg=TEXT,
                 font=(MONO, 9), anchor="w").pack(anchor="w")
        tk.Label(right, textvariable=self.set_i_var, bg=CARD, fg=TEXT,
                 font=(MONO, 9), anchor="w").pack(anchor="w", pady=(4, 0))

    def _build_controls(self):
        import tkinter as tk

        card = tk.Frame(self.root, bg=CARD, highlightbackground=EDGE,
                        highlightthickness=1)
        card.pack(fill="x", padx=16, pady=(0, 8))

        row1 = tk.Frame(card, bg=CARD)
        row1.pack(fill="x", padx=16, pady=(14, 6))
        tk.Label(row1, text="设定电压", bg=CARD, fg=MUTED,
                 font=(FONT, 9), width=8, anchor="w").pack(side="left")
        self.v_entry_var = tk.StringVar(value="12.00")
        entry = tk.Entry(row1, textvariable=self.v_entry_var, width=7,
                         bg=BG, fg=TEXT, insertbackground=TEXT, relief="flat",
                         highlightthickness=1, highlightbackground=EDGE,
                         highlightcolor=ACCENT, font=(MONO, 12))
        entry.pack(side="left", ipady=3, padx=(0, 8))
        entry.bind("<Return>", lambda _e: self.apply_voltage())
        for text, delta in (("-1", -1.0), ("-0.1", -0.1),
                            ("+0.1", 0.1), ("+1", 1.0)):
            flat_button(row1, text,
                        lambda d=delta: self.nudge_voltage(d)).pack(
                            side="left", padx=2)
        flat_button(row1, "设定", self.apply_voltage, accent=True).pack(
            side="left", padx=(10, 0))
        for volts in (5, 12, 24, 60):
            flat_button(row1, "%d V" % volts,
                        lambda v=volts: self.quick_voltage(v)).pack(
                            side="left", padx=2)

        row2 = tk.Frame(card, bg=CARD)
        row2.pack(fill="x", padx=16, pady=(0, 14))
        tk.Label(row2, text="设定限流", bg=CARD, fg=MUTED,
                 font=(FONT, 9), width=8, anchor="w").pack(side="left")
        self.i_entry_var = tk.StringVar(value="0.500")
        entry2 = tk.Entry(row2, textvariable=self.i_entry_var, width=7,
                          bg=BG, fg=TEXT, insertbackground=TEXT, relief="flat",
                          highlightthickness=1, highlightbackground=EDGE,
                          highlightcolor=ACCENT, font=(MONO, 12))
        entry2.pack(side="left", ipady=3, padx=(0, 8))
        entry2.bind("<Return>", lambda _e: self.apply_current())
        flat_button(row2, "设定", self.apply_current).pack(side="left")
        for amps in (0.1, 0.5, 1.0):
            flat_button(row2, "%g A" % amps,
                        lambda a=amps: self.quick_current(a)).pack(
                            side="left", padx=2)

        self.out_btn = flat_button(row2, "输出 关", self.toggle_output,
                                   width=8, danger=True)
        self.out_btn.pack(side="right")
        self.ocp_btn = flat_button(row2, "OCP 开", self.toggle_ocp, width=8)
        self.ocp_btn.pack(side="right", padx=(0, 8))

    def _build_log(self):
        import tkinter as tk
        from tkinter import ttk

        frame = tk.Frame(self.root, bg=BG)
        frame.pack(fill="both", expand=True, padx=16, pady=(0, 14))
        tk.Label(frame, text="日志", bg=BG, fg=MUTED,
                 font=(FONT, 8)).pack(anchor="w")
        box = tk.Frame(frame, bg=CARD, highlightbackground=EDGE,
                       highlightthickness=1)
        box.pack(fill="both", expand=True, pady=(2, 0))
        self.log_text = tk.Text(box, bg=CARD, fg=TEXT, bd=0,
                                highlightthickness=0, wrap="none",
                                insertbackground=TEXT, font=(MONO, 9),
                                height=8)
        scroll = ttk.Scrollbar(box, orient="vertical",
                               command=self.log_text.yview)
        self.log_text.configure(yscrollcommand=scroll.set)
        self.log_text.pack(side="left", fill="both", expand=True, padx=(8, 0),
                           pady=8)
        scroll.pack(side="right", fill="y")
        self.log_text.configure(state="disabled")

    # ---------------- 日志 ----------------
    def log(self, message):
        line = "[%s] %s" % (time.strftime("%H:%M:%S"), message)
        self.log_text.configure(state="normal")
        self.log_text.insert("end", line + "\n")
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    # ---------------- 连接 ----------------
    def refresh_ports(self):
        ports = list_ports()
        self.port_box["values"] = ports
        if ports and not self.port_var.get():
            self.port_var.set(self.port_hint if self.port_hint in ports
                              else ports[0])
        self.log("可用串口：%s" % (", ".join(ports) if ports else "无"))

    def auto_connect(self):
        if self.device is not None:
            return
        self.log("正在自动识别 KORAD 电源…")
        port, device = find_power_supply(self.port_var.get() or self.port_hint)
        if device is None:
            self.log("未找到 KORAD 电源；请选择端口后点“连接”")
            self.status_var.set("未找到设备")
            self.dot.configure(fg=ERR)
            return
        self.device = device
        self.port_var.set(port)
        self.identity_var.set(device.identity)
        self.status_var.set("已连接 %s" % port)
        self.dot.configure(fg=OK)
        self.connect_btn.configure(text="断开", bg=ERR, fg="#ffffff",
                                   activebackground="#ef4444")
        self.port_box.configure(state="disabled")
        self.log("已连接 %s：%s" % (port, device.identity))
        self.refresh_setpoints()

    def toggle_connect(self):
        if self.device is not None:
            self.disconnect()
        else:
            self.auto_connect()

    def disconnect(self):
        if self.device is not None:
            self.device.close()
            self.device = None
        self.port_box.configure(state="readonly")
        self.connect_btn.configure(text="连接", bg=ACCENT, fg=BG,
                                   activebackground="#7dd3fc")
        self.status_var.set("未连接")
        self.dot.configure(fg=DIM)
        self.vout_var.set("--.--- V")
        self.iout_var.set("--.--- A")
        self.log("已断开")

    # ---------------- 命令 ----------------
    def require_device(self):
        if self.device is None:
            self.log("未连接，忽略命令")
            return False
        return True

    def clamp_voltage(self, value):
        return max(0.0, min(MAX_VOLTAGE, value))

    def clamp_current(self, value):
        return max(0.0, min(MAX_CURRENT, value))

    def apply_voltage(self):
        try:
            volts = self.clamp_voltage(float(self.v_entry_var.get()))
        except ValueError:
            self.log("电压输入非法")
            return
        self.v_entry_var.set("%.2f" % volts)
        if self.require_device():
            # KA6003P V5.9 实际固件的坑：输出开着时改 VSET1 不会更新实际电压，
            # 必须关一下输出再开才会把新设定值加载到功率级。
            relatch = self.output_on
            if relatch:
                self.device.output(False)
                time.sleep(0.12)
            self.device.set_voltage(volts)
            self.last_command = "VSET1:%.2f" % volts
            self.log("→ VSET1:%.2f" % volts)
            time.sleep(0.12)
            if relatch:
                self.device.output(True)
                self.log("   （已关-开输出，让新电压生效）")
            self.refresh_setpoints()

    def apply_current(self):
        try:
            amps = self.clamp_current(float(self.i_entry_var.get()))
        except ValueError:
            self.log("限流输入非法")
            return
        self.i_entry_var.set("%.3f" % amps)
        if self.require_device():
            self.device.set_current(amps)
            self.last_command = "ISET1:%.3f" % amps
            self.log("→ ISET1:%.3f" % amps)
            time.sleep(0.05)
            self.refresh_setpoints()

    def quick_voltage(self, volts):
        self.v_entry_var.set("%.2f" % volts)
        self.apply_voltage()

    def quick_current(self, amps):
        self.i_entry_var.set("%.3f" % amps)
        self.apply_current()

    def nudge_voltage(self, delta):
        try:
            volts = float(self.v_entry_var.get())
        except ValueError:
            volts = 0.0
        self.v_entry_var.set("%.2f" % self.clamp_voltage(volts + delta))
        self.apply_voltage()

    def toggle_output(self):
        if not self.require_device():
            return
        self.output_on = not self.output_on
        self.device.output(self.output_on)
        self.out_btn.configure(
            text="输出 开" if self.output_on else "输出 关",
            bg=OK if self.output_on else ERR,
            activebackground="#22c55e" if self.output_on else "#ef4444")
        self.log("→ %s（输出%s）" % ("OUT1" if self.output_on else "OUT0",
                                     "开" if self.output_on else "关"))

    def toggle_ocp(self):
        if not self.require_device():
            return
        self.ocp_on = not self.ocp_on
        self.device.ocp(self.ocp_on)
        self.ocp_btn.configure(text="OCP 开" if self.ocp_on else "OCP 关",
                               fg=TEXT if self.ocp_on else DIM)
        self.log("→ %s" % ("OCP1" if self.ocp_on else "OCP0"))

    # ---------------- 轮询 ----------------
    def refresh_setpoints(self):
        if self.device is None:
            return
        vset = self.device.read_vset()
        iset = self.device.read_iset()
        if vset is not None:
            self.set_v_var.set("设定 %.2f V" % vset)
            self.v_entry_var.set("%.2f" % vset)
        if iset is not None:
            self.set_i_var.set("限流 %.3f A" % iset)
            self.i_entry_var.set("%.3f" % iset)

    def poll(self):
        if self.device is not None:
            try:
                volts = self.device.read_voltage()
                amps = self.device.read_current()
                if volts is not None:
                    self.vout_var.set("%.3f V" % volts)
                if amps is not None:
                    self.iout_var.set("%.3f A" % amps)
            except Exception:
                pass
        self.root.after(self.POLL_MS, self.poll)

    def on_close(self):
        if self.device is not None:
            self.device.close()
        self.root.destroy()


def run_gui(port_hint=None):
    import tkinter as tk

    root = tk.Tk()
    PowerApp(root, port_hint)
    root.mainloop()


# --------------------------------------------------------------------------
# 命令行
# --------------------------------------------------------------------------
def main():
    args = sys.argv[1:]
    port = None
    if "--port" in args:
        index = args.index("--port")
        if index + 1 < len(args):
            port = args[index + 1]

    def value_of(flag):
        if flag in args:
            index = args.index(flag)
            if index + 1 < len(args):
                return args[index + 1]
        return None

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
        print("实际输出：%s V / %s A" %
              (device.read_voltage(), device.read_current()))
        device.close()
        return 0

    try:
        run_gui(port)
    except Exception:
        detail = traceback.format_exc()
        try:
            with open(os.path.join(os.path.expanduser("~"),
                                   "KA6003P_crash.log"), "a",
                      encoding="utf-8") as handle:
                handle.write(detail + "\n")
        except Exception:
            pass
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main())
