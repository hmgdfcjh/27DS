"""Dual DC sampling and dual-mode Buck control over the MCU-27-02 H4 (USART3) port."""

import argparse
from collections import deque
import ctypes
from dataclasses import dataclass
from decimal import Decimal, DecimalException
import math
import sys
from time import monotonic
import tkinter as tk
from tkinter import messagebox
from typing import Callable, Optional

try:
    import serial
    from serial.tools import list_ports
except ModuleNotFoundError:
    serial = None


BAUD = 115200
H4_STLINK_SERIAL = "0673FF525554675087242453"
WINDOW_SAMPLES = 1000
MAX_LINE_BYTES = 192
STALE_SECONDS = 1.5
BUCK_STALE_SECONDS = 0.45
KEEPALIVE_SECONDS = 0.25
DUTY_MIN = 50
VIN_MIN = 5.0
VOLTAGE_TARGET_MIN = 50   # decivolts
DEFAULT_VOLTAGE_TARGET = 300
SPARKLINE_POINTS = 150
FAULT_NAMES = (
    "ADC 缺样",
    "输入电压越限",
    "输出电压越限",
    "输出过流",
    "串口保活超时",
    "串口接收错误",
    "输入电压不足以达到目标",
    "输出电压跟踪异常",
    "输出峰值过流",
    "所需占空比超过 80%",
)

VOLTAGE_PRESETS_DV = (50, 120, 240, 300, 450)
DUTY_PRESETS_PM = (100, 200, 300, 500, 750)


# ---------------------------------------------------------------------------
# Protocol & calibration data models (strictly preserved)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class Channel:
    total: int
    minimum: int
    maximum: int

    def mean(self, samples: int) -> float:
        return self.total / samples


@dataclass(frozen=True)
class BuckLimits:
    vin_max: int
    duty_max: int
    voltage_target_max: int = 0  # decivolts
    voltage_request_ratio: float = 0.0
    fault_count: int = 6
    pwm_only: bool = False
    dual_mode: bool = False

    @property
    def voltage_loop(self) -> bool:
        return self.voltage_target_max > 0


BUCK_24V_LIMITS = BuckLimits(24, 800)
BUCK_45V_CLOSED_LIMITS = BuckLimits(
    63, 800, voltage_target_max=450, voltage_request_ratio=0.752, fault_count=10
)
BUCK_45V_DUAL_LIMITS = BuckLimits(
    63, 800, voltage_target_max=450, voltage_request_ratio=0.752, fault_count=10, dual_mode=True
)
BUCK_PROFILES = {
    b"BUCKPWM1": BuckLimits(0, 800, pwm_only=True),
    b"BUCKDC1": BUCK_24V_LIMITS,
    b"BUCKHV1": BuckLimits(63, 550),
    b"BUCKCL1": BuckLimits(63, 550, voltage_target_max=300, voltage_request_ratio=0.52, fault_count=8),
    b"BUCKCL2": BuckLimits(63, 800, voltage_target_max=300, voltage_request_ratio=0.75, fault_count=10),
    b"BUCKCL3": BUCK_45V_CLOSED_LIMITS,
    b"BUCKCL4": BUCK_45V_CLOSED_LIMITS,
    b"BUCKCL5": BUCK_45V_DUAL_LIMITS,
    b"BUCKCL6": BUCK_45V_DUAL_LIMITS,
}


@dataclass(frozen=True)
class PanelState:
    mode: str
    open_pm: int
    closed_dv: int
    coarse: bool

    @property
    def setpoint(self) -> int:
        return self.closed_dv if self.mode == "closed" else self.open_pm


@dataclass(frozen=True)
class BuckReading:
    running: bool
    target: int
    applied: int
    faults: int
    limits: BuckLimits = BUCK_24V_LIMITS
    voltage_target_dv: int = 0
    voltage_reference_mv: int = 0
    tag: str = ""
    panel: Optional[PanelState] = None

    @property
    def closed_loop_active(self) -> bool:
        if not self.limits.voltage_loop:
            return False
        if self.limits.dual_mode:
            return self.running and self.voltage_target_dv > 0
        return True


@dataclass(frozen=True)
class Frame:
    sequence: int
    samples: int
    channels: tuple[Channel, ...]
    microvolts: Optional[tuple[int, int]] = None
    buck: Optional[BuckReading] = None
    tag: str = ""

    @classmethod
    def from_line(cls, line: bytes) -> "Frame":
        tag, *fields = line.rstrip(b"\r").split(b",")
        tag_text = tag.decode("ascii", errors="ignore")
        limits = BUCK_PROFILES.get(tag)
        if limits is None:
            expected_fields = {b"BOOSTDC1": 14, b"BOOSTDC2": 16}.get(tag)
        else:
            expected_fields = 26 if tag == b"BUCKCL6" else (22 if limits.voltage_loop else 20)
        if expected_fields != len(fields):
            raise ValueError("Unexpected frame prefix or field count")
        if not all(field.isdigit() for field in fields[:14]):
            raise ValueError("Fields must contain decimal digits")
        sequence, samples, *values = map(int, fields[:14])
        if sequence > 0xFFFFFFFF or samples > WINDOW_SAMPLES:
            raise ValueError("Frame counter is out of range")
        if limits is not None and limits.pwm_only and samples:
            raise ValueError("MCU-only firmware must not report ADC samples")

        channels = tuple(Channel(*values[i:i + 3]) for i in range(0, len(values), 3))
        for channel in channels:
            if not samples and (channel.total or channel.minimum or channel.maximum):
                raise ValueError("An empty window must carry zeroes")
            if not 0 <= channel.minimum <= channel.maximum <= 65535:
                raise ValueError("ADC bounds are out of range")
            if not samples * channel.minimum <= channel.total <= samples * channel.maximum:
                raise ValueError("ADC sum is inconsistent with the bounds")
        if tag == b"BOOSTDC1":
            return cls(sequence, samples, channels, tag=tag_text)

        v03, v04 = fields[14:16]
        if not all(value.removeprefix(b"-").isdigit() for value in (v03, v04)):
            raise ValueError("Voltage fields must be signed decimal integers")
        voltages = (int(v03), int(v04))
        if any(not -(2**31) <= value < 2**31 for value in voltages):
            raise ValueError("Voltage field out of range")
        if not samples and any(voltages):
            raise ValueError("An empty window must carry zero voltages")
        if tag == b"BOOSTDC2":
            return cls(sequence, samples, channels, voltages, tag=tag_text)

        if not all(field.isdigit() for field in fields[16:]):
            raise ValueError("Buck status fields must contain decimal digits")
        running, target, applied, faults = map(int, fields[16:20])
        voltage_target, voltage_reference = (
            map(int, fields[20:22]) if limits.voltage_loop else (0, 0)
        )
        fault_limit = 1 << limits.fault_count
        if running not in (0, 1) or faults >= fault_limit:
            raise ValueError("Buck run state or fault flags are out of range")
        if running:
            if (
                faults
                or not DUTY_MIN <= target <= limits.duty_max
                or not DUTY_MIN <= applied <= limits.duty_max
            ):
                raise ValueError("Running Buck status is inconsistent")
            if limits.voltage_loop:
                if limits.dual_mode and voltage_target == 0 and voltage_reference == 0:
                    pass  # Dual-mode firmware running in open-loop duty mode
                elif (
                    not VOLTAGE_TARGET_MIN <= voltage_target <= limits.voltage_target_max
                    or not 0 <= voltage_reference <= limits.voltage_target_max * 100
                ):
                    raise ValueError("Voltage loop reference is out of range")
        elif target or applied or voltage_target or voltage_reference:
            raise ValueError("An idle Buck must carry zero duty and voltage reference")
        panel = None
        if tag == b"BUCKCL6":
            mode, duty, volts, coarse = map(int, fields[22:26])
            if (mode not in (0, 1) or coarse not in (0, 1)
                    or not DUTY_MIN <= duty <= limits.duty_max
                    or not VOLTAGE_TARGET_MIN <= volts <= limits.voltage_target_max):
                raise ValueError("Invalid panel settings")
            if running and (voltage_target != (volts if mode else 0) or (not mode and target != duty)):
                raise ValueError("Panel and active control target disagree")
            panel = PanelState("closed" if mode else "open", duty, volts, bool(coarse))
        buck = BuckReading(
            bool(running), target, applied, faults, limits, voltage_target, voltage_reference, tag_text, panel
        )
        return cls(sequence, samples, channels, voltages, buck, tag=tag_text)


class SerialFrames:
    def __init__(self) -> None:
        self.tail = b""
        self.discard_until_newline = False

    def feed(self, data: bytes) -> list[Frame]:
        if self.discard_until_newline:
            _, separator, data = data.partition(b"\n")
            if not separator:
                return []
            self.discard_until_newline = False

        *lines, self.tail = (self.tail + data).split(b"\n")
        if len(self.tail) > MAX_LINE_BYTES:
            self.tail = b""
            self.discard_until_newline = True

        frames = []
        for line in lines:
            if len(line) <= MAX_LINE_BYTES:
                try:
                    frames.append(Frame.from_line(line))
                except ValueError:
                    continue
        return frames


@dataclass(frozen=True)
class VoltageScale:
    zero_code: float
    volts_per_code: float
    offset_volts: float
    label: str

    def volts(self, code: float) -> float:
        return (code - self.zero_code) * self.volts_per_code + self.offset_volts


# 03 retains the earlier J21 fit for the same board/ADC pair. Recheck on this rig.
SCALE_03 = VoltageScale(32776.7700, 4.65983567e-3, 0.007634, "参考原 J21 标定，待复核")
# 04 uses the DC divider and the 3.000 V differential ADC reference until calibrated.
SCALE_04 = VoltageScale(32768.0, 50.9 * 6.0 / 65536.0, 0.0, "按 50.9:1 分压估算，待标定")


# ---------------------------------------------------------------------------
# Visual Design System & Win32 HiDPI / DWM Integration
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
    "input_fg": "#F59E0B",
    "input_soft": "#261B0B",
    "input_fill": "#22190D",
    "input_border": "#6B4411",
    "output_fg": "#38BDF8",
    "output_soft": "#0B2233",
    "output_fill": "#0D2335",
    "output_border": "#114E73",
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
    "warn_solid": "#D97706",
    "warn_hover": "#B45309",
    "warn_press": "#92400E",
    "warn_soft": "#281D0C",
    "warn_border": "#78490F",
    "btn_bg": "#1A2334",
    "btn_hover": "#233047",
    "btn_press": "#151D2B",
    "btn_disabled_bg": "#141A26",
    "btn_disabled_fg": "#475569",
    "btn_disabled_border": "#1C2434",
    "slider_track": "#1E293B",
    "slider_thumb": "#F8FAFC",
    "slider_ring": "#38BDF8",
    "gridline": "#1B2537",
    "entry_bg": "#0D121C",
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
    "input_fg": "#C2590A",
    "input_soft": "#FFF4E8",
    "input_fill": "#FDECD6",
    "input_border": "#F2C48D",
    "output_fg": "#0274B3",
    "output_soft": "#EAF6FF",
    "output_fill": "#D7EEFF",
    "output_border": "#9BD2F5",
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
    "warn_solid": "#D97706",
    "warn_hover": "#B45309",
    "warn_press": "#92400E",
    "warn_soft": "#FEF6E7",
    "warn_border": "#F3CA7A",
    "btn_bg": "#F4F7FB",
    "btn_hover": "#E6EEF8",
    "btn_press": "#D9E4F2",
    "btn_disabled_bg": "#F1F5F9",
    "btn_disabled_fg": "#94A3B8",
    "btn_disabled_border": "#E2E8F0",
    "slider_track": "#DCE4F0",
    "slider_thumb": "#FFFFFF",
    "slider_ring": "#2563EB",
    "gridline": "#E5ECF5",
    "entry_bg": "#FFFFFF",
    "popup_bg": "#FFFFFF",
    "popup_hover": "#EEF4FC",
}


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


def _hex_to_colorref(hex_color: str) -> int:
    c = hex_color.lstrip("#")
    r, g, b = int(c[0:2], 16), int(c[2:4], 16), int(c[4:6], 16)
    return (b << 16) | (g << 8) | r


def apply_windows_titlebar_theme(root: tk.Tk, theme: dict) -> None:
    if sys.platform != "win32":
        return
    try:
        root.update_idletasks()
        hwnd = ctypes.windll.user32.GetParent(root.winfo_id())
        if not hwnd:
            hwnd = root.winfo_id()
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


def rounded_rect_points(x1: float, y1: float, x2: float, y2: float, radius: float, steps: int = 5) -> list[float]:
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


def draw_rounded_rect(
    canvas: tk.Canvas,
    x1: float,
    y1: float,
    x2: float,
    y2: float,
    radius: float,
    *,
    fill: str = "",
    outline: str = "",
    width: float = 1.0,
    tags: str = "",
) -> int:
    pts = rounded_rect_points(x1, y1, x2, y2, radius)
    return canvas.create_polygon(
        pts, fill=fill, outline=outline, width=width, smooth=False, tags=tags
    )


class FontKit:
    def __init__(self, root: tk.Tk) -> None:
        import tkinter.font as tkf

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


# ---------------------------------------------------------------------------
# Custom Precision Widgets
# ---------------------------------------------------------------------------

class ModernButton(tk.Canvas):
    """Crisp vector-drawn rounded button with hover/press/disabled states."""

    def __init__(
        self,
        parent: tk.Misc,
        text: str,
        command: Optional[Callable[[], None]],
        fonts: FontKit,
        scale: float,
        *,
        variant: str = "neutral",
        width: int = 104,
        height: int = 36,
        radius: int = 8,
        font_size: int = 10,
        bold: bool = True,
        mono: bool = False,
    ) -> None:
        self._scale = scale
        self._fonts = fonts
        self._text = text
        self._command = command
        self._variant = variant
        self._state = "normal"
        self._hovered = False
        self._pressed = False
        self._radius = max(4, round(radius * scale))
        self._font = fonts.mono_font(font_size, bold) if mono else fonts.ui_font(font_size, bold)
        self._theme = DARK_THEME
        self._parent_bg = DARK_THEME["surface"]

        w = max(24, round(width * scale))
        h = max(22, round(height * scale))
        super().__init__(
            parent, width=w, height=h, highlightthickness=0, bd=0, cursor="hand2"
        )
        self.bind("<Configure>", lambda _e: self._redraw())
        self.bind("<Enter>", self._on_enter)
        self.bind("<Leave>", self._on_leave)
        self.bind("<ButtonPress-1>", self._on_press)
        self.bind("<ButtonRelease-1>", self._on_release)

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        self._parent_bg = parent_bg
        super().configure(bg=parent_bg)
        self._redraw()

    def set_variant(self, variant: str) -> None:
        if self._variant != variant:
            self._variant = variant
            self._redraw()

    def configure(self, cnf=None, **kw):
        changed = False
        if "text" in kw:
            new_text = kw.pop("text")
            if new_text != self._text:
                self._text = new_text
                changed = True
        if "state" in kw:
            new_state = kw.pop("state")
            if new_state != self._state:
                self._state = new_state
                if new_state == "disabled":
                    self._hovered = False
                    self._pressed = False
                super().configure(cursor="arrow" if new_state == "disabled" else "hand2")
                changed = True
        if "variant" in kw:
            new_var = kw.pop("variant")
            if new_var != self._variant:
                self._variant = new_var
                changed = True
        if "command" in kw:
            self._command = kw.pop("command")
        result = super().configure(cnf, **kw) if (cnf or kw) else None
        if changed:
            self._redraw()
        return result

    config = configure

    def cget(self, key: str):
        if key == "state":
            return self._state
        if key == "text":
            return self._text
        return super().cget(key)

    def _palette(self) -> tuple[str, str, str]:
        t = self._theme
        if self._state == "disabled":
            return t["btn_disabled_bg"], t["btn_disabled_border"], t["btn_disabled_fg"]

        v = self._variant
        if v == "primary_green":
            bg = t["ok_press"] if self._pressed else (t["ok_hover"] if self._hovered else t["ok"])
            return bg, bg, "#FFFFFF"
        if v == "primary_blue":
            bg = t["accent_press"] if self._pressed else (t["accent_hover"] if self._hovered else t["accent"])
            return bg, bg, "#FFFFFF"
        if v == "danger":
            bg = (
                t["danger_press"]
                if self._pressed
                else (t["danger_hover"] if self._hovered else t["danger_solid"])
            )
            return bg, bg, "#FFFFFF"
        if v == "warning":
            bg = (
                t["warn_press"]
                if self._pressed
                else (t["warn_hover"] if self._hovered else t["warn_solid"])
            )
            return bg, bg, "#FFFFFF"
        if v == "connect":
            if self._pressed:
                return t["ok_press"], t["ok"], "#FFFFFF"
            if self._hovered:
                return t["ok"], t["ok"], "#FFFFFF"
            return t["ok_soft"], t["ok_border"], t["ok"]
        if v == "disconnect":
            if self._pressed:
                return t["danger_press"], t["danger"], "#FFFFFF"
            if self._hovered:
                return t["danger_solid"], t["danger_solid"], "#FFFFFF"
            return t["danger_soft"], t["danger_border"], t["danger"]
        if v == "chip_active":
            return t["accent_soft"], t["accent"], t["accent"]
        if v == "chip":
            bg = t["btn_press"] if self._pressed else (t["btn_hover"] if self._hovered else t["well"])
            border = t["border_strong"] if self._hovered else t["border"]
            return bg, border, t["text_secondary"]
        # neutral
        bg = t["btn_press"] if self._pressed else (t["btn_hover"] if self._hovered else t["btn_bg"])
        border = t["border_strong"] if self._hovered else t["border"]
        return bg, border, t["text"]

    def _redraw(self) -> None:
        self.delete("all")
        w = max(self.winfo_width(), int(self["width"]))
        h = max(self.winfo_height(), int(self["height"]))
        fill, border, fg = self._palette()
        draw_rounded_rect(self, 1, 1, w - 1, h - 1, self._radius, fill=fill, outline=border, width=1)
        self.create_text(w / 2, h / 2, text=self._text, fill=fg, font=self._font)

    def _on_enter(self, _event) -> None:
        if self._state != "disabled":
            self._hovered = True
            self._redraw()

    def _on_leave(self, _event) -> None:
        self._hovered = False
        self._pressed = False
        self._redraw()

    def _on_press(self, _event) -> None:
        if self._state != "disabled":
            self._pressed = True
            self._redraw()

    def _on_release(self, event) -> None:
        if self._state == "disabled":
            return
        was_pressed = self._pressed
        self._pressed = False
        self._redraw()
        if was_pressed and 0 <= event.x <= self.winfo_width() and 0 <= event.y <= self.winfo_height():
            if self._command is not None:
                self._command()


class PortSelector(tk.Canvas):
    """Custom themed serial port dropdown selector (replaces ugly OS combobox)."""

    def __init__(
        self,
        parent: tk.Misc,
        variable: tk.StringVar,
        fonts: FontKit,
        scale: float,
        *,
        width: int = 330,
        height: int = 34,
    ) -> None:
        self._var = variable
        self._fonts = fonts
        self._scale = scale
        self._values: list[str] = []
        self._state = "readonly"
        self._hovered = False
        self._popup: Optional[tk.Toplevel] = None
        self._theme = DARK_THEME
        self._parent_bg = DARK_THEME["bg"]
        self._radius = max(5, round(8 * scale))

        super().__init__(
            parent,
            width=round(width * scale),
            height=round(height * scale),
            highlightthickness=0,
            bd=0,
            cursor="hand2",
        )
        self._var.trace_add("write", lambda *_: self._redraw())
        self.bind("<Configure>", lambda _e: self._redraw())
        self.bind("<Enter>", self._on_enter)
        self.bind("<Leave>", self._on_leave)
        self.bind("<Button-1>", self._toggle_popup)

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        self._parent_bg = parent_bg
        super().configure(bg=parent_bg)
        self._close_popup()
        self._redraw()

    def configure(self, cnf=None, **kw):
        changed = False
        if "values" in kw:
            self._values = list(kw.pop("values"))
            changed = True
        if "state" in kw:
            self._state = kw.pop("state")
            if self._state == "disabled":
                self._close_popup()
                self._hovered = False
            super().configure(cursor="arrow" if self._state == "disabled" else "hand2")
            changed = True
        result = super().configure(cnf, **kw) if (cnf or kw) else None
        if changed:
            self._redraw()
        return result

    config = configure

    def cget(self, key: str):
        if key == "state":
            return self._state
        if key == "values":
            return tuple(self._values)
        return super().cget(key)

    def _redraw(self) -> None:
        self.delete("all")
        t = self._theme
        w = max(self.winfo_width(), int(self["width"]))
        h = max(self.winfo_height(), int(self["height"]))
        disabled = self._state == "disabled"
        fill = t["btn_disabled_bg"] if disabled else t["surface"]
        border = (
            t["btn_disabled_border"]
            if disabled
            else (t["border_strong"] if (self._hovered or self._popup) else t["border"])
        )
        fg = t["text_muted"] if disabled else (t["text"] if self._var.get() else t["text_muted"])

        draw_rounded_rect(self, 1, 1, w - 1, h - 1, self._radius, fill=fill, outline=border, width=1)
        label = self._var.get() or "选择 H4 串口…"
        max_chars = max(14, int((w - 36 * self._scale) / (7.2 * self._scale)))
        if len(label) > max_chars:
            label = label[: max_chars - 1] + "…"
        pad_x = round(12 * self._scale)
        self.create_text(
            pad_x, h / 2, text=label, anchor="w", fill=fg, font=self._fonts.ui_font(9)
        )
        chev_x = w - round(14 * self._scale)
        chev_y = h / 2
        d = round(3.5 * self._scale)
        self.create_line(
            chev_x - d, chev_y - d / 2, chev_x, chev_y + d / 2, chev_x + d, chev_y - d / 2,
            fill=t["text_muted"] if disabled else t["text_secondary"],
            width=max(1.5, 1.4 * self._scale),
            capstyle="round",
            joinstyle="round",
        )

    def _on_enter(self, _e) -> None:
        if self._state != "disabled":
            self._hovered = True
            self._redraw()

    def _on_leave(self, _e) -> None:
        self._hovered = False
        self._redraw()

    def _toggle_popup(self, _e=None) -> None:
        if self._state == "disabled":
            return
        if self._popup is not None:
            self._close_popup()
            return
        if not self._values:
            return

        t = self._theme
        popup = tk.Toplevel(self)
        popup.withdraw()
        popup.overrideredirect(True)
        popup.configure(bg=t["border_strong"])

        inner = tk.Frame(popup, bg=t["popup_bg"], padx=4, pady=4)
        inner.pack(fill="both", expand=True, padx=1, pady=1)

        current = self._var.get()
        for val in self._values:
            is_sel = val == current
            row = tk.Label(
                inner,
                text=val,
                anchor="w",
                padx=round(10 * self._scale),
                pady=round(6 * self._scale),
                bg=t["accent_soft"] if is_sel else t["popup_bg"],
                fg=t["accent"] if is_sel else t["text"],
                font=self._fonts.ui_font(9, bold=is_sel),
                cursor="hand2",
            )
            row.pack(fill="x")
            row.bind("<Enter>", lambda _e, r=row: r.configure(bg=t["popup_hover"]))
            row.bind(
                "<Leave>",
                lambda _e, r=row, sel=is_sel: r.configure(
                    bg=t["accent_soft"] if sel else t["popup_bg"]
                ),
            )
            row.bind("<Button-1>", lambda _e, v=val: self._select(v))

        x = self.winfo_rootx()
        y = self.winfo_rooty() + self.winfo_height() + round(4 * self._scale)
        popup.update_idletasks()
        pop_w = max(self.winfo_width(), popup.winfo_reqwidth())
        pop_h = popup.winfo_reqheight()
        popup.geometry(f"{pop_w}x{pop_h}+{x}+{y}")
        popup.deiconify()
        popup.focus_set()
        popup.bind("<FocusOut>", lambda _e: self.after(10, self._close_popup))
        popup.bind("<Escape>", lambda _e: self._close_popup())
        self._popup = popup
        self._redraw()

    def _select(self, value: str) -> None:
        self._var.set(value)
        self._close_popup()

    def _close_popup(self) -> None:
        if self._popup is not None:
            try:
                self._popup.destroy()
            except tk.TclError:
                pass
            self._popup = None
            self._redraw()


class ModeSwitch(tk.Canvas):
    """Crisp vector-drawn two-segment mode toggle (Open-Loop Duty | Closed-Loop Voltage)."""

    def __init__(
        self,
        parent: tk.Misc,
        fonts: FontKit,
        scale: float,
        on_change: Callable[[str], None],
        *,
        width: int = 184,
        height: int = 28,
    ) -> None:
        self._fonts = fonts
        self._scale = scale
        self._on_change = on_change
        self._mode = "closed"  # "open" | "closed"
        self._state = "normal"
        self._hover_seg: Optional[str] = None
        self._theme = DARK_THEME
        self._radius = max(5, round(7 * scale))

        super().__init__(
            parent,
            width=round(width * scale),
            height=round(height * scale),
            highlightthickness=0,
            bd=0,
            cursor="hand2",
        )
        self.bind("<Configure>", lambda _e: self._redraw())
        self.bind("<Motion>", self._on_motion)
        self.bind("<Leave>", self._on_leave)
        self.bind("<ButtonRelease-1>", self._on_click)

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        super().configure(bg=parent_bg)
        self._redraw()

    def set_mode(self, mode: str) -> None:
        if mode in ("open", "closed") and mode != self._mode:
            self._mode = mode
            self._redraw()

    def get_mode(self) -> str:
        return self._mode

    def configure(self, cnf=None, **kw):
        changed = False
        if "state" in kw:
            new_state = kw.pop("state")
            if new_state != self._state:
                self._state = new_state
                if new_state == "disabled":
                    self._hover_seg = None
                super().configure(cursor="arrow" if new_state == "disabled" else "hand2")
                changed = True
        result = super().configure(cnf, **kw) if (cnf or kw) else None
        if changed:
            self._redraw()
        return result

    config = configure

    def cget(self, key: str):
        if key == "state":
            return self._state
        return super().cget(key)

    def _segment_at(self, x: float) -> str:
        w = max(self.winfo_width(), int(self["width"]))
        return "open" if x < w / 2.0 else "closed"

    def _redraw(self) -> None:
        self.delete("all")
        t = self._theme
        w = max(self.winfo_width(), int(self["width"]))
        h = max(self.winfo_height(), int(self["height"]))
        disabled = self._state == "disabled"
        pad = max(2, round(2.5 * self._scale))
        mid = w / 2.0

        # Outer recessed track
        draw_rounded_rect(
            self, 1, 1, w - 1, h - 1, self._radius,
            fill=t["well"], outline=t["btn_disabled_border"] if disabled else t["border"], width=1,
        )

        # Active pill highlight
        is_open = self._mode == "open"
        ax1 = pad if is_open else mid + 1
        ax2 = mid - 1 if is_open else w - pad
        if disabled:
            pill_fill = t["btn_disabled_bg"]
            pill_border = t["border"]
            active_fg = t["text_secondary"]
            inactive_fg = t["btn_disabled_fg"]
        else:
            pill_fill = t["input_soft"] if is_open else t["output_soft"]
            pill_border = t["input_border"] if is_open else t["output_border"]
            active_fg = t["input_fg"] if is_open else t["output_fg"]
            inactive_fg = t["text_secondary"]

        draw_rounded_rect(
            self, ax1, pad, ax2, h - pad, max(3, self._radius - 2),
            fill=pill_fill, outline=pill_border, width=1,
        )

        # Hover tint on inactive segment
        if not disabled and self._hover_seg is not None and self._hover_seg != self._mode:
            hx1 = pad if self._hover_seg == "open" else mid + 1
            hx2 = mid - 1 if self._hover_seg == "open" else w - pad
            draw_rounded_rect(
                self, hx1, pad, hx2, h - pad, max(3, self._radius - 2),
                fill=t["btn_hover"], outline="",
            )

        self.create_text(
            w * 0.25, h / 2.0, text="开环占空比",
            fill=active_fg if is_open else inactive_fg,
            font=self._fonts.ui_font(8, bold=is_open),
        )
        self.create_text(
            w * 0.75, h / 2.0, text="闭环稳压",
            fill=active_fg if not is_open else inactive_fg,
            font=self._fonts.ui_font(8, bold=not is_open),
        )

    def _on_motion(self, event) -> None:
        if self._state == "disabled":
            return
        seg = self._segment_at(event.x)
        if seg != self._hover_seg:
            self._hover_seg = seg
            self._redraw()

    def _on_leave(self, _e) -> None:
        if self._hover_seg is not None:
            self._hover_seg = None
            self._redraw()

    def _on_click(self, event) -> None:
        if self._state == "disabled":
            return
        if 0 <= event.x <= self.winfo_width() and 0 <= event.y <= self.winfo_height():
            target = self._segment_at(event.x)
            if target != self._mode:
                self._mode = target
                self._redraw()
                self._on_change(target)


class PrecisionSlider(tk.Canvas):
    """Sleek modern horizontal slider with active fill, ticks, glow thumb, and wheel fine-tune."""

    wheel_step = 1

    def __init__(
        self,
        parent: tk.Misc,
        variable: tk.IntVar,
        fonts: FontKit,
        scale: float,
        *,
        from_: int = VOLTAGE_TARGET_MIN,
        to: int = DEFAULT_VOLTAGE_TARGET,
        accent_key: str = "accent",
        soft_key: str = "accent_soft",
    ) -> None:
        self._var = variable
        self._fonts = fonts
        self._scale = scale
        self._from = from_
        self._to = to
        self._accent_key = accent_key
        self._soft_key = soft_key
        self._state = "normal"
        self._hovered = False
        self._dragging = False
        self._theme = DARK_THEME
        self._parent_bg = DARK_THEME["surface"]

        super().__init__(
            parent,
            height=round(36 * scale),
            highlightthickness=0,
            bd=0,
            cursor="hand2",
        )
        self._var.trace_add("write", lambda *_: self._redraw())
        self.bind("<Configure>", lambda _e: self._redraw())
        self.bind("<Enter>", self._on_enter)
        self.bind("<Leave>", self._on_leave)
        self.bind("<ButtonPress-1>", self._on_press)
        self.bind("<B1-Motion>", self._on_drag)
        self.bind("<ButtonRelease-1>", self._on_release)
        self.bind("<MouseWheel>", self._on_wheel)

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        self._parent_bg = parent_bg
        super().configure(bg=parent_bg)
        self._redraw()

    def configure(self, cnf=None, **kw):
        changed = False
        if "from_" in kw:
            self._from = int(kw.pop("from_"))
            changed = True
        if "to" in kw:
            self._to = int(kw.pop("to"))
            changed = True
        if "state" in kw:
            self._state = kw.pop("state")
            if self._state == "disabled":
                self._hovered = False
                self._dragging = False
            super().configure(cursor="arrow" if self._state == "disabled" else "hand2")
            changed = True
        result = super().configure(cnf, **kw) if (cnf or kw) else None
        if changed:
            self._redraw()
        return result

    config = configure

    def cget(self, key: str):
        if key == "to":
            return self._to
        if key == "from_":
            return self._from
        if key == "state":
            return self._state
        return super().cget(key)

    def _track_bounds(self) -> tuple[float, float, float]:
        w = max(self.winfo_width(), 120)
        pad = round(14 * self._scale)
        y = round(14 * self._scale)
        return float(pad), float(w - pad), float(y)

    def _x_to_val(self, x: float) -> int:
        x1, x2, _ = self._track_bounds()
        if x2 <= x1 or self._to <= self._from:
            return self._from
        frac = max(0.0, min(1.0, (x - x1) / (x2 - x1)))
        return int(round(self._from + frac * (self._to - self._from)))

    def _redraw(self) -> None:
        self.delete("all")
        t = self._theme
        x1, x2, cy = self._track_bounds()
        span = max(1, self._to - self._from)
        val = max(self._from, min(self._to, self._var.get()))
        frac = (val - self._from) / span if self._to > self._from else 0.0
        tx = x1 + frac * (x2 - x1)

        disabled = self._state == "disabled"
        track_h = max(4.0, 6.0 * self._scale)
        r = track_h / 2.0

        # Background track
        draw_rounded_rect(
            self, x1, cy - r, x2, cy + r, r, fill=t["slider_track"], outline=""
        )

        # Active fill
        accent_col = t[self._accent_key]
        fill_col = t["text_muted"] if disabled else accent_col
        if tx > x1 + r:
            draw_rounded_rect(
                self, x1, cy - r, tx, cy + r, r, fill=fill_col, outline=""
            )

        # Subtle ticks below track
        tick_y1 = cy + round(9 * self._scale)
        tick_y2 = tick_y1 + round(4 * self._scale)
        for i in range(5):
            px_tick = x1 + (x2 - x1) * (i / 4.0)
            self.create_line(
                px_tick, tick_y1, px_tick, tick_y2,
                fill=t["border_strong"] if not disabled else t["border"],
                width=1,
            )

        # Thumb halo on hover/drag
        thumb_r = round((8.5 if (self._hovered or self._dragging) else 7.5) * self._scale)
        if not disabled and (self._hovered or self._dragging):
            halo_r = thumb_r + round(4.5 * self._scale)
            self.create_oval(
                tx - halo_r, cy - halo_r, tx + halo_r, cy + halo_r,
                fill=t[self._soft_key], outline="",
            )

        # Thumb knob
        ring_col = t["btn_disabled_fg"] if disabled else accent_col
        knob_fill = t["btn_disabled_bg"] if disabled else t["slider_thumb"]
        self.create_oval(
            tx - thumb_r, cy - thumb_r, tx + thumb_r, cy + thumb_r,
            fill=knob_fill, outline=ring_col, width=max(2.0, 2.2 * self._scale),
        )

    def _on_enter(self, _e) -> None:
        if self._state != "disabled":
            self._hovered = True
            self._redraw()

    def _on_leave(self, _e) -> None:
        self._hovered = False
        self._redraw()

    def _on_press(self, event) -> None:
        if self._state == "disabled":
            return
        self._dragging = True
        self._var.set(self._x_to_val(event.x))
        self._redraw()

    def _on_drag(self, event) -> None:
        if self._state == "disabled" or not self._dragging:
            return
        self._var.set(self._x_to_val(event.x))

    def _on_release(self, _event) -> None:
        if self._dragging:
            self._dragging = False
            self._redraw()

    def _on_wheel(self, event) -> None:
        if self._state == "disabled" or self._to <= self._from:
            return
        step = self.wheel_step if event.delta > 0 else -self.wheel_step
        new_val = max(self._from, min(self._to, self._var.get() + step))
        self._var.set(new_val)


class SparklineChart(tk.Canvas):
    """Real-time anti-clutter mini voltage trend chart with optional target reference line."""

    def __init__(
        self,
        parent: tk.Misc,
        fonts: FontKit,
        scale: float,
        *,
        accent_key: str,
        fill_key: str,
        height: int = 62,
    ) -> None:
        self._fonts = fonts
        self._scale = scale
        self._accent_key = accent_key
        self._fill_key = fill_key
        self._theme = DARK_THEME
        self._data: deque[float] = deque(maxlen=SPARKLINE_POINTS)
        self._target_line: Optional[float] = None
        super().__init__(
            parent, height=round(height * scale), highlightthickness=0, bd=0
        )
        self.bind("<Configure>", lambda _e: self._redraw())

    def set_theme(self, theme: dict) -> None:
        self._theme = theme
        super().configure(bg=theme["well"])
        self._redraw()

    def push(self, value: float, target: Optional[float] = None) -> None:
        self._data.append(value)
        self._target_line = target
        self._redraw()

    def clear(self) -> None:
        self._data.clear()
        self._target_line = None
        self._redraw()

    def _redraw(self) -> None:
        self.delete("all")
        t = self._theme
        w = max(self.winfo_width(), 160)
        h = max(self.winfo_height(), round(50 * self._scale))

        draw_rounded_rect(
            self, 1, 1, w - 1, h - 1, round(6 * self._scale),
            fill=t["well"], outline=t["border"], width=1,
        )

        pad_l = round(8 * self._scale)
        pad_r = round(50 * self._scale)
        pad_t = round(8 * self._scale)
        pad_b = round(8 * self._scale)
        plot_w = max(20, w - pad_l - pad_r)
        plot_h = max(16, h - pad_t - pad_b)

        # Subtle horizontal gridlines
        for frac in (0.25, 0.5, 0.75):
            gy = pad_t + plot_h * frac
            self.create_line(
                pad_l, gy, pad_l + plot_w, gy,
                fill=t["gridline"], dash=(2, 4), width=1,
            )

        if len(self._data) < 2:
            self.create_text(
                w / 2, h / 2, text="等待趋势采样…",
                fill=t["text_muted"], font=self._fonts.ui_font(8),
            )
            return

        values = list(self._data)
        v_min = min(values)
        v_max = max(values)
        if self._target_line is not None:
            v_min = min(v_min, self._target_line)
            v_max = max(v_max, self._target_line)

        span = v_max - v_min
        if span < 0.4:
            mid = (v_min + v_max) / 2.0
            v_min = mid - 0.25
            v_max = mid + 0.25
        else:
            margin = span * 0.12
            v_min -= margin
            v_max += margin
        if min(values) >= -0.05 and (self._target_line is None or self._target_line >= 0.0):
            v_min = max(0.0, v_min)
        denom = max(1e-6, v_max - v_min)

        def to_y(v: float) -> float:
            return pad_t + plot_h * (1.0 - (v - v_min) / denom)

        # Optional target reference line (dashed)
        if self._target_line is not None:
            ty = to_y(self._target_line)
            self.create_line(
                pad_l, ty, pad_l + plot_w, ty,
                fill=t["ok"], dash=(4, 3), width=1,
            )

        n = len(values)
        step_x = plot_w / max(1, SPARKLINE_POINTS - 1)
        start_x = pad_l + (SPARKLINE_POINTS - n) * step_x
        coords: list[float] = []
        for idx, val in enumerate(values):
            coords.extend((start_x + idx * step_x, to_y(val)))

        # Shaded fill polygon beneath line
        base_y = pad_t + plot_h
        poly = [coords[0], base_y] + coords + [coords[-2], base_y]
        self.create_polygon(poly, fill=t[self._fill_key], outline="")

        # Crisp signal trace
        line_col = t[self._accent_key]
        self.create_line(
            *coords, fill=line_col, width=max(1.6, 1.8 * self._scale),
            capstyle="round", joinstyle="round",
        )

        # Live glowing tip dot
        lx, ly = coords[-2], coords[-1]
        dr = round(3.2 * self._scale)
        self.create_oval(lx - dr, ly - dr, lx + dr, ly + dr, fill=line_col, outline=t["well"], width=1)

        # Min / Max axis labels on right
        axis_x = w - round(6 * self._scale)
        self.create_text(
            axis_x, pad_t + round(4 * self._scale),
            text=f"{v_max:.1f}V", anchor="e",
            fill=t["text_muted"], font=self._fonts.mono_font(7),
        )
        self.create_text(
            axis_x, pad_t + plot_h - round(3 * self._scale),
            text=f"{v_min:.1f}V", anchor="e",
            fill=t["text_muted"], font=self._fonts.mono_font(7),
        )


class DutyBar(tk.Canvas):
    """Compact horizontal meter bar for duty cycle readbacks."""

    def __init__(self, parent: tk.Misc, scale: float, *, height: int = 6) -> None:
        self._scale = scale
        self._theme = DARK_THEME
        self._ratio = 0.0
        self._warn = False
        super().__init__(parent, height=round(height * scale), highlightthickness=0, bd=0)
        self.bind("<Configure>", lambda _e: self._redraw())

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        super().configure(bg=parent_bg)
        self._redraw()

    def set_ratio(self, ratio: float, *, warn: bool = False) -> None:
        self._ratio = max(0.0, min(1.0, ratio))
        self._warn = warn
        self._redraw()

    def _redraw(self) -> None:
        self.delete("all")
        t = self._theme
        w = max(self.winfo_width(), 40)
        h = max(self.winfo_height(), 4)
        r = h / 2.0
        draw_rounded_rect(self, 0, 0, w, h, r, fill=t["slider_track"], outline="")
        if self._ratio > 0.005:
            fw = max(h, w * self._ratio)
            col = t["warn"] if self._warn else t["accent"]
            draw_rounded_rect(self, 0, 0, fw, h, r, fill=col, outline="")


# ---------------------------------------------------------------------------
# Hero Channel Card (Input 03 / Output 04)
# ---------------------------------------------------------------------------

class BoardPanel(tk.Frame):
    """Precision telemetry card for one sampling board (03 Input / 04 Output)."""

    def __init__(
        self,
        parent: tk.Misc,
        badge: str,
        title: str,
        subtitle: str,
        scale: VoltageScale,
        accent_key: str,
        soft_key: str,
        fill_key: str,
        border_key: str,
        fonts: FontKit,
        dpi_scale: float,
        current_zero: float = 32768.0,
        current_sign: float = 1.0,
    ) -> None:
        super().__init__(parent, highlightthickness=1, bd=0)
        self.scale = scale
        self.current_zero = current_zero
        self.current_sign = current_sign
        self._accent_key = accent_key
        self._soft_key = soft_key
        self._fill_key = fill_key
        self._border_key = border_key
        self._fonts = fonts
        self._dpi = dpi_scale

        self.voltage = tk.StringVar(self, "— V")
        self.voltage_num = tk.StringVar(self, "—")
        self.current = tk.StringVar(self, "— A")
        self.power = tk.StringVar(self, "— W")
        self.calibration = tk.StringVar(self, "等待采样")
        self.last_volts: Optional[float] = None
        self.last_amps: Optional[float] = None
        self.last_watts: Optional[float] = None

        # Top colored accent bar
        self._accent_strip = tk.Frame(self, height=max(3, round(3 * dpi_scale)))
        self._accent_strip.pack(fill="x", side="top")

        self._inner = tk.Frame(
            self, padx=round(16 * dpi_scale), pady=round(12 * dpi_scale)
        )
        self._inner.pack(fill="both", expand=True)

        # Header row: badge + title + calibration pill
        self._hdr = tk.Frame(self._inner)
        self._hdr.pack(fill="x")

        self._badge_lbl = tk.Label(
            self._hdr,
            text=badge,
            font=fonts.mono_font(8, bold=True),
            padx=round(7 * dpi_scale),
            pady=round(2 * dpi_scale),
        )
        self._badge_lbl.pack(side="left")

        self._title_lbl = tk.Label(
            self._hdr,
            text=f"  {title}",
            font=fonts.ui_font(10, bold=True),
        )
        self._title_lbl.pack(side="left")

        self._sub_lbl = tk.Label(
            self._hdr,
            text=f"  {subtitle}",
            font=fonts.mono_font(8),
        )
        self._sub_lbl.pack(side="left")

        self._cal_lbl = tk.Label(
            self._hdr,
            textvariable=self.calibration,
            font=fonts.ui_font(8),
            padx=round(7 * dpi_scale),
            pady=round(2 * dpi_scale),
        )
        self._cal_lbl.pack(side="right")

        # Hero voltage display
        self._hero_row = tk.Frame(self._inner)
        self._hero_row.pack(fill="x", pady=(round(8 * dpi_scale), round(4 * dpi_scale)))

        self._volt_lbl = tk.Label(
            self._hero_row,
            textvariable=self.voltage_num,
            font=fonts.mono_font(36, bold=True),
            anchor="w",
        )
        self._volt_lbl.pack(side="left")

        self._unit_lbl = tk.Label(
            self._hero_row,
            text=" V",
            font=fonts.tech_font(17, bold=False),
            anchor="sw",
        )
        self._unit_lbl.pack(side="left", pady=(round(15 * dpi_scale), 0))

        # Sparkline trend chart
        self.sparkline = SparklineChart(
            self._inner, fonts, dpi_scale, accent_key=accent_key, fill_key=fill_key, height=58
        )
        self.sparkline.pack(fill="x", pady=(round(3 * dpi_scale), round(10 * dpi_scale)))

        # Bottom 2-column sub-metric tiles (Current + Power)
        self._metrics = tk.Frame(self._inner)
        self._metrics.pack(fill="x")
        self._metrics.columnconfigure(0, weight=1, uniform="m")
        self._metrics.columnconfigure(1, weight=1, uniform="m")

        self._sub_tiles: list[tuple[tk.Frame, tk.Label, tk.Label]] = []
        for col, (caption, var) in enumerate((("电流估算", self.current), ("功率估算", self.power))):
            pad = (0, round(6 * dpi_scale)) if col == 0 else (round(6 * dpi_scale), 0)
            tile = tk.Frame(
                self._metrics,
                highlightthickness=1,
                bd=0,
                padx=round(12 * dpi_scale),
                pady=round(8 * dpi_scale),
            )
            tile.grid(row=0, column=col, sticky="ew", padx=pad)
            cap_lbl = tk.Label(tile, text=caption, font=fonts.ui_font(8), anchor="w")
            cap_lbl.pack(fill="x")
            val_lbl = tk.Label(
                tile, textvariable=var, font=fonts.mono_font(16, bold=True), anchor="w"
            )
            val_lbl.pack(fill="x", pady=(round(2 * dpi_scale), 0))
            self._sub_tiles.append((tile, cap_lbl, val_lbl))

    def set_theme(self, theme: dict) -> None:
        surf = theme["surface"]
        accent = theme[self._accent_key]
        soft = theme[self._soft_key]
        self.configure(bg=surf, highlightbackground=theme["border"], highlightcolor=theme["border"])
        self._accent_strip.configure(bg=accent)
        self._inner.configure(bg=surf)
        self._hdr.configure(bg=surf)
        self._hero_row.configure(bg=surf)
        self._metrics.configure(bg=surf)

        self._badge_lbl.configure(bg=soft, fg=accent)
        self._title_lbl.configure(bg=surf, fg=theme["text"])
        self._sub_lbl.configure(bg=surf, fg=theme["text_muted"])
        self._cal_lbl.configure(bg=theme["well"], fg=theme["text_secondary"])
        self._volt_lbl.configure(bg=surf, fg=accent)
        self._unit_lbl.configure(bg=surf, fg=theme["text_secondary"])

        self.sparkline.set_theme(theme)
        for tile, cap_lbl, val_lbl in self._sub_tiles:
            tile.configure(
                bg=theme["well"],
                highlightbackground=theme["border"],
                highlightcolor=theme["border"],
            )
            cap_lbl.configure(bg=theme["well"], fg=theme["text_muted"])
            val_lbl.configure(bg=theme["well"], fg=theme["text"])

    def update_reading(
        self,
        voltage: Channel,
        current: Channel,
        samples: int,
        microvolts: Optional[int] = None,
        *,
        buck_mode: bool = False,
        target_voltage: Optional[float] = None,
    ) -> float:
        mean = voltage.mean(samples)
        if microvolts is None:
            volts = self.scale.volts(mean)
            self.calibration.set(self.scale.label)
        else:
            volts = microvolts / 1_000_000
            self.calibration.set("沿用 01 标定")
        self.last_volts = volts
        self.voltage_num.set(f"{volts:6.3f}".strip())
        self.voltage.set(f"{volts:.3f} V")
        self.sparkline.push(volts, target=target_voltage)
        if buck_mode:
            # Nominal differential ADC span of 6 V and AMC1301 × shunt gain of 0.205 V/A.
            amps = self.current_sign * (current.mean(samples) - self.current_zero) * (6.0 / 65536.0) / 0.205
            watts = volts * amps
            self.last_amps = amps
            self.last_watts = watts
            self.current.set(f"{amps:+.3f} A")
            self.power.set(f"{watts:+.3f} W")
        else:
            self.last_amps = None
            self.last_watts = None
            self.current.set("— A")
            self.power.set("— W")
        return volts

    def clear_reading(self) -> None:
        self.last_volts = None
        self.last_amps = None
        self.last_watts = None
        self.voltage_num.set("—")
        self.voltage.set("— V")
        self.current.set("— A")
        self.power.set("— W")
        self.calibration.set("等待采样")
        self.sparkline.clear()


# ---------------------------------------------------------------------------
# Main Precision Instrument Application
# ---------------------------------------------------------------------------

class Monitor:
    def __init__(self, root: tk.Tk, *, theme_name: str = "dark") -> None:
        self.root = root
        self.port = None
        self.ports: dict[str, str] = {}
        self.decoder = SerialFrames()
        self.last_frame_time: Optional[float] = None
        self.latest_buck: Optional[BuckReading] = None
        self.latest_tag: str = ""
        self.input_voltage: Optional[float] = None
        self.full_window = False
        self.requested_run_at: Optional[float] = None
        self.last_keepalive = 0.0
        self._rx_blink = False
        self._active_fault_key: Optional[int] = None
        self.control_mode = "open"
        self.step_coarse = False
        self._loading_panel = False
        self._edited_at: Optional[float] = None
        self._sent_at: Optional[float] = None
        self._sent_value: Optional[int] = None
        self._mode_sent_at: Optional[float] = None
        self._syncing_duty = False

        self._dpi = max(1.0, min(2.0, root.winfo_fpixels("1i") / 96.0))
        self._fonts = FontKit(root)
        self._theme = DARK_THEME if theme_name == "dark" else LIGHT_THEME

        # Tk state variables (kept compatible with existing tests & inspection)
        self.port_choice = tk.StringVar(root)
        self.status = tk.StringVar(root, "串口未连接")
        self.summary = tk.StringVar(root, "窗口 —")
        self.samples_badge = tk.StringVar(root, "— / 1000")
        self.difference = tk.StringVar(root, "—")
        self.efficiency = tk.StringVar(root, "—")
        self.duty = tk.StringVar(root, "50.0")
        self.duty_request = tk.IntVar(root, 500)
        self.duty_range = tk.StringVar(root, "当前可调 5.0–80.0%")
        self.duty.trace_add("write", self._on_duty_text_change)
        self.duty_request.trace_add("write", self._on_duty_slider_change)
        self.voltage_request = tk.IntVar(root, DEFAULT_VOLTAGE_TARGET)
        self.voltage_setpoint = tk.StringVar(root, f"{DEFAULT_VOLTAGE_TARGET / 10:.1f} V")
        self.voltage_request.trace_add("write", self.update_voltage_setpoint)
        self.voltage_range = tk.StringVar(root, "等待有效输入电压")
        self.buck_status = tk.StringVar(root, "Buck · 等待固件状态")
        self.duty_label = tk.StringVar(root, "目标占空比")
        self.mcu_target = tk.StringVar(root, "—")
        self.mcu_applied = tk.StringVar(root, "—")
        self.voltage_readback = tk.StringVar(root, "—")
        self.voltage_label = tk.StringVar(root, "按待设值估算 Vout")
        self.buck_config = tk.StringVar(root, "PWM 100 kHz · 死区 500 ns")
        self.mode_title = tk.StringVar(root, "Buck 控制器")
        self.firmware_badge = tk.StringVar(root, "OFFLINE")

        root.title("演示 · MCU-27-02 H4 · Buck 双模控制与双路采样")
        self._set_window_icon()
        root.minsize(self._px(940), self._px(760))
        root.geometry(f"{self._px(980)}x{self._px(785)}")
        root.protocol("WM_DELETE_WINDOW", self.close)

        self._build_layout()
        self._apply_theme()
        self.update_buck_controls()
        self.refresh_ports()
        root.after(40, self.poll_serial)

    def _px(self, value: float) -> int:
        return max(1, round(value * self._dpi))

    def _set_window_icon(self) -> None:
        """Create a crisp programmatic instrument app icon (replaces default Tk feather)."""
        try:
            size = 32
            img = tk.PhotoImage(width=size, height=size)
            bg = "#0F172A"
            border = "#334155"
            amber = "#F59E0B"
            cyan = "#38BDF8"
            rows = []
            for y in range(size):
                row = []
                for x in range(size):
                    # Rounded square mask
                    dx = max(4 - x, 0, x - (size - 5))
                    dy = max(4 - y, 0, y - (size - 5))
                    dist = math.hypot(dx, dy)
                    if dist > 4.6:
                        row.append(bg)
                    elif dist > 3.6:
                        row.append(border)
                    else:
                        row.append(bg)
                rows.append("{" + " ".join(row) + "}")
            img.put(" ".join(rows))
            # Draw stylized Buck step-down waveform: high amber bar -> step -> lower cyan bar
            for y in range(9, 13):
                for x in range(6, 16):
                    img.put(amber, (x, y))
            for y in range(11, 22):
                for x in range(15, 18):
                    img.put(cyan, (x, y))
            for y in range(19, 23):
                for x in range(16, 26):
                    img.put(cyan, (x, y))
            self._app_icon = img
            self.root.iconphoto(True, img)
        except tk.TclError:
            pass

    # -- UI Construction ----------------------------------------------------

    def _build_layout(self) -> None:
        self._body = tk.Frame(self.root, padx=self._px(18), pady=self._px(14))
        self._body.pack(fill="both", expand=True)
        self._body.columnconfigure(0, weight=1, uniform="col")
        self._body.columnconfigure(1, weight=1, uniform="col")

        # 1. Top Command Header Bar
        self._header = tk.Frame(self._body)
        self._header.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(0, self._px(9)))

        # Left brand & firmware badge
        self._brand = tk.Frame(self._header)
        self._brand.pack(side="left")

        self._brand_title = tk.Label(
            self._brand, text="MCU-27 · BUCK", font=self._fonts.tech_font(15, bold=True)
        )
        self._brand_title.pack(side="left")

        self._fw_pill = tk.Label(
            self._brand,
            textvariable=self.firmware_badge,
            font=self._fonts.mono_font(8, bold=True),
            padx=self._px(8),
            pady=self._px(2),
        )
        self._fw_pill.pack(side="left", padx=(self._px(10), 0))

        # Right serial + theme controls
        self._serial_bar = tk.Frame(self._header)
        self._serial_bar.pack(side="right")

        self._baud_lbl = tk.Label(
            self._serial_bar, text="115200·8N1", font=self._fonts.mono_font(8)
        )
        self._baud_lbl.pack(side="left", padx=(0, self._px(10)))

        self.chooser = PortSelector(
            self._serial_bar, self.port_choice, self._fonts, self._dpi, width=290, height=32
        )
        self.chooser.pack(side="left", padx=(0, self._px(6)))

        self.refresh_button = ModernButton(
            self._serial_bar, "↻ 刷新", self.refresh_ports, self._fonts, self._dpi,
            variant="neutral", width=72, height=32, font_size=9, bold=False,
        )
        self.refresh_button.pack(side="left", padx=(0, self._px(6)))

        self.connect_button = ModernButton(
            self._serial_bar, "连接", self.toggle_connection, self._fonts, self._dpi,
            variant="connect", width=74, height=32, font_size=9, bold=True,
        )
        self.connect_button.pack(side="left", padx=(0, self._px(8)))

        self._theme_button = ModernButton(
            self._serial_bar, "☀ 浅色", self.toggle_theme, self._fonts, self._dpi,
            variant="neutral", width=70, height=32, font_size=9, bold=False,
        )
        self._theme_button.pack(side="left")

        # 2. Sub-header live link status strip
        self._status_bar = tk.Frame(
            self._body, highlightthickness=1, bd=0, padx=self._px(14), pady=self._px(6)
        )
        self._status_bar.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(0, self._px(10)))

        self._link_dot = tk.Canvas(
            self._status_bar, width=self._px(10), height=self._px(10), highlightthickness=0, bd=0
        )
        self._link_dot.pack(side="left", padx=(0, self._px(8)))

        self._status_lbl = tk.Label(
            self._status_bar, textvariable=self.status, font=self._fonts.ui_font(9, bold=True)
        )
        self._status_lbl.pack(side="left")

        self._samples_lbl = tk.Label(
            self._status_bar,
            textvariable=self.samples_badge,
            font=self._fonts.mono_font(8, bold=True),
            padx=self._px(8),
            pady=self._px(2),
        )
        self._samples_lbl.pack(side="right")

        self._summary_lbl = tk.Label(
            self._status_bar, textvariable=self.summary, font=self._fonts.mono_font(8)
        )
        self._summary_lbl.pack(side="right", padx=(0, self._px(10)))

        # 3. Hero Telemetry Cards (Input 03 + Output 04)
        self.board_03 = BoardPanel(
            self._body,
            "IN · 03",
            "输入侧",
            "ADC4 / ADC10 · CN17/22",
            SCALE_03,
            "input_fg",
            "input_soft",
            "input_fill",
            "input_border",
            self._fonts,
            self._dpi,
            current_zero=32733.435,
            current_sign=-1.0,
        )
        self.board_04 = BoardPanel(
            self._body,
            "OUT · 04",
            "输出侧",
            "ADC8 / ADC9 · CN14/18",
            SCALE_04,
            "output_fg",
            "output_soft",
            "output_fill",
            "output_border",
            self._fonts,
            self._dpi,
            current_zero=32735.252,
        )
        self.board_03.grid(row=2, column=0, sticky="nsew", padx=(0, self._px(7)))
        self.board_04.grid(row=2, column=1, sticky="nsew", padx=(self._px(7), 0))

        # 4. Derived Bridge Telemetry Strip (Delta V + Efficiency)
        self._bridge = tk.Frame(
            self._body, highlightthickness=1, bd=0, padx=self._px(16), pady=self._px(7)
        )
        self._bridge.grid(row=3, column=0, columnspan=2, sticky="ew", pady=(self._px(10), self._px(10)))

        self._bridge_items: list[tuple[tk.Label, tk.Label]] = []
        for idx, (cap, var) in enumerate((
            ("输入/输出压差 ΔV (03 − 04)", self.difference),
            ("实时估算效率 η (Pout / Pin)", self.efficiency),
        )):
            side = "left" if idx == 0 else "right"
            grp = tk.Frame(self._bridge)
            grp.pack(side=side)
            c_lbl = tk.Label(grp, text=cap + "  ", font=self._fonts.ui_font(9))
            c_lbl.pack(side="left")
            v_lbl = tk.Label(grp, textvariable=var, font=self._fonts.mono_font(10, bold=True))
            v_lbl.pack(side="left")
            self._bridge_items.append((c_lbl, v_lbl))

        # 5. Buck Control Deck Card
        self.buck_controls = tk.Frame(self._body, highlightthickness=1, bd=0)
        self.buck_controls.grid(row=4, column=0, columnspan=2, sticky="nsew")
        self._body.rowconfigure(4, weight=1)

        self._ctrl_inner = tk.Frame(
            self.buck_controls, padx=self._px(16), pady=self._px(12)
        )
        self._ctrl_inner.pack(fill="both", expand=True)

        # Control Header Row: Mode Title + Segmented Mode Switch + Config + State Pill
        self._ctrl_hdr = tk.Frame(self._ctrl_inner)
        self._ctrl_hdr.pack(fill="x")

        self._mode_lbl = tk.Label(
            self._ctrl_hdr, textvariable=self.mode_title, font=self._fonts.ui_font(11, bold=True)
        )
        self._mode_lbl.pack(side="left")

        self.mode_switch = ModeSwitch(
            self._ctrl_hdr, self._fonts, self._dpi, self.set_control_mode, width=164, height=28
        )
        self.mode_switch.pack(side="left", padx=(self._px(12), 0))

        self._step_btn = ModernButton(
            self._ctrl_hdr, "步进", self.toggle_step, self._fonts, self._dpi,
            variant="neutral", width=94, height=28, radius=6, font_size=9,
        )
        self._step_btn.pack(side="left", padx=(self._px(10), 0))

        self._cfg_lbl = tk.Label(
            self._ctrl_hdr, textvariable=self.buck_config, font=self._fonts.mono_font(8)
        )
        self._cfg_lbl.pack(side="left", padx=(self._px(12), 0))

        self._state_pill = tk.Label(
            self._ctrl_hdr,
            textvariable=self.buck_status,
            font=self._fonts.ui_font(9, bold=True),
            padx=self._px(10),
            pady=self._px(3),
        )
        self._state_pill.pack(side="right")

        # Dynamic Fault Pills Row (only visible when faults active)
        self._fault_bar = tk.Frame(self._ctrl_inner)
        self._fault_pills: list[tk.Label] = []

        # Divider
        self._ctrl_div = tk.Frame(self._ctrl_inner, height=1)
        self._ctrl_div.pack(fill="x", pady=(self._px(10), self._px(12)))

        # Main Control Area: Left Setpoint Panel + Right 2x2 Action Buttons
        self._ctrl_main = tk.Frame(self._ctrl_inner)
        self._ctrl_main.pack(fill="x")
        self._ctrl_main.columnconfigure(0, weight=1)
        self._ctrl_main.columnconfigure(1, weight=0)

        self._setpoint_slot = tk.Frame(self._ctrl_main)
        self._setpoint_slot.grid(row=0, column=0, sticky="nsew", padx=(0, self._px(20)))
        self._setpoint_slot.columnconfigure(0, weight=1)

        # -- Closed-loop voltage setpoint controls
        self.voltage_controls = tk.Frame(self._setpoint_slot)
        self.voltage_controls.columnconfigure(0, weight=1)

        self._v_top = tk.Frame(self.voltage_controls)
        self._v_top.grid(row=0, column=0, sticky="ew")

        self._v_cap = tk.Label(
            self._v_top, text="目标输出电压", font=self._fonts.ui_font(9, bold=True)
        )
        self._v_cap.pack(side="left")

        self._v_step_box = tk.Frame(self._v_top)
        self._v_step_box.pack(side="right")

        self._v_dec_btn = ModernButton(
            self._v_step_box, "−", lambda: self._nudge_voltage(-1), self._fonts, self._dpi,
            variant="neutral", width=28, height=26, radius=6, font_size=10,
        )
        self._v_dec_btn.pack(side="left")

        self._v_set_lbl = tk.Label(
            self._v_step_box,
            textvariable=self.voltage_setpoint,
            font=self._fonts.mono_font(15, bold=True),
            width=7,
            anchor="center",
        )
        self._v_set_lbl.pack(side="left", padx=self._px(6))

        self._v_inc_btn = ModernButton(
            self._v_step_box, "+", lambda: self._nudge_voltage(1), self._fonts, self._dpi,
            variant="neutral", width=28, height=26, radius=6, font_size=10,
        )
        self._v_inc_btn.pack(side="left")

        self.voltage_slider = PrecisionSlider(
            self.voltage_controls, self.voltage_request, self._fonts, self._dpi,
            from_=VOLTAGE_TARGET_MIN, to=DEFAULT_VOLTAGE_TARGET,
        )
        self.voltage_slider.grid(row=1, column=0, sticky="ew", pady=(self._px(6), self._px(2)))

        self._v_bottom = tk.Frame(self.voltage_controls)
        self._v_bottom.grid(row=2, column=0, sticky="ew", pady=(self._px(2), 0))

        self._v_range_lbl = tk.Label(
            self._v_bottom, textvariable=self.voltage_range, font=self._fonts.ui_font(8)
        )
        self._v_range_lbl.pack(side="left")

        self._v_presets_box = tk.Frame(self._v_bottom)
        self._v_presets_box.pack(side="right")
        self._v_preset_buttons: list[tuple[int, ModernButton]] = []
        for dv in VOLTAGE_PRESETS_DV:
            btn = ModernButton(
                self._v_presets_box,
                f"{dv // 10}V",
                lambda v=dv: self._pick_voltage_preset(v),
                self._fonts,
                self._dpi,
                variant="chip",
                width=42,
                height=24,
                radius=6,
                font_size=8,
                bold=True,
                mono=True,
            )
            btn.pack(side="left", padx=(self._px(4), 0))
            self._v_preset_buttons.append((dv, btn))

        # -- Open-loop duty setpoint controls (mirrors closed-loop 3-row height for zero jump)
        self.duty_controls = tk.Frame(self._setpoint_slot)
        self.duty_controls.columnconfigure(0, weight=1)

        self._d_top = tk.Frame(self.duty_controls)
        self._d_top.grid(row=0, column=0, sticky="ew")

        self._d_cap = tk.Label(
            self._d_top, text="待设开环占空比", font=self._fonts.ui_font(9, bold=True)
        )
        self._d_cap.pack(side="left")

        self._d_input_box = tk.Frame(self._d_top)
        self._d_input_box.pack(side="right")

        self._d_dec_btn = ModernButton(
            self._d_input_box, "−", lambda: self._nudge_duty(-5), self._fonts, self._dpi,
            variant="neutral", width=28, height=26, radius=6, font_size=10,
        )
        self._d_dec_btn.pack(side="left")

        self.duty_entry = tk.Entry(
            self._d_input_box,
            textvariable=self.duty,
            width=6,
            justify="center",
            font=self._fonts.mono_font(13, bold=True),
            relief="flat",
            highlightthickness=1,
            bd=0,
        )
        self.duty_entry.pack(side="left", padx=(self._px(6), self._px(2)), ipady=self._px(1))

        self._d_unit_lbl = tk.Label(
            self._d_input_box, text="%", font=self._fonts.mono_font(11, bold=True)
        )
        self._d_unit_lbl.pack(side="left", padx=(0, self._px(6)))

        self._d_inc_btn = ModernButton(
            self._d_input_box, "+", lambda: self._nudge_duty(5), self._fonts, self._dpi,
            variant="neutral", width=28, height=26, radius=6, font_size=10,
        )
        self._d_inc_btn.pack(side="left")

        self.duty_slider = PrecisionSlider(
            self.duty_controls, self.duty_request, self._fonts, self._dpi,
            from_=DUTY_MIN, to=800, accent_key="input_fg", soft_key="input_soft",
        )
        self.duty_slider.grid(row=1, column=0, sticky="ew", pady=(self._px(6), self._px(2)))

        self._d_presets_row = tk.Frame(self.duty_controls)
        self._d_presets_row.grid(row=2, column=0, sticky="ew", pady=(self._px(2), 0))
        self._d_hint = tk.Label(
            self._d_presets_row, textvariable=self.duty_range, font=self._fonts.ui_font(8)
        )
        self._d_hint.pack(side="left")

        self._d_presets_box = tk.Frame(self._d_presets_row)
        self._d_presets_box.pack(side="right")
        self._d_preset_buttons: list[tuple[int, ModernButton]] = []
        for pm in DUTY_PRESETS_PM:
            btn = ModernButton(
                self._d_presets_box,
                f"{pm // 10}%",
                lambda v=pm: self._pick_duty_preset(v),
                self._fonts,
                self._dpi,
                variant="chip",
                width=44,
                height=24,
                radius=6,
                font_size=8,
                bold=True,
                mono=True,
            )
            btn.pack(side="left", padx=(self._px(4), 0))
            self._d_preset_buttons.append((pm, btn))

        # Right Action Button Cluster (2x2 clean high-visibility grid)
        self._btn_grid = tk.Frame(self._ctrl_main)
        self._btn_grid.grid(row=0, column=1, sticky="ne")

        self.arm_button = ModernButton(
            self._btn_grid, "▶  启用", lambda: self.send_request(start=True),
            self._fonts, self._dpi, variant="primary_green", width=124, height=38, font_size=10,
        )
        self.apply_button = ModernButton(
            self._btn_grid, "✓  应用目标", lambda: self.send_request(start=False),
            self._fonts, self._dpi, variant="primary_blue", width=124, height=38, font_size=10,
        )
        self.stop_button = ModernButton(
            self._btn_grid, "■  停止", self.stop_buck,
            self._fonts, self._dpi, variant="danger", width=124, height=38, font_size=10,
        )
        self.reset_button = ModernButton(
            self._btn_grid, "↺  复位故障", lambda: self.send_buck("R"),
            self._fonts, self._dpi, variant="warning", width=124, height=38, font_size=10,
        )
        self.arm_button.grid(row=0, column=0, padx=(0, self._px(8)), pady=(0, self._px(8)))
        self.apply_button.grid(row=0, column=1, pady=(0, self._px(8)))
        self.stop_button.grid(row=1, column=0, padx=(0, self._px(8)))
        self.reset_button.grid(row=1, column=1)

        # Readback Tiles Row (MCU Target Duty, MCU Applied Duty, Voltage Ref / Target)
        self._readbacks = tk.Frame(self._ctrl_inner)
        self._readbacks.pack(fill="x", pady=(self._px(12), 0))
        for col in range(3):
            self._readbacks.columnconfigure(col, weight=1, uniform="rb")

        self._rb_tiles: list[tuple[tk.Frame, tk.Label, tk.Label, Optional[DutyBar]]] = []
        rb_specs = (
            (self.duty_label, self.mcu_target, True),
            ("已施加占空比", self.mcu_applied, True),
            (self.voltage_label, self.voltage_readback, False),
        )
        self._target_duty_bar: Optional[DutyBar] = None
        self._applied_duty_bar: Optional[DutyBar] = None

        for col, (caption, value_var, has_bar) in enumerate(rb_specs):
            pad_l = 0 if col == 0 else self._px(5)
            pad_r = 0 if col == 2 else self._px(5)
            tile = tk.Frame(
                self._readbacks,
                highlightthickness=1,
                bd=0,
                padx=self._px(12),
                pady=self._px(9),
            )
            tile.grid(row=0, column=col, sticky="nsew", padx=(pad_l, pad_r))
            cap_kw = {"text": caption} if isinstance(caption, str) else {"textvariable": caption}
            c_lbl = tk.Label(tile, font=self._fonts.ui_font(8), anchor="w", **cap_kw)
            c_lbl.pack(fill="x")
            v_lbl = tk.Label(
                tile, textvariable=value_var, font=self._fonts.mono_font(13, bold=True), anchor="w"
            )
            v_lbl.pack(fill="x", pady=(self._px(2), 0))
            bar = None
            if has_bar:
                bar = DutyBar(tile, self._dpi, height=5)
                bar.pack(fill="x", pady=(self._px(6), 0))
                if col == 0:
                    self._target_duty_bar = bar
                else:
                    self._applied_duty_bar = bar
            self._rb_tiles.append((tile, c_lbl, v_lbl, bar))

    # -- Theme Engine -------------------------------------------------------

    def toggle_theme(self) -> None:
        self._theme = LIGHT_THEME if self._theme["is_dark"] else DARK_THEME
        self._apply_theme()
        self.update_buck_controls()

    def _apply_theme(self) -> None:
        t = self._theme
        bg = t["bg"]
        surf = t["surface"]
        well = t["well"]
        border = t["border"]

        self.root.configure(bg=bg)
        apply_windows_titlebar_theme(self.root, t)
        self._body.configure(bg=bg)
        self._header.configure(bg=bg)
        self._brand.configure(bg=bg)
        self._serial_bar.configure(bg=bg)

        self._brand_title.configure(bg=bg, fg=t["text"])
        self._baud_lbl.configure(bg=bg, fg=t["text_muted"])

        self.chooser.set_theme(t, bg)
        self.refresh_button.set_theme(t, bg)
        self.connect_button.set_theme(t, bg)
        self._theme_button.configure(text="☀ 浅色" if t["is_dark"] else "☾ 深色")
        self._theme_button.set_theme(t, bg)

        # Status bar
        self._status_bar.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        self._link_dot.configure(bg=surf)
        self._status_lbl.configure(bg=surf, fg=t["text"])
        self._summary_lbl.configure(bg=surf, fg=t["text_secondary"])
        self._samples_lbl.configure(bg=well, fg=t["text_secondary"])

        # Hero boards
        self.board_03.set_theme(t)
        self.board_04.set_theme(t)

        # Bridge strip
        self._bridge.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        for c_lbl, v_lbl in self._bridge_items:
            c_lbl.master.configure(bg=surf)
            c_lbl.configure(bg=surf, fg=t["text_secondary"])
            v_lbl.configure(bg=surf, fg=t["text"])

        # Control deck
        self.buck_controls.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        self._ctrl_inner.configure(bg=surf)
        self._ctrl_hdr.configure(bg=surf)
        self._mode_lbl.configure(bg=surf, fg=t["text"])
        self.mode_switch.set_theme(t, surf)
        self._step_btn.set_theme(t, surf)
        self._cfg_lbl.configure(bg=surf, fg=t["text_muted"])
        self._fault_bar.configure(bg=surf)
        self._ctrl_div.configure(bg=border)
        self._ctrl_main.configure(bg=surf)
        self._setpoint_slot.configure(bg=surf)
        self._btn_grid.configure(bg=surf)

        # Voltage setpoint group
        self.voltage_controls.configure(bg=surf)
        self._v_top.configure(bg=surf)
        self._v_cap.configure(bg=surf, fg=t["text_secondary"])
        self._v_step_box.configure(bg=surf)
        self._v_dec_btn.set_theme(t, surf)
        self._v_inc_btn.set_theme(t, surf)
        self._v_set_lbl.configure(bg=surf, fg=t["output_fg"])
        self.voltage_slider.set_theme(t, surf)
        self._v_bottom.configure(bg=surf)
        self._v_range_lbl.configure(bg=surf, fg=t["text_muted"])
        self._v_presets_box.configure(bg=surf)
        for _dv, btn in self._v_preset_buttons:
            btn.set_theme(t, surf)

        # Duty setpoint group
        self.duty_controls.configure(bg=surf)
        self._d_top.configure(bg=surf)
        self._d_cap.configure(bg=surf, fg=t["text_secondary"])
        self._d_input_box.configure(bg=surf)
        self._d_dec_btn.set_theme(t, surf)
        self._d_inc_btn.set_theme(t, surf)
        self._d_unit_lbl.configure(bg=surf, fg=t["input_fg"])
        self.duty_entry.configure(
            bg=t["entry_bg"],
            fg=t["input_fg"],
            insertbackground=t["input_fg"],
            disabledbackground=t["btn_disabled_bg"],
            disabledforeground=t["btn_disabled_fg"],
            highlightbackground=t["border_strong"],
            highlightcolor=t["input_fg"],
        )
        self.duty_slider.set_theme(t, surf)
        self._d_presets_row.configure(bg=surf)
        self._d_hint.configure(bg=surf, fg=t["text_muted"])
        self._d_presets_box.configure(bg=surf)
        for _pm, btn in self._d_preset_buttons:
            btn.set_theme(t, surf)

        # Action buttons
        for btn in (self.arm_button, self.apply_button, self.stop_button, self.reset_button):
            btn.set_theme(t, surf)

        # Readbacks
        self._readbacks.configure(bg=surf)
        for tile, c_lbl, v_lbl, bar in self._rb_tiles:
            tile.configure(bg=well, highlightbackground=border, highlightcolor=border)
            c_lbl.configure(bg=well, fg=t["text_muted"])
            v_lbl.configure(bg=well, fg=t["text"])
            if bar is not None:
                bar.set_theme(t, well)

        self._render_link_dot()
        self._update_firmware_pill()

    def _render_link_dot(self) -> None:
        t = self._theme
        c = self._link_dot
        c.delete("all")
        s = self._px(10)
        if self.port is None:
            col = t["text_muted"]
        elif self.last_frame_time is None:
            col = t["warn"]
        elif self.full_window or self.duty_limits().pwm_only:
            col = t["ok"] if not self._rx_blink else t["output_fg"]
        else:
            col = t["warn"]
        c.create_oval(1, 1, s - 1, s - 1, fill=col, outline="")

    def _update_firmware_pill(self) -> None:
        t = self._theme
        tag = self.latest_tag if self.port is not None and self.last_frame_time is not None else ""
        if not tag:
            self.firmware_badge.set("OFFLINE" if self.port is None else "WAITING")
            self._fw_pill.configure(bg=t["surface"], fg=t["text_muted"])
        elif self.latest_buck is not None and self.latest_buck.limits.pwm_only:
            self.firmware_badge.set(f"{tag} · 仅 MCU")
            self._fw_pill.configure(bg=t["warn_soft"], fg=t["warn"])
        elif self.latest_buck is not None and self.latest_buck.limits.dual_mode:
            if self.latest_buck.running:
                if self.latest_buck.closed_loop_active:
                    self.firmware_badge.set(f"{tag} · 闭环运行")
                    self._fw_pill.configure(bg=t["output_soft"], fg=t["output_fg"])
                else:
                    self.firmware_badge.set(f"{tag} · 开环运行")
                    self._fw_pill.configure(bg=t["input_soft"], fg=t["input_fg"])
            else:
                self.firmware_badge.set(f"{tag} · 开/闭环")
                self._fw_pill.configure(bg=t["output_soft"], fg=t["output_fg"])
        elif self.latest_buck is not None and self.latest_buck.limits.voltage_loop:
            self.firmware_badge.set(f"{tag} · 闭环")
            self._fw_pill.configure(bg=t["output_soft"], fg=t["output_fg"])
        elif self.latest_buck is not None:
            self.firmware_badge.set(f"{tag} · 开环")
            self._fw_pill.configure(bg=t["input_soft"], fg=t["input_fg"])
        else:
            self.firmware_badge.set(f"{tag} · 只读")
            self._fw_pill.configure(bg=t["surface_alt"], fg=t["text_secondary"])

    def _render_fault_pills(self, fault_mask: int) -> None:
        if fault_mask == self._active_fault_key:
            return
        self._active_fault_key = fault_mask
        for lbl in self._fault_pills:
            lbl.destroy()
        self._fault_pills.clear()

        if not fault_mask:
            self._fault_bar.pack_forget()
            return

        t = self._theme
        faults = [label for bit, label in enumerate(FAULT_NAMES) if fault_mask & (1 << bit)]
        for text in faults:
            pill = tk.Label(
                self._fault_bar,
                text=f"▲ {text}",
                font=self._fonts.ui_font(8, bold=True),
                bg=t["danger_soft"],
                fg=t["danger"],
                padx=self._px(8),
                pady=self._px(2),
            )
            pill.pack(side="left", padx=(0, self._px(6)))
            self._fault_pills.append(pill)
        self._fault_bar.pack(fill="x", before=self._ctrl_div, pady=(self._px(8), 0))

    # -- Setpoint Helpers (never transmit until user clicks Arm / Apply) ----

    def _nudge_voltage(self, delta_dv: int) -> None:
        if self.voltage_slider.cget("state") == "disabled":
            return
        low = int(self.voltage_slider.cget("from_"))
        high = int(self.voltage_slider.cget("to"))
        new_val = max(low, min(high, self.voltage_request.get() + delta_dv * (10 if self.step_coarse else 1)))
        self.voltage_request.set(new_val)

    def _pick_voltage_preset(self, dv: int) -> None:
        if self.voltage_slider.cget("state") == "disabled":
            return
        high = int(self.voltage_slider.cget("to"))
        if VOLTAGE_TARGET_MIN <= dv <= high:
            self.voltage_request.set(dv)

    def _on_duty_slider_change(self, *_trace_args: str) -> None:
        if self._syncing_duty:
            return
        self._syncing_duty = True
        try:
            pm = self.duty_request.get()
            self.duty.set(f"{pm / 10:.1f}")
        finally:
            self._syncing_duty = False
        self._mark_edit("open")
        self._refresh_duty_preset_highlights()

    def _on_duty_text_change(self, *_trace_args: str) -> None:
        if self._syncing_duty:
            return
        limits = self.duty_limits()
        pm = self.requested_duty(limits)
        if pm is not None:
            self._syncing_duty = True
            try:
                if self.duty_request.get() != pm:
                    self.duty_request.set(pm)
            finally:
                self._syncing_duty = False
        self._mark_edit("open")
        self._refresh_duty_preset_highlights()

    def _refresh_duty_preset_highlights(self) -> None:
        limits = self.duty_limits()
        cur_pm = self.requested_duty(limits)
        for pm, btn in self._d_preset_buttons:
            if btn.cget("state") != "disabled":
                btn.set_variant("chip_active" if cur_pm == pm else "chip")

    def _discard_edits(self) -> None:
        self._edited_at = self._sent_at = self._mode_sent_at = None
        self._sent_value = None

    def _mark_edit(self, mode: str) -> None:
        # Tk traces run for telemetry, too. Received values must never echo as commands.
        buck = self.latest_buck
        if (not self._loading_panel and self.buck_is_fresh() and buck.panel
                and mode == buck.panel.mode and not buck.faults and self.full_window):
            self._edited_at = monotonic()

    def _panel_request(self, panel: PanelState) -> Optional[int]:
        return self.voltage_request.get() if panel.mode == "closed" else self.requested_duty(self.duty_limits())

    def _read_panel(self, previous: Optional[BuckReading], buck: Optional[BuckReading]) -> None:
        if not buck or not buck.panel:
            self._discard_edits()
            self.step_coarse = False
            return
        panel = buck.panel
        old = previous.panel if previous else None
        now = monotonic()
        if (not old or old.mode != panel.mode or previous.running != buck.running
                or buck.faults or not self.full_window):
            self._discard_edits()
        if self._mode_sent_at is not None and now - self._mode_sent_at > BUCK_STALE_SECONDS:
            self._mode_sent_at = None

        # Preserve a draft while typing. Confirmations, knob changes and trips win.
        if self._edited_at is not None:
            requested = self._panel_request(panel)
            # A previous slider position may be echoed after a newer edit.
            waiting = self._sent_at is not None
            if waiting and panel.setpoint == self._sent_value and requested != panel.setpoint:
                self._sent_at = self._sent_value = None
            elif (old.setpoint != panel.setpoint
                    or (requested == panel.setpoint and (not waiting or requested == self._sent_value))
                    or (waiting and now - self._sent_at > BUCK_STALE_SECONDS)):
                self._edited_at = self._sent_at = None
                self._sent_value = None

        self.control_mode = panel.mode
        self.step_coarse = panel.coarse
        self._loading_panel = True
        try:
            if self._edited_at is None or panel.mode != "open":
                if self.duty_request.get() != panel.open_pm or self.requested_duty(buck.limits) != panel.open_pm:
                    self.duty_request.set(panel.open_pm)
            if self._edited_at is None or panel.mode != "closed":
                if self.voltage_request.get() != panel.closed_dv:
                    self.voltage_request.set(panel.closed_dv)
        finally:
            self._loading_panel = False

    def _sync_idle_preset(self) -> None:
        # Only B/E are automatic. They never start the converter or modify a running target.
        buck = self.latest_buck
        if (self._edited_at is None or self._sent_at is not None or self._mode_sent_at is not None
                or monotonic() - self._edited_at < 0.18 or not self.buck_is_fresh()
                or not buck.panel or buck.running or buck.faults or not self.full_window
                or self.requested_run_at is not None):
            return
        request = self._panel_request(buck.panel)
        if request is None or request == buck.panel.setpoint:
            return
        if buck.panel.mode == "closed":
            maximum = self.voltage_target_max(buck.limits)
            if maximum is None or not VOLTAGE_TARGET_MIN <= request <= maximum:
                return
            command = "E"
        else:
            command = "B"
        if self.send_buck(f"{command}{request:03d}"):
            self._sent_at = monotonic()
            self._sent_value = request

    def toggle_step(self) -> None:
        if self.buck_is_fresh() and self.latest_buck.panel:
            self.send_buck("J0" if self.step_coarse else "J1")

    def set_control_mode(self, mode: str) -> None:
        if mode not in ("open", "closed"):
            return
        buck = self.latest_buck if self.buck_is_fresh() else None
        limits = self.duty_limits()
        if buck is not None and (not limits.dual_mode or buck.running or self.requested_run_at is not None):
            return
        if buck and buck.panel:
            if mode != buck.panel.mode and self._mode_sent_at is None:
                if self.send_buck("M1" if mode == "closed" else "M0"):
                    self._discard_edits()
                    self._mode_sent_at = monotonic()
            self.update_buck_controls()
            return
        self.control_mode = mode
        self.mode_switch.set_mode(mode)
        self.update_buck_controls()

    def effective_voltage_loop(self, buck: Optional[BuckReading], limits: BuckLimits) -> bool:
        if limits.pwm_only:
            return False
        if limits.dual_mode:
            if buck is not None and buck.running:
                return buck.closed_loop_active
            return self.control_mode == "closed"
        if buck is not None:
            return limits.voltage_loop
        return self.control_mode == "closed"

    def _nudge_duty(self, delta_pm: int) -> None:
        if self.duty_entry.cget("state") == "disabled":
            return
        limits = self.duty_limits()
        current = self.requested_duty(limits)
        if current is None:
            current = DUTY_MIN
        new_pm = max(DUTY_MIN, min(limits.duty_max, current + delta_pm * (10 if self.step_coarse else 1)))
        self.duty.set(f"{new_pm / 10:.1f}")

    def _pick_duty_preset(self, pm: int) -> None:
        if self.duty_entry.cget("state") == "disabled":
            return
        limits = self.duty_limits()
        if DUTY_MIN <= pm <= limits.duty_max:
            self.duty.set(f"{pm / 10:.1f}")

    # -- Serial & Telemetry Core (strictly preserved logic) -----------------

    def refresh_ports(self) -> None:
        previous = self.port_choice.get()
        discovered = sorted(list_ports.comports()) if serial is not None else []
        self.ports = {f"{port.device} · {port.description}": port.device for port in discovered}
        self.chooser.configure(values=list(self.ports))
        if previous in self.ports:
            return
        # Preselect only the VCP verified on this H4. Never open it automatically.
        matches = [
            f"{port.device} · {port.description}" for port in discovered
            if port.vid == 0x0483 and port.serial_number == H4_STLINK_SERIAL
        ]
        self.port_choice.set(matches[0] if len(matches) == 1 else "")

    def toggle_connection(self) -> None:
        if self.port is not None:
            self.disconnect("串口已断开")
            return

        device = self.ports.get(self.port_choice.get())
        if device is None:
            self.status.set("请选择接到 H4（USART3）的串口")
            return
        self.connect(device)

    def connect(self, device: str) -> None:
        label = next((label for label, port in self.ports.items() if port.upper() == device.upper()), None)
        if label is None:
            self.status.set(f"找不到串口 {device}")
            return
        self.port_choice.set(label)
        try:
            # Keep RTS/DTR low before opening the USB-UART adapter.
            port = serial.Serial()
            port.port = self.ports[label]
            port.baudrate = BAUD
            port.timeout = 0
            port.write_timeout = 0.1
            port.rts = False
            port.dtr = False
            port.open()
            self.port = port
        except serial.SerialException as exc:
            self.status.set(f"打开 {device} 失败 · {exc}")
            return

        self.decoder = SerialFrames()
        self.last_frame_time = None
        self.latest_tag = ""
        self.status.set(f"{device} 已打开 · 等待采样帧")
        self.chooser.configure(state="disabled")
        self.refresh_button.configure(state="disabled")
        self.connect_button.configure(text="断开", variant="disconnect")
        self._render_link_dot()
        self._update_firmware_pill()

    def disconnect(self, status: str) -> None:
        if self.port is not None:
            if self.latest_buck is not None:
                try:
                    self.port.write(b"S\n")
                except serial.SerialException:
                    pass
            try:
                self.port.close()
            except serial.SerialException:
                pass
            self.port = None
        self.last_frame_time = None
        self.latest_buck = None
        self._discard_edits()
        self.step_coarse = False
        self.latest_tag = ""
        self.input_voltage = None
        self.full_window = False
        self.requested_run_at = None
        self.update_buck_controls()
        self.clear_readings()
        self.summary.set("窗口 —")
        self.samples_badge.set("— / 1000")
        self.status.set(status)
        self.chooser.configure(state="readonly")
        self.refresh_button.configure(state="normal")
        self.connect_button.configure(text="连接", variant="connect")
        self._render_link_dot()
        self._update_firmware_pill()

    def poll_serial(self) -> None:
        if self.port is not None:
            try:
                data = self.port.read(min(self.port.in_waiting, 4096))
            except serial.SerialException as exc:
                self.disconnect(f"串口已断开 · {exc}")
            else:
                frames = self.decoder.feed(data)
                if frames:
                    self.last_frame_time = monotonic()
                    self._rx_blink = not self._rx_blink
                    self.render_frame(frames[-1])
                elif self.last_frame_time is not None and monotonic() - self.last_frame_time > STALE_SECONDS:
                    self.clear_readings()
                    self.summary.set("窗口 —")
                    self.samples_badge.set("TIMEOUT")
                    self.status.set(f"{self.port.port} · 采样数据已超时")
                    self.last_frame_time = None
                    self._render_link_dot()
                    self._update_firmware_pill()
                if not self.buck_is_fresh():
                    self._discard_edits()
                self._sync_idle_preset()
                self.update_buck_controls()
                now = monotonic()
                if (
                    self.buck_is_fresh()
                    and self.latest_buck.running
                    and self.requested_run_at is not None
                    and now - self.last_keepalive >= KEEPALIVE_SECONDS
                ):
                    if self.send_buck("K"):
                        self.last_keepalive = now
        self.root.after(40, self.poll_serial)

    def render_frame(self, frame: Frame) -> None:
        t = self._theme
        if frame.tag and self.latest_tag and frame.tag != self.latest_tag:
            self.requested_run_at = None
            self.board_03.sparkline.clear()
            self.board_04.sparkline.clear()
        previous = self.latest_buck
        self.latest_buck = frame.buck
        if frame.tag:
            self.latest_tag = frame.tag
        self.input_voltage = None
        self.full_window = frame.samples == WINDOW_SAMPLES
        self._read_panel(previous, frame.buck)
        if self.requested_run_at is not None and (
            frame.buck is None
            or frame.buck.faults
            or (not self.full_window and not frame.buck.limits.pwm_only)
            or (previous and previous.running and not frame.buck.running)
            or (not frame.buck.running and monotonic() - self.requested_run_at > BUCK_STALE_SECONDS)
        ):
            self.requested_run_at = None

        self.summary.set(f"窗口 #{frame.sequence}")
        port_name = self.port.port if self.port is not None else "SIM"
        if frame.buck is not None and frame.buck.limits.pwm_only:
            self.clear_readings()
            self.samples_badge.set("ADC 停用")
            self._samples_lbl.configure(bg=t["surface_alt"], fg=t["text_secondary"])
            self.status.set(f"{port_name} · 仅测 MCU 波形 · DIS 保持高 · 请断开功率板")
            self._render_link_dot()
            self._update_firmware_pill()
            return
        self.samples_badge.set(f"{frame.samples}/{WINDOW_SAMPLES} 点")
        if frame.samples == WINDOW_SAMPLES:
            self._samples_lbl.configure(bg=t["ok_soft"], fg=t["ok"])
        elif frame.samples > 0:
            self._samples_lbl.configure(bg=t["warn_soft"], fg=t["warn"])
        else:
            self._samples_lbl.configure(bg=t["danger_soft"], fg=t["danger"])

        if frame.samples == 0:
            self.clear_readings()
            self.status.set(f"{port_name} · ADC 窗口无有效采样")
            self._render_link_dot()
            self._update_firmware_pill()
            return

        voltage_03, current_03, voltage_04, current_04 = frame.channels
        uv03, uv04 = frame.microvolts if frame.microvolts is not None else (None, None)
        target_v = (
            frame.buck.voltage_target_dv / 10.0
            if frame.buck is not None and frame.buck.running and frame.buck.closed_loop_active
            else None
        )
        v03 = self.board_03.update_reading(
            voltage_03, current_03, frame.samples, uv03, buck_mode=frame.buck is not None
        )
        v04 = self.board_04.update_reading(
            voltage_04, current_04, frame.samples, uv04,
            buck_mode=frame.buck is not None, target_voltage=target_v,
        )
        if self.full_window:
            self.input_voltage = v03
        self.difference.set(f"{v03 - v04:+.3f} V")

        # Derived efficiency estimate when running with meaningful input power
        p_in = self.board_03.last_watts
        p_out = self.board_04.last_watts
        if (
            frame.buck is not None
            and frame.buck.running
            and p_in is not None
            and p_out is not None
            and p_in > 0.3
            and p_out >= 0.0
        ):
            eta = (p_out / p_in) * 100.0
            self.efficiency.set(f"{eta:.1f}%" if 0.0 <= eta <= 120.0 else "—")
        else:
            self.efficiency.set("—")

        if frame.samples < WINDOW_SAMPLES:
            self.status.set(f"{port_name} · ADC 缺失 {WINDOW_SAMPLES - frame.samples} 个采样点")
        else:
            self.status.set(f"{port_name} · 正在接收双路直流采样")
        self._render_link_dot()
        self._update_firmware_pill()

    def buck_is_fresh(self) -> bool:
        return (
            self.port is not None
            and self.latest_buck is not None
            and self.last_frame_time is not None
            and monotonic() - self.last_frame_time <= BUCK_STALE_SECONDS
        )

    def update_voltage_setpoint(self, *_trace_args: str) -> None:
        val = self.voltage_request.get()
        self.voltage_setpoint.set(f"{val / 10:.1f} V")
        self._mark_edit("closed")
        for dv, btn in self._v_preset_buttons:
            if btn.cget("state") != "disabled":
                btn.set_variant("chip_active" if dv == val else "chip")

    def voltage_target_max(self, limits: BuckLimits) -> Optional[int]:
        vin = self.input_voltage
        if not self.buck_is_fresh() or vin is None or not VIN_MIN <= vin <= limits.vin_max:
            return None
        maximum = min(limits.voltage_target_max, int(vin * (limits.voltage_request_ratio * 10)))
        return maximum if maximum >= VOLTAGE_TARGET_MIN else None

    def update_buck_controls(self) -> None:
        t = self._theme
        buck = self.latest_buck if self.buck_is_fresh() else None
        limits = self.duty_limits()
        voltage_loop = self.effective_voltage_loop(buck, limits)
        can_switch_mode = self._mode_sent_at is None and (buck is None or (
            limits.dual_mode and not buck.running and self.requested_run_at is None
        ))
        synced = buck is not None and buck.panel is not None
        self.duty_slider.wheel_step = (50 if self.step_coarse else 5) if synced else 1
        self.voltage_slider.wheel_step = 10 if self.step_coarse else 1
        step = self.voltage_slider.wheel_step if voltage_loop else self.duty_slider.wheel_step
        unit = "V" if voltage_loop else "%"
        self._step_btn.configure(
            text=f"步进 {step / 10:.1f}{unit}" if synced else "步进 —",
            state="normal" if synced else "disabled",
        )
        draft = synced and self._edited_at is not None
        note = (" · 待应用" if buck.running else " · 待同步") if draft else ""
        self._d_cap.configure(text="开环占空比" + note)
        self._v_cap.configure(text="目标输出电压" + note)
        self.mode_switch.set_mode("closed" if voltage_loop else "open")
        self.mode_switch.configure(state="normal" if can_switch_mode else "disabled")
        vin = self.input_voltage
        vin_ready = vin is not None and VIN_MIN <= vin <= limits.vin_max
        max_voltage = self.voltage_target_max(limits) if (voltage_loop and limits.voltage_loop) else None

        active_controls, inactive_controls = (
            (self.voltage_controls, self.duty_controls)
            if voltage_loop
            else (self.duty_controls, self.voltage_controls)
        )
        if not active_controls.winfo_manager():
            inactive_controls.grid_remove()
            active_controls.grid(row=0, column=0, sticky="ew")

        self.apply_button.configure(text="✓  应用目标" if voltage_loop else "✓  应用占空比")
        mode = "Buck 电压闭环" if voltage_loop else "Buck 开环控制"
        self.mode_title.set("MCU 开环测波" if limits.pwm_only else mode)
        idle_panel = buck.panel if synced and not buck.running else None
        idle_open = idle_panel is not None and not voltage_loop
        self.duty_label.set("开环预设占空比" if idle_open else "目标占空比")
        target_pm = idle_panel.open_pm if idle_open else (buck.target if buck else 0)
        self.mcu_target.set("—" if buck is None else f"{target_pm / 10:.1f}%")
        self.mcu_applied.set("—" if buck is None else f"{buck.applied / 10:.1f}%")

        if self._target_duty_bar is not None:
            ratio = (target_pm / limits.duty_max) if buck is not None and limits.duty_max else 0.0
            self._target_duty_bar.set_ratio(ratio, warn=ratio >= 0.92)
        if self._applied_duty_bar is not None:
            ratio = (buck.applied / limits.duty_max) if buck is not None and limits.duty_max else 0.0
            self._applied_duty_bar.set_ratio(ratio, warn=ratio >= 0.92)

        config = "100 kHz · 500 ns"
        if buck is not None:
            config += f" · D {DUTY_MIN / 10:.0f}–{limits.duty_max / 10:.0f}%"
            config += " · DIS 高" if limits.pwm_only else f" · Vin {VIN_MIN:.0f}–{limits.vin_max} V"
        self.buck_config.set(config)

        if limits.pwm_only:
            self.duty_range.set(f"当前可调 {DUTY_MIN / 10:.1f}–{limits.duty_max / 10:.1f}%")
            self.voltage_label.set("PH / PL 预计高电平")
            widths = "—"
            if buck is not None and buck.running:
                # TBPRD = 500. Round CMPA like the firmware, subtract 500 ns per pulse.
                ticks = (buck.applied + 1) // 2
                widths = f"{ticks / 50 - 0.5:.2f} / {9.5 - ticks / 50:.2f} µs"
            self.voltage_readback.set(widths)
        elif voltage_loop:
            if max_voltage is None:
                self.voltage_range.set(
                    "当前输入电压不足" if buck is not None and vin_ready else "等待有效输入电压"
                )
            else:
                if not synced and self.voltage_request.get() > max_voltage:
                    self.voltage_request.set(max_voltage)
                if int(self.voltage_slider.cget("to")) != max_voltage:
                    self.voltage_slider.configure(to=max_voltage)
                available = (
                    f"当前可设 {max_voltage / 10:.1f} V"
                    if max_voltage == VOLTAGE_TARGET_MIN
                    else f"当前可调 {VOLTAGE_TARGET_MIN / 10:.1f}–{max_voltage / 10:.1f} V"
                )
                self.voltage_range.set(available)
            self.voltage_label.set("闭环预设电压" if idle_panel else "电压参考 / 目标")
            if idle_panel:
                self.voltage_readback.set(f"{idle_panel.closed_dv / 10:.1f} V")
            elif buck and buck.running and buck.closed_loop_active:
                self.voltage_readback.set(f"{buck.voltage_reference_mv / 1000:.2f} / {buck.voltage_target_dv / 10:.1f} V")
            else:
                self.voltage_readback.set("—")
        else:
            if int(self.duty_slider.cget("to")) != limits.duty_max:
                self.duty_slider.configure(to=limits.duty_max)
            self.duty_range.set(f"当前可调 {DUTY_MIN / 10:.1f}–{limits.duty_max / 10:.1f}%")
            self.voltage_label.set("按待设值估算 Vout")
            permille = self.requested_duty(limits) if buck is not None and vin_ready else None
            self.voltage_readback.set("—" if permille is None else f"{vin * permille / 1000:.2f} V")

        # Status badge styling + fault pills
        fault_mask = 0
        if buck is None:
            self.requested_run_at = None
            if self.latest_buck is not None:
                self.buck_status.set("● 遥测已超时")
                self._state_pill.configure(bg=t["warn_soft"], fg=t["warn"])
            elif self.last_frame_time is not None:
                self.buck_status.set("● 只读采样固件")
                self._state_pill.configure(bg=t["well"], fg=t["text_secondary"])
            else:
                self.buck_status.set("● 等待固件状态")
                self._state_pill.configure(bg=t["well"], fg=t["text_muted"])
        elif buck.faults:
            fault_mask = buck.faults
            self.buck_status.set("▲ 故障锁定")
            self._state_pill.configure(bg=t["danger_soft"], fg=t["danger"])
        elif buck.running:
            if voltage_loop and buck.applied == limits.duty_max:
                self.buck_status.set("● 运行中 · 占空比达上限")
                self._state_pill.configure(bg=t["warn_soft"], fg=t["warn"])
            else:
                mode_tag = "闭环" if voltage_loop else ("测波" if limits.pwm_only else "开环")
                self.buck_status.set(f"● {mode_tag}运行中")
                self._state_pill.configure(bg=t["ok_soft"], fg=t["ok"])
        elif self.requested_run_at is not None:
            self.buck_status.set("● 等待启用确认")
            self._state_pill.configure(bg=t["accent_soft"], fg=t["accent"])
        elif vin is not None and not vin_ready:
            self.buck_status.set(f"● 已关断 · 需输入 {VIN_MIN:.0f}–{limits.vin_max} V")
            self._state_pill.configure(bg=t["warn_soft"], fg=t["warn"])
        else:
            self.buck_status.set("● 已关断")
            self._state_pill.configure(bg=t["well"], fg=t["text_secondary"])
        self._render_fault_pills(fault_mask)

        can_arm = self.can_request(start=True)
        can_adjust = self.can_request(start=False)
        if voltage_loop:
            can_arm = can_arm and max_voltage is not None
            can_adjust = can_adjust and max_voltage is not None
        can_slide = (can_arm or can_adjust) and max_voltage is not None and max_voltage >= VOLTAGE_TARGET_MIN

        self.voltage_slider.configure(state="normal" if can_slide else "disabled")
        self._v_dec_btn.configure(state="normal" if can_slide else "disabled")
        self._v_inc_btn.configure(state="normal" if can_slide else "disabled")
        cur_v = self.voltage_request.get()
        for dv, btn in self._v_preset_buttons:
            enabled = can_slide and max_voltage is not None and dv <= max_voltage
            btn.configure(
                state="normal" if enabled else "disabled",
                variant="chip_active" if (enabled and dv == cur_v) else "chip",
            )

        duty_editable = (can_arm or can_adjust) and not voltage_loop
        self.duty_entry.configure(state="normal" if duty_editable else "disabled")
        self.duty_slider.configure(state="normal" if duty_editable else "disabled")
        self._d_dec_btn.configure(state="normal" if duty_editable else "disabled")
        self._d_inc_btn.configure(state="normal" if duty_editable else "disabled")
        cur_pm = self.requested_duty(limits)
        for pm, btn in self._d_preset_buttons:
            enabled = duty_editable and pm <= limits.duty_max
            btn.configure(
                state="normal" if enabled else "disabled",
                variant="chip_active" if (enabled and cur_pm == pm) else "chip",
            )

        if voltage_loop and max_voltage is not None and self.voltage_request.get() > max_voltage:
            can_arm = can_adjust = False
        self.arm_button.configure(state="normal" if can_arm else "disabled")
        self.apply_button.configure(state="normal" if can_adjust else "disabled")
        self.stop_button.configure(state="normal" if self.latest_buck is not None else "disabled")
        self.reset_button.configure(state="normal" if buck and buck.faults else "disabled")

    def send_buck(self, command: str) -> bool:
        if self.port is None or self.latest_buck is None or (command != "S" and not self.buck_is_fresh()):
            return False
        try:
            self.port.write((command + "\n").encode("ascii"))
        except serial.SerialException as exc:
            self.disconnect(f"串口发送失败 · {exc}")
            return False
        return True

    def duty_limits(self) -> BuckLimits:
        return self.latest_buck.limits if self.latest_buck is not None else BUCK_24V_LIMITS

    def requested_duty(self, limits: BuckLimits) -> Optional[int]:
        try:
            value = Decimal(self.duty.get()) * 10
            if DUTY_MIN <= value <= limits.duty_max and value == value.to_integral_value():
                return int(value)
        except DecimalException:
            pass
        return None

    def can_request(self, *, start: bool) -> bool:
        buck = self.latest_buck
        if not self.buck_is_fresh() or buck is None or buck.faults or self._mode_sent_at is not None:
            return False
        if start:
            return (not buck.running and self.requested_run_at is None
                    and (buck.limits.pwm_only or self.full_window))
        return buck.running and (self.full_window if buck.panel else self.requested_run_at is not None)

    def send_request(self, *, start: bool) -> None:
        if not self.can_request(start=start):
            return
        limits = self.duty_limits()
        voltage_loop = self.effective_voltage_loop(self.latest_buck, limits)
        if voltage_loop:
            request = self.voltage_request.get()
            maximum = self.voltage_target_max(limits)
            if maximum is None or not VOLTAGE_TARGET_MIN <= request <= maximum:
                self.update_buck_controls()
                return
            command = "V" if start else "T"
        else:
            request = self.requested_duty(limits)
            if request is None:
                messagebox.showerror(
                    "占空比超出范围",
                    f"请输入 5.0–{limits.duty_max / 10:.1f}%，最多一位小数。",
                )
                return
            if limits.pwm_only:
                command = "P" if start else "U"
            else:
                command = "A" if start else "D"
        if self.send_buck(f"{command}{request:03d}"):
            if start:
                self.requested_run_at = monotonic()
            elif self.latest_buck.panel:
                self._sent_at = monotonic()
                self._sent_value = request
            self.update_buck_controls()

    def stop_buck(self) -> None:
        self._discard_edits()
        self.requested_run_at = None
        self.send_buck("S")
        self.update_buck_controls()

    def clear_readings(self) -> None:
        self.board_03.clear_reading()
        self.board_04.clear_reading()
        self.difference.set("—")
        self.efficiency.set("—")

    def close(self) -> None:
        self.disconnect("串口已断开")
        self.root.destroy()


if __name__ == "__main__":
    enable_windows_dpi_awareness()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Connect to this serial port on startup, e.g. COM8")
    parser.add_argument(
        "--theme", choices=("dark", "light"), default="dark", help="Initial color theme"
    )
    args = parser.parse_args()
    root = tk.Tk()
    if serial is None:
        root.withdraw()
        messagebox.showerror("缺少 pyserial", "请运行 py -3 -m pip install pyserial 后重新打开上位机。")
        root.destroy()
    else:
        monitor = Monitor(root, theme_name=args.theme)
        if args.port:
            monitor.connect(args.port)
        root.mainloop()
