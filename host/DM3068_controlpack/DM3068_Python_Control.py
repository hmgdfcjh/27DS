#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
RIGOL DM3068 六位半数字万用表控制面板（LAN / SCPI，深色，双击即开）

只依赖 Python 标准库：socket + tkinter + threading，不需要 pyserial / numpy /
VISA。仪表默认地址 192.168.66.84:5555。

双击启动
--------
    启动_DM3068控制面板.cmd

命令行（不开界面）
------------------
    python DM3068_Python_Control.py --selftest
    python DM3068_Python_Control.py --selftest --host 192.168.66.84 --port 5555
    python DM3068_Python_Control.py --host 192.168.1.84 --interval 0.5

SCPI 命令（Agilent 方言，连接后先发 CMDS AGILENT）
--------------------------------------------------
    *IDN?                        读仪表身份
    :CONF:VOLT:DC                功能：直流电压（ACV=VOLT:AC、DCI=CURR:DC、
                                 ACI=CURR:AC、2WR=RES、4WR=FRES、CAP、FREQ、PER）
    :VOLT:DC:NPLC 10             积分时间（0.02 / 0.1 / 1 / 10）
    :VOLT:DC:RANG 0.2            固定量程；:VOLT:DC:RANG:AUTO ON|OFF 自动量程
    :READ?                       触发一次测量并取回读数（本面板每 300 ms 一次）
    :SYST:ERR?                   读错误队列（0,"No error" 表示正常）

注意：DM3068 在“电容 / 频率 / 周期”且输入端无合适信号时，:READ? 会一直等待，
可能把命令解析器占住（只能到面板上按一下功能键或断电恢复）。本面板对这三个
功能关闭自动轮询，改用「单次读取」；所有 socket 操作 3 s 超时，超时立即断开
并把原因写进日志，界面不会卡死。
"""

import argparse
import ctypes
import math
import os
import queue
import socket
import sys
import threading
import time
import traceback
from ctypes import wintypes
from collections import deque

APP_NAME = "DM3068 万用表控制面板"
APP_VERSION = "2.0"
DEFAULT_HOST = "192.168.66.84"
DEFAULT_PORT = 5555
DEFAULT_INTERVAL = 0.3
SOCKET_TIMEOUT = 3.0
MAX_SAMPLES = 200
MAX_LOG_LINES = 400
# 这些功能在输入端条件不满足时 :READ? 可能长时间等待，故不做自动轮询
MANUAL_FUNCTIONS = ("CAP", "FREQ", "PER")

# --------------------------------------------------------------------------
# 配色 / 字体（与 KA6003P 控制面板保持一致）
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
NUM_FONT = "Segoe UI Semibold"

# --------------------------------------------------------------------------
# 测量功能表
#   conf   :  :CONF:<conf> 的参数
#   base   :  NPLC / RANG 的命令前缀（频率、周期要带 :VOLT）
#   nplc   :  该功能是否支持 :NPLC
#   kind   :  单位换算类型
# --------------------------------------------------------------------------
FUNCTIONS = [
    {"key": "DCV", "label": "DCV 直流电压 (VOLT:DC)", "conf": "VOLT:DC",
     "base": "VOLT:DC", "nplc": True, "kind": "voltage",
     "ranges": [("200 mV", "0.2"), ("2 V", "2"), ("20 V", "20"),
                ("200 V", "200"), ("1000 V", "1000")]},
    {"key": "ACV", "label": "ACV 交流电压 (VOLT:AC)", "conf": "VOLT:AC",
     "base": "VOLT:AC", "nplc": False, "kind": "voltage",
     "ranges": [("200 mV", "0.2"), ("2 V", "2"), ("20 V", "20"),
                ("200 V", "200"), ("750 V", "750")]},
    {"key": "DCI", "label": "DCI 直流电流 (CURR:DC)", "conf": "CURR:DC",
     "base": "CURR:DC", "nplc": True, "kind": "current",
     "ranges": [("200 µA", "0.0002"), ("2 mA", "0.002"), ("20 mA", "0.02"),
                ("200 mA", "0.2"), ("2 A", "2"), ("10 A", "10")]},
    {"key": "ACI", "label": "ACI 交流电流 (CURR:AC)", "conf": "CURR:AC",
     "base": "CURR:AC", "nplc": False, "kind": "current",
     "ranges": [("200 µA", "0.0002"), ("2 mA", "0.002"), ("20 mA", "0.02"),
                ("200 mA", "0.2"), ("2 A", "2"), ("10 A", "10")]},
    {"key": "2WR", "label": "2W 两线电阻 (RES)", "conf": "RES",
     "base": "RES", "nplc": True, "kind": "resistance",
     "ranges": [("200 Ω", "200"), ("2 kΩ", "2000"), ("20 kΩ", "20000"),
                ("200 kΩ", "200000"), ("2 MΩ", "2000000"),
                ("10 MΩ", "10000000"), ("100 MΩ", "100000000")]},
    {"key": "4WR", "label": "4W 四线电阻 (FRES)", "conf": "FRES",
     "base": "FRES", "nplc": True, "kind": "resistance",
     "ranges": [("200 Ω", "200"), ("2 kΩ", "2000"), ("20 kΩ", "20000"),
                ("200 kΩ", "200000"), ("2 MΩ", "2000000"),
                ("10 MΩ", "10000000"), ("100 MΩ", "100000000")]},
    {"key": "CAP", "label": "CAP 电容 (CAP)", "conf": "CAP",
     "base": "CAP", "nplc": False, "kind": "capacitance",
     "ranges": [("2 nF", "0.000000002"), ("20 nF", "0.00000002"),
                ("200 nF", "0.0000002"), ("2 µF", "0.000002"),
                ("20 µF", "0.00002"), ("200 µF", "0.0002"),
                ("2 mF", "0.002"), ("20 mF", "0.02"), ("100 mF", "0.1")]},
    {"key": "FREQ", "label": "FREQ 频率 (FREQ)", "conf": "FREQ",
     "base": "FREQ:VOLT", "nplc": False, "kind": "frequency",
     "ranges": [("200 mV", "0.2"), ("2 V", "2"), ("20 V", "20"),
                ("200 V", "200"), ("750 V", "750")]},
    {"key": "PER", "label": "PER 周期 (PER)", "conf": "PER",
     "base": "PER:VOLT", "nplc": False, "kind": "period",
     "ranges": [("200 mV", "0.2"), ("2 V", "2"), ("20 V", "20"),
                ("200 V", "200"), ("750 V", "750")]},
]
FUNCTION_BY_KEY = {item["key"]: item for item in FUNCTIONS}
FUNCTION_BY_LABEL = {item["label"]: item for item in FUNCTIONS}
NPLC_CHOICES = ("0.02", "0.1", "1", "10")
DEFAULT_NPLC = "10"


# --------------------------------------------------------------------------
# 数值格式化 / 单位换算
# --------------------------------------------------------------------------
def is_overload(value):
    return (value is None or not math.isfinite(value)
            or abs(value) >= 9.0e37)


def fmt_number(value, sig=7, max_decimals=9):
    """按有效数字格式化（不用科学计数法，除极大/极小值）。"""
    if value is None:
        return "--"
    if not math.isfinite(value):
        return "OL"
    if value == 0:
        return "0." + "0" * min(6, max(sig - 1, 1))
    magnitude = abs(value)
    if magnitude >= 1e6 or magnitude < 1e-6:
        return "%.5e" % value
    digits = int(math.floor(math.log10(magnitude)))
    decimals = max(0, min(max_decimals, sig - 1 - digits))
    return "%.*f" % (decimals, value)


def fmt_short(value, sig=5):
    """统计量用的短格式。"""
    if value is None or not math.isfinite(value):
        return "--"
    if value == 0:
        return "0"
    magnitude = abs(value)
    if magnitude >= 1e6 or magnitude < 1e-4:
        return "%.3e" % value
    digits = int(math.floor(math.log10(magnitude)))
    decimals = max(0, min(6, sig - 1 - digits))
    return "%.*f" % (decimals, value)


def scale_value(kind, value):
    """把基本单位读数换算成便于阅读的数值 + 单位。"""
    base_units = {
        "voltage": "V", "current": "A", "resistance": "Ω",
        "capacitance": "F", "frequency": "Hz", "period": "s",
    }
    if value is None or not math.isfinite(value):
        return None, base_units.get(kind, "")
    if value == 0.0:
        return 0.0, base_units.get(kind, "")
    magnitude = abs(value)
    if kind == "voltage":
        if magnitude < 0.2:
            return value * 1e3, "mV"
        return value, "V"
    if kind == "current":
        if magnitude < 2.0e-4:
            return value * 1e6, "µA"
        if magnitude < 0.2:
            return value * 1e3, "mA"
        return value, "A"
    if kind == "resistance":
        if magnitude < 1e3:
            return value, "Ω"
        if magnitude < 1e6:
            return value / 1e3, "kΩ"
        return value / 1e6, "MΩ"
    if kind == "capacitance":
        if magnitude < 2e-9:
            return value * 1e12, "pF"
        if magnitude < 2e-6:
            return value * 1e9, "nF"
        if magnitude < 2e-3:
            return value * 1e6, "µF"
        return value * 1e3, "mF"
    if kind == "frequency":
        if magnitude < 1e3:
            return value, "Hz"
        if magnitude < 1e6:
            return value / 1e3, "kHz"
        return value / 1e6, "MHz"
    if kind == "period":
        if magnitude < 1e-3:
            return value * 1e6, "µs"
        if magnitude < 1.0:
            return value * 1e3, "ms"
        return value, "s"
    return value, ""


def scale_factor_for(kind, reference):
    """把基本单位换算成当前显示单位所需的系数（用于统计量）。"""
    scaled, _unit = scale_value(kind, reference)
    if scaled is None or reference in (None, 0.0):
        return 1.0
    try:
        return scaled / reference
    except (TypeError, ZeroDivisionError):
        return 1.0


def console_safe(text):
    """Windows 控制台多为 GBK，把 µ / Ω / ½ 换成 ASCII，避免编码异常。"""
    return (text.replace("µ", "u").replace("Ω", "ohm")
            .replace("½", "1/2"))


# --------------------------------------------------------------------------
# SCPI 命令拼装 / 回包解析
# --------------------------------------------------------------------------
def build_commands(settings):
    """把界面设置翻译成一组 SCPI 命令（顺序：CONF → NPLC → RANG）。"""
    function = FUNCTION_BY_KEY[settings["function"]]
    base = function["base"]
    commands = [":CONF:%s" % function["conf"]]
    if function["nplc"]:
        commands.append(":%s:NPLC %s"
                        % (base, settings.get("nplc", DEFAULT_NPLC)))
    if settings.get("auto", True):
        commands.append(":%s:RANG:AUTO ON" % base)
    else:
        commands.append(":%s:RANG:AUTO OFF" % base)
        range_value = settings.get("range_value")
        if range_value:
            commands.append(":%s:RANG %s" % (base, range_value))
    return commands


def default_settings():
    return {
        "function": "DCV",
        "nplc": DEFAULT_NPLC,
        "auto": True,
        "range_label": FUNCTION_BY_KEY["DCV"]["ranges"][0][0],
        "range_value": FUNCTION_BY_KEY["DCV"]["ranges"][0][1],
    }


def parse_reading(text):
    """:READ? 回包 -> float（容忍 "1.23;..." 这种复合回包）。"""
    cleaned = (text or "").replace("\x00", "").strip()
    if not cleaned:
        raise ValueError("空回包")
    first = cleaned.split(";", 1)[0].strip()
    return float(first)


def describe_error(exc):
    if isinstance(exc, TimeoutError):
        return str(exc) or "超时"
    if isinstance(exc, socket.timeout):
        return "socket 超时"
    if isinstance(exc, ConnectionRefusedError):
        return "连接被拒绝（IP/端口是否正确、仪表是否开机）"
    if isinstance(exc, ConnectionResetError):
        return "连接被复位（仪表可能重启或被其他程序占用）"
    if isinstance(exc, ConnectionError):
        return str(exc)
    if isinstance(exc, OSError):
        return str(exc)
    return "%s: %s" % (type(exc).__name__, exc)


# --------------------------------------------------------------------------
# 仪表连接（socket + SCPI 行协议）
# --------------------------------------------------------------------------
class InstrumentLink(object):
    """一条 DM3068 的 TCP/SCPI 会话；所有调用都受 socket 超时限制。"""

    def __init__(self, host, port, timeout=SOCKET_TIMEOUT):
        self.host = host
        self.port = int(port)
        self.timeout = float(timeout)
        self.sock = None
        self.buffer = bytearray()

    # -- 生命周期 ---------------------------------------------------------
    def open(self):
        self.close()
        sock = socket.create_connection((self.host, self.port),
                                        timeout=self.timeout)
        sock.settimeout(self.timeout)
        try:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except OSError:
            pass
        self.sock = sock
        self.buffer.clear()
        self._flush_stale()

    def _flush_stale(self):
        """丢掉上一次会话残留的字节（仪表可能还挂着旧回包）。"""
        if self.sock is None:
            return
        self.sock.settimeout(0.15)
        try:
            while True:
                chunk = self.sock.recv(4096)
                if not chunk:
                    raise ConnectionError("仪表关闭了连接")
                self.buffer.clear()
        except (socket.timeout, OSError):
            pass
        finally:
            if self.sock is not None:
                self.sock.settimeout(self.timeout)

    def close(self):
        sock, self.sock = self.sock, None
        self.buffer.clear()
        if sock is not None:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            try:
                sock.close()
            except OSError:
                pass

    # -- 收发 -------------------------------------------------------------
    def write(self, command):
        if self.sock is None:
            raise ConnectionError("尚未连接仪表")
        payload = command.strip().rstrip(";").encode("ascii", "replace")
        self.sock.settimeout(self.timeout)
        self.sock.sendall(payload + b"\r\n")

    def readline(self):
        if self.sock is None:
            raise ConnectionError("尚未连接仪表")
        deadline = time.monotonic() + self.timeout
        while b"\n" not in self.buffer:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("等待仪表回包超时（%.0f s）" % self.timeout)
            self.sock.settimeout(remaining)
            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                raise TimeoutError("等待仪表回包超时（%.0f s）" % self.timeout)
            if not chunk:
                raise ConnectionError("仪表断开了 TCP 连接")
            self.buffer.extend(chunk)
            if len(self.buffer) > 65536:
                raise ValueError("仪表回包异常过长")
        line, _, rest = self.buffer.partition(b"\n")
        self.buffer[:] = rest
        return line.rstrip(b"\r").decode("ascii", "replace")

    def query(self, command):
        self.write(command)
        return self.readline()

    # -- 组合动作 ---------------------------------------------------------
    def identify(self):
        self.write("CMDS AGILENT")     # 切到 Agilent 方言（:CONF:VOLT:DC …）
        time.sleep(0.12)
        self.write("*CLS")
        return self.query("*IDN?").strip()

    def drain_errors(self, limit=4):
        errors = []
        for _ in range(limit):
            reply = self.query(":SYST:ERR?").strip()
            if not reply:
                break
            code = reply.split(",", 1)[0].strip()
            try:
                if int(float(code)) == 0:
                    break
            except ValueError:
                pass
            errors.append(reply)
        return errors


# --------------------------------------------------------------------------
# 采样线程：UI 只通过队列和它交互，socket 永不阻塞 Tk 主循环
# --------------------------------------------------------------------------
class Sampler(threading.Thread):
    def __init__(self, events, host=DEFAULT_HOST, port=DEFAULT_PORT,
                 interval=DEFAULT_INTERVAL):
        super().__init__(name="dm3068-sampler", daemon=True)
        self.events = events
        self.commands = queue.Queue()
        self.link = None
        self.host = host
        self.port = port
        self.interval = max(0.05, float(interval))
        self.settings = default_settings()
        self._next_read = 0.0
        self._stop = threading.Event()

    # -- 外部接口 ---------------------------------------------------------
    def submit(self, kind, **payload):
        self.commands.put((kind, payload))

    def stop(self):
        self._stop.set()
        self.commands.put(("quit", {}))

    # -- 内部工具 ---------------------------------------------------------
    def _emit(self, kind, *args):
        self.events.put((kind,) + args)

    def _log(self, text, level="info"):
        self._emit("log", level, text)

    def _disconnect(self, reason, error=False, notify=True):
        link, self.link = self.link, None
        if link is not None:
            link.close()
        if notify:
            self._emit("disconnected", {"reason": reason, "error": error})

    def _fail(self, message):
        self._log(message, "err")
        self._disconnect(message, error=True)

    def _polling(self):
        return self.settings.get("function") not in MANUAL_FUNCTIONS

    # -- 线程主体 ---------------------------------------------------------
    def run(self):
        while not self._stop.is_set():
            try:
                kind, payload = self.commands.get(timeout=0.02)
            except queue.Empty:
                kind, payload = None, {}
            if kind == "quit":
                break
            if kind == "connect":
                self._handle_connect(payload)
            elif kind == "disconnect":
                self._disconnect(payload.get("reason", "手动断开"),
                                 notify=payload.get("notify", True))
            elif kind == "apply":
                self._handle_apply(payload)
            elif kind == "read":
                self._do_read()
            if self._stop.is_set():
                break
            if (self.link is not None and self._polling()
                    and time.monotonic() >= self._next_read):
                started = time.monotonic()
                self._do_read()
                self._next_read = started + self.interval
        self._disconnect("程序退出", notify=False)

    def _handle_connect(self, payload):
        self._disconnect("重新连接", notify=False)
        host = payload.get("host", DEFAULT_HOST)
        port = int(payload.get("port", DEFAULT_PORT))
        settings = payload.get("settings") or default_settings()
        self.settings = dict(settings)
        self._emit("status", "connecting")
        self._log("正在连接 %s:%d …" % (host, port))
        link = InstrumentLink(host, port)
        try:
            started = time.monotonic()
            link.open()
            identity = link.identify()
            elapsed = time.monotonic() - started
        except Exception as exc:  # noqa: BLE001 - 任何异常都要变成日志
            link.close()
            message = describe_error(exc)
            if isinstance(exc, TimeoutError):
                message = ("连接超时：%s。仪表可能被占用，或停在电容/频率/周期"
                           "测量，请到面板按 [DCV] 或断电重启。" % message)
            self._log("连接失败：%s" % message, "err")
            self._emit("disconnected", {"reason": "连接失败", "error": True})
            return

        self.link = link
        self._emit("connected", {
            "identity": identity, "host": host, "port": port,
            "settings": dict(self.settings),
        })
        self._log("已连接 %s:%d（%.2f s）" % (host, port, elapsed), "ok")
        self._log("IDN: %s" % identity)
        if "DM3068" not in identity.upper():
            self._log("提示：IDN 里没有 DM3068，请确认地址是否指向万用表。",
                      "warn")
        self._apply_settings(self.settings)
        self._next_read = time.monotonic()

    def _handle_apply(self, payload):
        settings = payload.get("settings") or self.settings
        self.settings = dict(settings)
        if self.link is None:
            self._log("尚未连接，设置已保存，连接后下发。", "warn")
            self._emit("settings_pending", self.settings)
            return
        self._apply_settings(self.settings)

    def _apply_settings(self, settings):
        if self.link is None:
            return
        commands = build_commands(settings)
        self._emit("commands", commands)
        try:
            for command in commands:
                self.link.write(command)
            time.sleep(0.08)
            errors = self.link.drain_errors()
        except Exception as exc:  # noqa: BLE001
            self._fail("下发设置失败：%s" % describe_error(exc))
            return
        for error in errors:
            self._log("SCPI 错误：%s" % error, "warn")
        self._log("设置已下发：%s" % " · ".join(commands), "cmd")
        self._next_read = time.monotonic()

    def _do_read(self):
        if self.link is None:
            return None
        try:
            raw = self.link.query(":READ?")
            value = parse_reading(raw)
        except TimeoutError as exc:
            self._fail("读取超时：%s。仪表可能正忙，或停在电容/频率/周期测量"
                       "（请到面板按 [DCV] 恢复）。已自动断开。"
                       % describe_error(exc))
            return None
        except (ConnectionError, OSError) as exc:
            self._fail("通信中断：%s。已自动断开。" % describe_error(exc))
            return None
        except ValueError:
            self._log("无法解析读数：%r" % (raw or "").strip()[:40], "warn")
            return None
        self._emit("reading", {
            "value": value,
            "raw": (raw or "").strip(),
            "function": self.settings.get("function", "DCV"),
            "timestamp": time.time(),
        })
        return value


# --------------------------------------------------------------------------
# Windows 工作区（用于窗口居中）
# --------------------------------------------------------------------------
class RECT(ctypes.Structure):
    _fields_ = [("left", wintypes.LONG), ("top", wintypes.LONG),
                ("right", wintypes.LONG), ("bottom", wintypes.LONG)]


try:
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.SystemParametersInfoW.argtypes = [wintypes.UINT, wintypes.UINT,
                                             ctypes.c_void_p, wintypes.UINT]
except (OSError, AttributeError):
    user32 = None


def work_area():
    if user32 is not None:
        area = RECT()
        if user32.SystemParametersInfoW(0x0030, 0, ctypes.byref(area), 0):
            return area.left, area.top, area.right, area.bottom
    return 0, 0, 1920, 1080


def enable_dpi_awareness():
    """让窗口按物理像素渲染（字体清晰，截图尺寸稳定）。"""
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


# --------------------------------------------------------------------------
# 界面工具
# --------------------------------------------------------------------------
def apply_theme(root):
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
              foreground=[("readonly", TEXT), ("disabled", DIM)],
              arrowcolor=[("disabled", DIM)])
    style.configure("Vertical.TScrollbar", background=BTN, troughcolor=CARD,
                    bordercolor=CARD, arrowcolor=MUTED, lightcolor=BTN,
                    darkcolor=BTN)
    style.map("Vertical.TScrollbar", background=[("active", BTN_HOVER)])
    root.option_add("*TCombobox*Listbox.background", CARD)
    root.option_add("*TCombobox*Listbox.foreground", TEXT)
    root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
    root.option_add("*TCombobox*Listbox.selectForeground", BG)
    root.option_add("*TCombobox*Listbox.font", (FONT, 9))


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
                       padx=10, pady=4, cursor="hand2", font=(FONT, 9),
                       disabledforeground=DIM)
    if width:
        button.configure(width=width)
    return button


def dark_entry(parent, variable, width, font=(MONO, 10), justify="left"):
    import tkinter as tk

    return tk.Entry(parent, textvariable=variable, width=width, bg=BG, fg=TEXT,
                    insertbackground=TEXT, relief="flat", highlightthickness=1,
                    highlightbackground=EDGE, highlightcolor=ACCENT,
                    disabledbackground=BG, disabledforeground=MUTED,
                    justify=justify, font=font)


# --------------------------------------------------------------------------
# 主窗口
# --------------------------------------------------------------------------
class Dm3068App(object):
    def __init__(self, root, host=DEFAULT_HOST, port=DEFAULT_PORT,
                 interval=DEFAULT_INTERVAL):
        import tkinter as tk

        self.root = root
        self.events = queue.Queue()
        self.worker = Sampler(self.events, host, port, interval)
        self.worker.start()

        self.state = "idle"
        self.settings = default_settings()
        self.samples = deque(maxlen=MAX_SAMPLES)
        self.rate_times = deque(maxlen=40)
        self.last_value = None
        self.last_raw = ""
        self.auto_on = True
        self.range_labels = [item[0] for item in
                             FUNCTION_BY_KEY["DCV"]["ranges"]]
        self.range_values = [item[1] for item in
                             FUNCTION_BY_KEY["DCV"]["ranges"]]

        root.title("%s v%s" % (APP_NAME, APP_VERSION))
        root.configure(bg=BG)
        root.geometry("900x600")
        root.minsize(860, 560)
        root.protocol("WM_DELETE_WINDOW", self.on_close)
        apply_theme(root)
        root.grid_rowconfigure(2, weight=1)
        root.grid_columnconfigure(0, weight=1)

        self.host_var = tk.StringVar(value=str(host))
        self.port_var = tk.StringVar(value=str(port))
        self.status_var = tk.StringVar(value="未连接")
        self.rate_var = tk.StringVar(value="采样 -- 次/秒")
        self.identity_var = tk.StringVar(
            value="未连接 · RIGOL DM3068 · LAN SCPI 5555")
        self.function_var = tk.StringVar(value=FUNCTIONS[0]["label"])
        self.range_var = tk.StringVar(value=self.range_labels[0])
        self.nplc_var = tk.StringVar(value=DEFAULT_NPLC)
        self.value_var = tk.StringVar(value="--")
        self.unit_var = tk.StringVar(value="V")
        self.function_caption = tk.StringVar(value=FUNCTIONS[0]["label"])
        self.scpi_var = tk.StringVar(value=":CONF:VOLT:DC")
        self.stats_var = tk.StringVar(
            value="MIN --    MAX --    AVG --    P-P --")
        self.hint_var = tk.StringVar(value="")
        self.pending_var = tk.StringVar(value="")

        self._build_header()
        self._build_identity()
        self._build_body()
        self._build_log()

        root.bind("<F5>", lambda _e: self.reconnect())
        root.bind("<Control-d>", lambda _e: self.disconnect())
        root.bind("<Control-l>", lambda _e: self.clear_log())
        root.bind("<Control-Return>", lambda _e: self.apply_settings())

        self._log("控制面板就绪：RIGOL DM3068 · LAN SCPI · 默认 %s:%s"
                  % (host, port))
        self._log("快捷键：F5 重连 / Ctrl+D 断开 / Ctrl+L 清空日志 / "
                  "Ctrl+Enter 重新下发设置")
        self._refresh_scpi_hint()

        root.after(50, self._poll_events)
        root.after(400, self.auto_connect)
        root.after(10, self.center)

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

        bar = tk.Frame(self.root, bg=BG)
        bar.grid(row=0, column=0, sticky="ew", padx=16, pady=(12, 2))

        tk.Label(bar, text="DM3068", bg=BG, fg=TEXT,
                 font=(FONT, 15, "bold")).pack(side="left")
        tk.Label(bar, text="六位半万用表 · LAN SCPI", bg=BG, fg=DIM,
                 font=(FONT, 8)).pack(side="left", padx=(8, 14))

        self.dot = tk.Label(bar, text="●", bg=BG, fg=DIM, font=(FONT, 10))
        self.dot.pack(side="left")
        tk.Label(bar, textvariable=self.status_var, bg=BG, fg=MUTED,
                 font=(FONT, 9)).pack(side="left", padx=(2, 12))

        tk.Label(bar, text="IP", bg=BG, fg=MUTED,
                 font=(FONT, 9)).pack(side="left")
        self.host_entry = dark_entry(bar, self.host_var, 13, (MONO, 10))
        self.host_entry.pack(side="left", padx=(5, 8), ipady=2)
        self.host_entry.bind("<Return>", lambda _e: self.connect())

        tk.Label(bar, text="端口", bg=BG, fg=MUTED,
                 font=(FONT, 9)).pack(side="left")
        self.port_entry = dark_entry(bar, self.port_var, 5, (MONO, 10),
                                     justify="center")
        self.port_entry.pack(side="left", padx=(5, 10), ipady=2)
        self.port_entry.bind("<Return>", lambda _e: self.connect())

        self.connect_btn = flat_button(bar, "连接", self.connect,
                                       width=5, accent=True)
        self.connect_btn.pack(side="left")
        self.disconnect_btn = flat_button(bar, "断开", self.disconnect, width=5)
        self.disconnect_btn.pack(side="left", padx=5)
        self.reconnect_btn = flat_button(bar, "重连", self.reconnect, width=5)
        self.reconnect_btn.pack(side="left")

        tk.Label(bar, textvariable=self.rate_var, bg=BG, fg=MUTED,
                 font=(MONO, 9)).pack(side="right")

        self._set_state("idle")

    def _build_identity(self):
        import tkinter as tk

        tk.Label(self.root, textvariable=self.identity_var, bg=BG, fg=DIM,
                 font=(MONO, 8), anchor="w").grid(row=1, column=0,
                                                  sticky="ew", padx=18,
                                                  pady=(0, 4))

    def _build_body(self):
        import tkinter as tk

        body = tk.Frame(self.root, bg=BG)
        body.grid(row=2, column=0, sticky="nsew", padx=16, pady=(0, 8))
        self._build_readout(body)
        self._build_controls(body)

    def _build_readout(self, parent):
        import tkinter as tk

        card = tk.Frame(parent, bg=CARD, highlightbackground=EDGE,
                        highlightthickness=1)
        card.pack(side="left", fill="both", expand=True, padx=(0, 10))

        header = tk.Frame(card, bg=CARD)
        header.pack(fill="x", padx=16, pady=(12, 0))
        tk.Label(header, textvariable=self.function_caption, bg=CARD, fg=MUTED,
                 font=(FONT, 9)).pack(side="left")
        tk.Label(header, textvariable=self.scpi_var, bg=CARD, fg=DIM,
                 font=(MONO, 8)).pack(side="right")

        value_row = tk.Frame(card, bg=CARD)
        value_row.pack(fill="x", padx=16, pady=(2, 0))
        self.value_label = tk.Label(value_row, textvariable=self.value_var,
                                    bg=CARD, fg=ACCENT,
                                    font=(NUM_FONT, 34))
        self.value_label.grid(row=0, column=0, sticky="w")
        self.unit_label = tk.Label(value_row, textvariable=self.unit_var,
                                   bg=CARD, fg=MUTED, font=(NUM_FONT, 15))
        self.unit_label.grid(row=0, column=1, sticky="sw", padx=(8, 0),
                             pady=(0, 10))

        tk.Label(card, textvariable=self.stats_var, bg=CARD, fg=MUTED,
                 font=(MONO, 9), anchor="w").pack(fill="x", padx=16,
                                                  pady=(4, 0))

        trend_head = tk.Frame(card, bg=CARD)
        trend_head.pack(fill="x", padx=16, pady=(8, 0))
        tk.Label(trend_head, text="趋势 · 最近 200 点", bg=CARD, fg=DIM,
                 font=(FONT, 8)).pack(side="left")
        tk.Label(trend_head, textvariable=self.hint_var, bg=CARD, fg=DIM,
                 font=(MONO, 7)).pack(side="right")

        self.trend = tk.Canvas(card, bg=CARD, highlightthickness=0, bd=0,
                               height=120)
        self.trend.pack(fill="both", expand=True, padx=12, pady=(4, 12))
        self.trend.bind("<Configure>", lambda _e: self._draw_trend())

    def _build_controls(self, parent):
        import tkinter as tk
        from tkinter import ttk

        card = tk.Frame(parent, bg=CARD, highlightbackground=EDGE,
                        highlightthickness=1, width=258)
        card.pack(side="left", fill="y")
        card.pack_propagate(False)

        inner = tk.Frame(card, bg=CARD)
        inner.pack(fill="x", padx=14, pady=(12, 0))

        tk.Label(inner, text="测量功能", bg=CARD, fg=MUTED,
                 font=(FONT, 8), anchor="w").pack(fill="x")
        self.function_box = ttk.Combobox(
            inner, textvariable=self.function_var, state="readonly",
            values=[item["label"] for item in FUNCTIONS], font=(FONT, 9),
            width=22)
        self.function_box.pack(fill="x", pady=(3, 8))
        self.function_box.bind("<<ComboboxSelected>>", self.on_function_change)

        tk.Label(inner, text="量程", bg=CARD, fg=MUTED,
                 font=(FONT, 8), anchor="w").pack(fill="x")
        range_row = tk.Frame(inner, bg=CARD)
        range_row.pack(fill="x", pady=(3, 8))
        self.auto_btn = flat_button(range_row, "AUTO", self.toggle_auto,
                                    width=6)
        self.auto_btn.pack(side="left")
        self.range_box = ttk.Combobox(
            range_row, textvariable=self.range_var, state="disabled",
            values=self.range_labels, font=(MONO, 9), width=9)
        self.range_box.pack(side="left", padx=(6, 0), fill="x", expand=True)
        self.range_box.bind("<<ComboboxSelected>>", self.on_range_change)

        tk.Label(inner, text="NPLC 积分时间", bg=CARD, fg=MUTED,
                 font=(FONT, 8), anchor="w").pack(fill="x")
        self.nplc_box = ttk.Combobox(
            inner, textvariable=self.nplc_var, state="readonly",
            values=NPLC_CHOICES, font=(MONO, 9), width=9)
        self.nplc_box.pack(fill="x", pady=(3, 8))
        self.nplc_box.bind("<<ComboboxSelected>>", self.on_nplc_change)

        tk.Frame(inner, bg=EDGE, height=1).pack(fill="x", pady=(2, 7))
        tk.Label(inner, text="下发命令", bg=CARD, fg=DIM,
                 font=(FONT, 8), anchor="w").pack(fill="x")
        self.cmd_label = tk.Label(inner, text="", bg=CARD, fg=DIM,
                                  font=(MONO, 7), anchor="w", justify="left",
                                  wraplength=214)
        self.cmd_label.pack(fill="x", pady=(2, 7))

        buttons = tk.Frame(inner, bg=CARD)
        buttons.pack(fill="x")
        flat_button(buttons, "单次读取", self.single_read).pack(side="left")
        flat_button(buttons, "应用设置", self.apply_settings).pack(
            side="left", padx=(6, 0))

        buttons2 = tk.Frame(inner, bg=CARD)
        buttons2.pack(fill="x", pady=(6, 0))
        flat_button(buttons2, "重置统计", self.reset_stats, width=8).pack(
            side="left")
        flat_button(buttons2, "清空日志", self.clear_log, width=8).pack(
            side="left", padx=(6, 0))

        tk.Label(inner, textvariable=self.pending_var, bg=CARD, fg=AMBER,
                 font=(FONT, 8), anchor="w", justify="left",
                 wraplength=214).pack(fill="x", pady=(8, 0))

        self._style_auto_button()
        self._update_controls_enabled()

    def _build_log(self):
        import tkinter as tk
        from tkinter import ttk

        frame = tk.Frame(self.root, bg=BG)
        frame.grid(row=3, column=0, sticky="ew", padx=16, pady=(0, 12))

        tk.Label(frame, text="日志", bg=BG, fg=MUTED,
                 font=(FONT, 8)).pack(anchor="w")
        box = tk.Frame(frame, bg=CARD, highlightbackground=EDGE,
                       highlightthickness=1)
        box.pack(fill="x", pady=(2, 0))
        self.log_text = tk.Text(box, bg=CARD, fg=TEXT, bd=0,
                                highlightthickness=0, wrap="none",
                                insertbackground=TEXT, font=(MONO, 9),
                                height=7, padx=8, pady=4)
        scroll = ttk.Scrollbar(box, orient="vertical",
                               style="Vertical.TScrollbar",
                               command=self.log_text.yview)
        self.log_text.configure(yscrollcommand=scroll.set)
        self.log_text.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")
        for tag, color in (("info", TEXT), ("ok", OK), ("warn", AMBER),
                           ("err", ERR), ("cmd", ACCENT), ("dim", MUTED)):
            self.log_text.tag_configure(tag, foreground=color)
        self.log_text.configure(state="disabled")

    # ---------------- 状态 ----------------
    def _set_state(self, state):
        self.state = state
        if state == "connecting":
            self.dot.configure(fg=AMBER)
            self.status_var.set("连接中…")
        elif state == "connected":
            self.dot.configure(fg=OK)
            self.status_var.set("已连接")
        elif state == "error":
            self.dot.configure(fg=ERR)
            self.status_var.set("连接异常")
        else:
            self.dot.configure(fg=DIM)
            self.status_var.set("未连接")

        connected = state == "connected"
        busy = state == "connecting"
        if connected or busy:
            self.connect_btn.configure(state="disabled", bg=BTN,
                                       activebackground=BTN)
        else:
            self.connect_btn.configure(state="normal", bg=ACCENT,
                                       activebackground="#7dd3fc")
        self.disconnect_btn.configure(state="normal" if connected
                                      else "disabled")
        self.reconnect_btn.configure(state="disabled" if busy else "normal")
        entry_state = "disabled" if (connected or busy) else "normal"
        self.host_entry.configure(state=entry_state)
        self.port_entry.configure(state=entry_state)

    def _update_controls_enabled(self):
        function = FUNCTION_BY_KEY[self.settings["function"]]
        self.nplc_box.configure(state="readonly" if function["nplc"]
                                else "disabled")
        if self.auto_on:
            self.range_box.configure(state="disabled")
        else:
            self.range_box.configure(state="readonly")
        if function["key"] in MANUAL_FUNCTIONS:
            self.pending_var.set("该功能不自动轮询：用「单次读取」"
                                 "（无信号时 :READ? 可能卡住仪表）")
        else:
            self.pending_var.set("")

    def _style_auto_button(self):
        if self.auto_on:
            self.auto_btn.configure(text="AUTO", bg=ACCENT, fg=BG,
                                    activebackground="#7dd3fc",
                                    activeforeground=BG)
        else:
            self.auto_btn.configure(text="FIX", bg=BTN, fg=TEXT,
                                    activebackground=BTN_HOVER,
                                    activeforeground=TEXT)

    # ---------------- 日志 ----------------
    def _log(self, message, level="info"):
        line = "[%s] %s\n" % (time.strftime("%H:%M:%S"), message)
        self.log_text.configure(state="normal")
        self.log_text.insert("end", line, level)
        rows = int(self.log_text.index("end-1c").split(".")[0])
        if rows > MAX_LOG_LINES:
            self.log_text.delete("1.0", "%d.0" % (rows - MAX_LOG_LINES + 1))
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def clear_log(self):
        self.log_text.configure(state="normal")
        self.log_text.delete("1.0", "end")
        self.log_text.configure(state="disabled")

    # ---------------- 连接 / 断开 ----------------
    def auto_connect(self):
        if self.state in ("idle", "error"):
            self.connect()

    def connect(self):
        if self.state in ("connecting", "connected"):
            return
        host = self.host_var.get().strip() or DEFAULT_HOST
        try:
            port = int(self.port_var.get().strip() or DEFAULT_PORT)
        except ValueError:
            self._log("端口必须是数字", "err")
            return
        if not 0 < port < 65536:
            self._log("端口超出范围：%d" % port, "err")
            return
        self._set_state("connecting")
        self.samples.clear()
        self.rate_times.clear()
        self._reset_readout()
        self.worker.submit("connect", host=host, port=port,
                           settings=dict(self.settings))

    def disconnect(self):
        if self.state == "idle":
            return
        self.worker.submit("disconnect", reason="手动断开")

    def reconnect(self):
        self._log("手动重连…", "cmd")
        self.worker.submit("disconnect", reason="重连", notify=False)
        self._set_state("idle")
        self.root.after(150, self.connect)

    def single_read(self):
        if self.state != "connected":
            self._log("未连接，无法读取", "warn")
            return
        self._log("单次读取 :READ? …", "cmd")
        self.worker.submit("read")

    # ---------------- 设置 ----------------
    def on_function_change(self, _event=None):
        function = FUNCTION_BY_LABEL.get(self.function_var.get())
        if function is None:
            return
        self.settings["function"] = function["key"]
        self.function_caption.set(function["label"])
        self.scpi_var.set(":CONF:%s" % function["conf"])
        self.range_labels = [item[0] for item in function["ranges"]]
        self.range_values = [item[1] for item in function["ranges"]]
        self.range_box.configure(values=self.range_labels)
        self.range_var.set(self.range_labels[0])
        self.settings["range_label"] = self.range_labels[0]
        self.settings["range_value"] = self.range_values[0]
        self.auto_on = True
        self.settings["auto"] = True
        self._style_auto_button()
        self._update_controls_enabled()
        self.samples.clear()
        self.rate_times.clear()
        self.rate_var.set("采样 -- 次/秒" if function["key"] not in MANUAL_FUNCTIONS
                          else "单次手动")
        self._reset_readout()
        self._refresh_scpi_hint()
        self._log("功能切换：%s（:CONF:%s）"
                  % (function["label"], function["conf"]), "cmd")
        if function["key"] in MANUAL_FUNCTIONS:
            self._log("提示：%s 在输入不满足测量条件时 :READ? 会长时间等待，"
                      "本面板已停止自动轮询，请用「单次读取」。"
                      % function["key"], "warn")
        if self.state == "connected":
            self.worker.submit("apply", settings=dict(self.settings))

    def on_range_change(self, _event=None):
        index = self.range_box.current()
        if index < 0:
            return
        self.settings["range_label"] = self.range_labels[index]
        self.settings["range_value"] = self.range_values[index]
        self._refresh_scpi_hint()
        self._log("固定量程：%s" % self.settings["range_label"], "cmd")
        if self.state == "connected":
            self.worker.submit("apply", settings=dict(self.settings))

    def on_nplc_change(self, _event=None):
        self.settings["nplc"] = self.nplc_var.get()
        self._refresh_scpi_hint()
        self._log("NPLC：%s" % self.settings["nplc"], "cmd")
        if self.state == "connected":
            self.worker.submit("apply", settings=dict(self.settings))

    def toggle_auto(self):
        self.auto_on = not self.auto_on
        self.settings["auto"] = self.auto_on
        self._style_auto_button()
        self._update_controls_enabled()
        self._refresh_scpi_hint()
        self._log("量程：%s" % ("自动 AUTO" if self.auto_on else "固定 FIX"),
                  "cmd")
        if self.state == "connected":
            self.worker.submit("apply", settings=dict(self.settings))

    def apply_settings(self):
        self._refresh_scpi_hint()
        self.worker.submit("apply", settings=dict(self.settings))

    def reset_stats(self):
        self.samples.clear()
        self.rate_times.clear()
        self.stats_var.set("MIN --    MAX --    AVG --    P-P --")
        self._log("已重置统计与趋势", "dim")

    def _refresh_scpi_hint(self):
        commands = build_commands(self.settings)
        self.cmd_label.configure(text="\n".join(commands))
        if self.auto_on:
            self.hint_var.set("AUTO · NPLC %s"
                              % self.settings.get("nplc", DEFAULT_NPLC))
        else:
            self.hint_var.set("FIX %s · NPLC %s"
                              % (self.settings.get("range_label", ""),
                                 self.settings.get("nplc", DEFAULT_NPLC)))

    # ---------------- 读数显示 ----------------
    def _reset_readout(self):
        self.value_var.set("--")
        self.unit_var.set("")
        self.stats_var.set("MIN --    MAX --    AVG --    P-P --")
        self.last_value = None
        self.value_label.configure(fg=ACCENT)
        self.trend.delete("all")

    def _current_kind(self):
        return FUNCTION_BY_KEY[self.settings["function"]]["kind"]

    def _on_reading(self, data):
        if data.get("function") != self.settings["function"]:
            return
        value = data["value"]
        kind = self._current_kind()
        manual = self.settings["function"] in MANUAL_FUNCTIONS
        self.last_raw = data.get("raw", "")
        if not manual:
            self.rate_times.append(time.monotonic())
        if is_overload(value):
            self.value_var.set("超量程")
            self.unit_var.set("")
            self.value_label.configure(fg=ERR)
            self.last_value = None
            return
        self.last_value = value
        self.samples.append(value)
        scaled, unit = scale_value(kind, value)
        self.value_var.set(fmt_number(scaled))
        self.unit_var.set(unit)
        self.value_label.configure(fg=ACCENT)
        self._update_stats()
        if manual:
            self.rate_var.set("单次手动")
        else:
            self._update_rate()
        self._draw_trend()

    def _update_stats(self):
        if not self.samples:
            return
        kind = self._current_kind()
        factor = scale_factor_for(kind, self.last_value)
        scaled = [item * factor for item in self.samples]
        unit = scale_value(kind, self.last_value)[1]
        minimum = min(scaled)
        maximum = max(scaled)
        average = sum(scaled) / len(scaled)
        span = maximum - minimum
        self.stats_var.set(
            "MIN %s    MAX %s    AVG %s    P-P %s %s"
            % (fmt_short(minimum), fmt_short(maximum), fmt_short(average),
               fmt_short(span), unit))

    def _update_rate(self):
        now = time.monotonic()
        while self.rate_times and now - self.rate_times[0] > 4.0:
            self.rate_times.popleft()
        if len(self.rate_times) >= 2:
            span = max(self.rate_times[-1] - self.rate_times[0], 1e-6)
            rate = (len(self.rate_times) - 1) / span
            self.rate_var.set("采样 %.1f 次/秒" % rate)

    def _draw_trend(self):
        canvas = self.trend
        canvas.delete("all")
        width = canvas.winfo_width()
        height = canvas.winfo_height()
        if width < 30 or height < 30:
            return
        pad_x, pad_y = 8, 8
        for index in range(5):
            y = pad_y + (height - 2 * pad_y) * index / 4.0
            canvas.create_line(pad_x, y, width - pad_x, y, fill="#1c2430")
        points = list(self.samples)
        if len(points) < 2:
            canvas.create_text(width / 2, height / 2, text="等待读数…",
                               fill=DIM, font=(FONT, 9))
            return
        low, high = min(points), max(points)
        if high - low < 1e-15:
            delta = max(abs(high) * 1e-3, 1e-15)
            low -= delta
            high += delta
        else:
            margin = (high - low) * 0.15
            low -= margin
            high += margin
        span = high - low
        coords = []
        count = len(points)
        usable_w = width - 2 * pad_x
        usable_h = height - 2 * pad_y
        for index, value in enumerate(points):
            x = pad_x + usable_w * index / max(1, count - 1)
            y = height - pad_y - usable_h * (value - low) / span
            coords.extend((x, y))
        canvas.create_line(*coords, fill=ACCENT, width=2)
        kind = self._current_kind()
        top_scaled, unit = scale_value(kind, max(points))
        low_scaled, _unit = scale_value(kind, min(points))
        canvas.create_text(pad_x + 2, 2, anchor="nw",
                           text=fmt_short(top_scaled) + " " + unit,
                           fill=DIM, font=(MONO, 7))
        canvas.create_text(pad_x + 2, height - 2, anchor="sw",
                           text=fmt_short(low_scaled) + " " + unit,
                           fill=DIM, font=(MONO, 7))

    # ---------------- 事件循环 ----------------
    def _poll_events(self):
        try:
            while True:
                event = self.events.get_nowait()
                self._handle_event(event)
        except queue.Empty:
            pass
        if self.root.winfo_exists():
            self.root.after(60, self._poll_events)

    def _handle_event(self, event):
        kind = event[0]
        if kind == "log":
            self._log(event[2], event[1])
        elif kind == "status":
            if event[1] == "connecting":
                self._set_state("connecting")
        elif kind == "connected":
            payload = event[1]
            self.settings = dict(payload.get("settings") or self.settings)
            self.identity_var.set("%s · %s:%d"
                                  % (payload["identity"], payload["host"],
                                     payload["port"]))
            self._set_state("connected")
            self.samples.clear()
            self.rate_times.clear()
            self.rate_var.set("采样 -- 次/秒")
            self._reset_readout()
        elif kind == "disconnected":
            payload = event[1]
            self._set_state("error" if payload.get("error") else "idle")
            self.identity_var.set("未连接 · RIGOL DM3068 · LAN SCPI 5555")
            self.rate_var.set("采样 -- 次/秒")
            self.value_label.configure(fg=MUTED)
            if payload.get("error"):
                # 采样线程已经把具体原因写进日志，这里不再重复
                pass
            else:
                self._log("已断开（%s）" % payload.get("reason", "手动断开"),
                          "dim")
        elif kind == "reading":
            self._on_reading(event[1])
        elif kind == "settings_pending":
            self._log("设置已暂存，连接后自动下发。", "dim")

    def on_close(self):
        try:
            self.worker.stop()
        except Exception:
            pass
        try:
            self.root.destroy()
        except Exception:
            pass


# --------------------------------------------------------------------------
# 命令行自检
# --------------------------------------------------------------------------
def run_selftest(host, port):
    print(console_safe("==== RIGOL DM3068 自检 ===="))
    print(console_safe("目标      : %s:%d" % (host, port)))
    link = InstrumentLink(host, port)
    started = time.monotonic()
    try:
        link.open()
        identity = link.identify()
    except Exception as exc:  # noqa: BLE001
        link.close()
        print(console_safe("连接失败  : %s" % describe_error(exc)))
        print("提示：确认仪表开机、IP 正确、网络可达，且未被其他上位机占用。")
        print("      如果仪表停在电容/频率/周期测量，请在面板按 [DCV] "
              "或断电重启。")
        return 2
    connect_time = time.monotonic() - started
    print(console_safe("IDN       : %s" % identity))
    print(console_safe("连接耗时  : %.2f s" % connect_time))

    settings = default_settings()
    commands = build_commands(settings)
    try:
        for command in commands:
            link.write(command)
        time.sleep(0.25)
        function = link.query(":FUNC?").strip().strip('"')
        errors = link.drain_errors()
    except Exception as exc:  # noqa: BLE001
        link.close()
        print(console_safe("配置失败  : %s" % describe_error(exc)))
        return 2
    print(console_safe("功能      : %s（:CONF:%s）"
                       % (FUNCTION_BY_KEY[settings["function"]]["label"],
                          FUNCTION_BY_KEY[settings["function"]]["conf"])))
    print(console_safe("仪表回显  : FUNC? -> %s" % (function or "(空)")))
    print(console_safe("量程/NPLC : AUTO / %s" % settings["nplc"]))
    for error in errors:
        print(console_safe("配置告警  : %s" % error))
    print("-" * 64)

    kind = FUNCTION_BY_KEY[settings["function"]]["kind"]
    reads = 0
    failures = 0
    stamps = []
    for index in range(1, 6):
        began = time.monotonic()
        try:
            raw = link.query(":READ?")
            value = parse_reading(raw)
        except Exception as exc:  # noqa: BLE001
            failures += 1
            print(console_safe("#%d  失败：%s" % (index, describe_error(exc))))
            continue
        elapsed = time.monotonic() - began
        stamps.append(elapsed)
        if is_overload(value):
            print(console_safe("#%d  %7.2fs  超量程（raw=%s）"
                               % (index, elapsed, raw.strip())))
            continue
        scaled, unit = scale_value(kind, value)
        reads += 1
        print(console_safe("#%d  %7.2fs  %s %s   (raw %s)"
                           % (index, elapsed, fmt_number(scaled), unit,
                              raw.strip())))
    print("-" * 64)
    try:
        link.close()
    except Exception:
        pass
    total = time.monotonic() - started
    if reads >= 3:
        average = sum(stamps) / len(stamps) if stamps else 0.0
        print(console_safe("自检通过：%d/5 次读数，单次平均 %.2f s，"
                           "总耗时 %.2f s。" % (reads, average, total)))
        return 0
    print(console_safe("自检失败：只拿到 %d/5 次读数（失败 %d 次），"
                       "总耗时 %.2f s。" % (reads, failures, total)))
    return 2


# --------------------------------------------------------------------------
# 入口
# --------------------------------------------------------------------------
def parse_args(argv):
    parser = argparse.ArgumentParser(
        description="RIGOL DM3068 万用表控制面板（LAN / SCPI）")
    parser.add_argument("--host", default=DEFAULT_HOST,
                        help="仪表 IP，默认 %s" % DEFAULT_HOST)
    parser.add_argument("--port", type=int, default=DEFAULT_PORT,
                        help="SCPI 端口，默认 %d" % DEFAULT_PORT)
    parser.add_argument("--interval", type=float, default=DEFAULT_INTERVAL,
                        help="采样间隔秒，默认 %.2f" % DEFAULT_INTERVAL)
    parser.add_argument("--selftest", action="store_true",
                        help="不开界面：连接后读 5 次并打印 IDN、读数和功能")
    return parser.parse_args(argv)


def crash_log_path():
    try:
        base = os.path.dirname(os.path.abspath(__file__))
    except NameError:
        base = os.getcwd()
    return os.path.join(base, "dm3068_crash.log")


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        sys.stdout.reconfigure(errors="replace")
    except Exception:
        pass
    if args.selftest:
        return run_selftest(args.host, args.port)

    import tkinter as tk

    enable_dpi_awareness()
    root = tk.Tk()
    try:
        # 统一按 96 DPI 排版：几何尺寸就是物理像素，字体比例与 100% 缩放一致
        root.tk.call("tk", "scaling", 96.0 / 72.0)
    except Exception:
        pass
    try:
        Dm3068App(root, args.host, args.port, args.interval)
    except Exception:
        detail = traceback.format_exc()
        try:
            with open(crash_log_path(), "a", encoding="utf-8") as handle:
                handle.write(time.strftime("%Y-%m-%d %H:%M:%S\n"))
                handle.write(detail + "\n")
        except Exception:
            pass
        raise
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
