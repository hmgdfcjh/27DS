"""Precision benchtop HMI for live Alientek DM40A BLE multimeter measurements."""

import argparse
import asyncio
from collections import deque
import ctypes
from decimal import Decimal
import math
from queue import Empty, SimpleQueue
import sys
from threading import Thread
from time import monotonic
import tkinter as tk
from typing import Callable, Optional

from dm40a import Reading, scan_meters, stream_readings

TREND_SECONDS = 60
STALE_SECONDS = 1.5


# ---------------------------------------------------------------------------
# Visual Design System (aligned with docs/HOST_GUI_STYLE_GUIDE.md)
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
    # Mode accents
    "volt_fg": "#38BDF8",
    "volt_soft": "#0B2233",
    "volt_fill": "#0D2335",
    "curr_fg": "#F59E0B",
    "curr_soft": "#261B0B",
    "curr_fill": "#22190D",
    "ohm_fg": "#10B981",
    "ohm_soft": "#0B261E",
    "ohm_fill": "#0D261F",
    "aux_fg": "#A78BFA",
    "aux_soft": "#1E1636",
    "aux_fill": "#1C1532",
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
    "avg_line": "#475569",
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
    # Mode accents
    "volt_fg": "#0274B3",
    "volt_soft": "#EAF6FF",
    "volt_fill": "#D7EEFF",
    "curr_fg": "#C2590A",
    "curr_soft": "#FFF4E8",
    "curr_fill": "#FDECD6",
    "ohm_fg": "#059669",
    "ohm_soft": "#E8FAF3",
    "ohm_fill": "#D4F5E9",
    "aux_fg": "#7C3AED",
    "aux_soft": "#F3EEFF",
    "aux_fill": "#E7DCFF",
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
    "avg_line": "#94A3B8",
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
) -> int:
    pts = rounded_rect_points(x1, y1, x2, y2, radius)
    return canvas.create_polygon(pts, fill=fill, outline=outline, width=width, smooth=False)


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
    """Crisp vector-drawn rounded button with semantic variants."""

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
        self._text = text
        self._command = command
        self._variant = variant
        self._state = "normal"
        self._hovered = False
        self._pressed = False
        self._radius = max(4, round(radius * scale))
        self._font = fonts.ui_font(font_size, bold)
        self._theme = DARK_THEME
        self._parent_bg = DARK_THEME["bg"]

        super().__init__(
            parent,
            width=max(24, round(width * scale)),
            height=max(22, round(height * scale)),
            highlightthickness=0,
            bd=0,
            cursor="hand2",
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

    def configure(self, cnf=None, **kw):
        changed = False
        if "text" in kw:
            val = kw.pop("text")
            if val != self._text:
                self._text = val
                changed = True
        if "state" in kw:
            val = kw.pop("state")
            if val != self._state:
                self._state = val
                if val == "disabled":
                    self._hovered = False
                    self._pressed = False
                super().configure(cursor="arrow" if val == "disabled" else "hand2")
                changed = True
        if "variant" in kw:
            val = kw.pop("variant")
            if val != self._variant:
                self._variant = val
                changed = True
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

    def _on_enter(self, _e) -> None:
        if self._state != "disabled":
            self._hovered = True
            self._redraw()

    def _on_leave(self, _e) -> None:
        self._hovered = False
        self._pressed = False
        self._redraw()

    def _on_press(self, _e) -> None:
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


class DeviceSelector(tk.Canvas):
    """Custom themed BLE device dropdown selector (no ugly OS white combobox)."""

    def __init__(
        self,
        parent: tk.Misc,
        fonts: FontKit,
        scale: float,
        on_change: Optional[Callable[[], None]] = None,
        *,
        width: int = 310,
        height: int = 34,
    ) -> None:
        self._fonts = fonts
        self._scale = scale
        self._on_change = on_change
        self._values: list[str] = []
        self._index = -1
        self._state = "readonly"
        self._hovered = False
        self._popup: Optional[tk.Toplevel] = None
        self._theme = DARK_THEME
        self._radius = max(5, round(8 * scale))

        super().__init__(
            parent,
            width=round(width * scale),
            height=round(height * scale),
            highlightthickness=0,
            bd=0,
            cursor="hand2",
        )
        self.bind("<Configure>", lambda _e: self._redraw())
        self.bind("<Enter>", self._on_enter)
        self.bind("<Leave>", self._on_leave)
        self.bind("<Button-1>", self._toggle_popup)

    def set_theme(self, theme: dict, parent_bg: str) -> None:
        self._theme = theme
        super().configure(bg=parent_bg)
        self._close_popup()
        self._redraw()

    def set_values(self, values: list[str]) -> None:
        self._values = list(values)
        self._index = 0 if self._values else -1
        self._redraw()

    def current(self, index: Optional[int] = None) -> int:
        if index is not None:
            self._index = index if 0 <= index < len(self._values) else -1
            self._redraw()
        return self._index

    def set(self, value: str) -> None:
        if value in self._values:
            self._index = self._values.index(value)
        else:
            self._index = -1
        self._redraw()

    def configure(self, cnf=None, **kw):
        changed = False
        if "values" in kw:
            self._values = list(kw.pop("values"))
            if self._index >= len(self._values):
                self._index = -1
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
        text = self._values[self._index] if 0 <= self._index < len(self._values) else ""
        fg = t["text_muted"] if (disabled or not text) else t["text"]

        draw_rounded_rect(self, 1, 1, w - 1, h - 1, self._radius, fill=fill, outline=border, width=1)
        display = text or "选择 DM40A 蓝牙万用表…"
        max_chars = max(14, int((w - 36 * self._scale) / (7.2 * self._scale)))
        if len(display) > max_chars:
            display = display[: max_chars - 1] + "…"
        self.create_text(
            round(12 * self._scale), h / 2, text=display, anchor="w", fill=fg,
            font=self._fonts.mono_font(9) if text else self._fonts.ui_font(9),
        )
        cx = w - round(14 * self._scale)
        cy = h / 2
        d = round(3.5 * self._scale)
        self.create_line(
            cx - d, cy - d / 2, cx, cy + d / 2, cx + d, cy - d / 2,
            fill=t["text_muted"] if disabled else t["text_secondary"],
            width=max(1.4, 1.4 * self._scale),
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

        for idx, val in enumerate(self._values):
            is_sel = idx == self._index
            row = tk.Label(
                inner,
                text=val,
                anchor="w",
                padx=round(10 * self._scale),
                pady=round(6 * self._scale),
                bg=t["accent_soft"] if is_sel else t["popup_bg"],
                fg=t["accent"] if is_sel else t["text"],
                font=self._fonts.mono_font(9, bold=is_sel),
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
            row.bind("<Button-1>", lambda _e, i=idx: self._select(i))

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

    def _select(self, index: int) -> None:
        self._index = index
        self._close_popup()
        if self._on_change is not None:
            self._on_change()

    def _close_popup(self) -> None:
        if self._popup is not None:
            try:
                self._popup.destroy()
            except tk.TclError:
                pass
            self._popup = None
            self._redraw()


# ---------------------------------------------------------------------------
# Background BLE Worker (strictly preserved)
# ---------------------------------------------------------------------------

class BluetoothJob:
    """Own one asyncio operation in a background thread."""

    def __init__(self, operation, events):
        self.cancel_requested = False
        self.task = None
        self.loop = None
        Thread(target=self.run, args=(operation, events), daemon=True).start()

    def run(self, operation, events):
        async def work():
            self.loop = asyncio.get_running_loop()
            self.task = asyncio.current_task()
            if not self.cancel_requested:
                return await operation()

        result = None
        try:
            result = asyncio.run(work())
        except asyncio.CancelledError:
            pass
        except ModuleNotFoundError:
            events.put(("error", "缺少 BLE 依赖。请按使用说明安装 requirements.txt。"))
        except Exception as exc:
            events.put(("error", str(exc) or type(exc).__name__))
        finally:
            events.put(("done", result))

    def cancel(self):
        self.cancel_requested = True
        if self.task is not None and not self.loop.is_closed():
            try:
                self.loop.call_soon_threadsafe(self.task.cancel)
            except RuntimeError:
                pass  # The operation finished while the window requested cancellation.


# ---------------------------------------------------------------------------
# Main Precision Multimeter HMI Window
# ---------------------------------------------------------------------------

def _mode_color_keys(mode_name: str, overload: bool) -> tuple[str, str, str]:
    if overload:
        return "danger", "danger_soft", "danger_soft"
    if "电流" in mode_name:
        return "curr_fg", "curr_soft", "curr_fill"
    if "电阻" in mode_name or "通断" in mode_name:
        return "ohm_fg", "ohm_soft", "ohm_fill"
    if any(k in mode_name for k in ("电容", "频率", "温度")):
        return "aux_fg", "aux_soft", "aux_fill"
    return "volt_fg", "volt_soft", "volt_fill"


class MeterWindow:
    def __init__(self, root: tk.Tk, *, theme_name: str = "dark", autoscan: bool = True) -> None:
        self.root = root
        self.job: Optional[BluetoothJob] = None
        self.closing = False
        self.events: SimpleQueue = SimpleQueue()
        self.devices: list = []
        self.last_read: Optional[float] = None
        self.samples: deque[tuple[float, Optional[Decimal]]] = deque()
        self.group: Optional[tuple[str, str]] = None
        self.count = 0
        self.total = Decimal(0)
        self.minimum: Optional[Decimal] = None
        self.maximum: Optional[Decimal] = None
        self._active_mode = ""
        self._active_range = ""
        self._active_unit = ""
        self._active_overload = False
        self._active_flags: tuple[str, ...] = ()
        self._status_level = "idle"  # idle / scanning / ok / warn / error
        self._rx_blink = False
        self._flag_pills: list[tk.Label] = []

        self._dpi = max(1.0, min(2.0, root.winfo_fpixels("1i") / 96.0))
        self._fonts = FontKit(root)
        self._theme = DARK_THEME if theme_name == "dark" else LIGHT_THEME

        self.status_var = tk.StringVar(root, "等待扫描 DM40A 蓝牙万用表")
        self.mode_pill_var = tk.StringVar(root, "BLE · STANDBY")
        self.mode_var = tk.StringVar(root, "待机 · 等待读数")
        self.range_var = tk.StringVar(root, "")
        self.digits_var = tk.StringVar(root, "—")
        self.unit_var = tk.StringVar(root, "")
        self.sample_badge_var = tk.StringVar(root, "采样 0")
        self.min_var = tk.StringVar(root, "—")
        self.avg_var = tk.StringVar(root, "—")
        self.max_var = tk.StringVar(root, "—")
        self.pp_var = tk.StringVar(root, "—")
        self.chart_meta_var = tk.StringVar(root, "最近 60 秒 · 4 Hz 轮询")

        self.build_interface()
        self._apply_theme()
        self.root.after(80, self.drain_events)
        if autoscan:
            self.root.after(150, lambda: self.scan(autoconnect=True) if self.job is None else None)

    def _px(self, value: float) -> int:
        return max(1, round(value * self._dpi))

    def _set_window_icon(self) -> None:
        """Crisp programmatic multimeter waveform icon replacing the default Tk feather."""
        try:
            size = 32
            img = tk.PhotoImage(width=size, height=size)
            bg = "#0F172A"
            border = "#334155"
            cyan = "#38BDF8"
            ok = "#10B981"
            rows = []
            for y in range(size):
                row = []
                for x in range(size):
                    dx = max(4 - x, 0, x - (size - 5))
                    dy = max(4 - y, 0, y - (size - 5))
                    dist = math.hypot(dx, dy)
                    row.append(border if 3.6 < dist <= 4.6 else bg)
                rows.append("{" + " ".join(row) + "}")
            img.put(" ".join(rows))
            # Stylized multimeter screen bar + live pulse glyph
            for y in range(7, 13):
                for x in range(7, 25):
                    img.put(cyan, (x, y))
            for y in range(18, 25):
                for x in range(8, 13):
                    img.put(ok, (x, y))
            for y in range(18, 25):
                for x in range(19, 24):
                    img.put("#F59E0B", (x, y))
            self._app_icon = img
            self.root.iconphoto(True, img)
        except tk.TclError:
            pass

    def build_interface(self) -> None:
        self.root.title("DM40A · 蓝牙数字万用表上位机")
        self._set_window_icon()
        self.root.geometry(f"{self._px(940)}x{self._px(685)}")
        self.root.minsize(self._px(840), self._px(620))
        self.root.protocol("WM_DELETE_WINDOW", self.close)

        self._body = tk.Frame(self.root, padx=self._px(18), pady=self._px(14))
        self._body.pack(fill="both", expand=True)

        # 1. Top Command Header Bar
        self._header = tk.Frame(self._body)
        self._header.pack(fill="x", pady=(0, self._px(9)))

        self._brand = tk.Frame(self._header)
        self._brand.pack(side="left")
        self._brand_title = tk.Label(
            self._brand, text="DM40A", font=self._fonts.tech_font(16, bold=True)
        )
        self._brand_title.pack(side="left")

        self._mode_pill = tk.Label(
            self._brand,
            textvariable=self.mode_pill_var,
            font=self._fonts.mono_font(8, bold=True),
            padx=self._px(8),
            pady=self._px(2),
        )
        self._mode_pill.pack(side="left", padx=(self._px(10), 0))

        self._toolbar = tk.Frame(self._header)
        self._toolbar.pack(side="right")

        self.device_box = DeviceSelector(
            self._toolbar, self._fonts, self._dpi, on_change=self.update_controls,
            width=265, height=32,
        )
        self.device_box.pack(side="left", padx=(0, self._px(6)))

        self.scan_button = ModernButton(
            self._toolbar, "↻ 扫描", self.scan, self._fonts, self._dpi,
            variant="neutral", width=72, height=32, font_size=9, bold=False,
        )
        self.scan_button.pack(side="left", padx=(0, self._px(6)))

        self.connect_button = ModernButton(
            self._toolbar, "连接", self.connect, self._fonts, self._dpi,
            variant="connect", width=68, height=32, font_size=9, bold=True,
        )
        self.connect_button.pack(side="left", padx=(0, self._px(6)))

        self.disconnect_button = ModernButton(
            self._toolbar, "断开", self.disconnect, self._fonts, self._dpi,
            variant="disconnect", width=68, height=32, font_size=9, bold=True,
        )
        self.disconnect_button.pack(side="left", padx=(0, self._px(8)))

        self._theme_button = ModernButton(
            self._toolbar, "☀ 浅色", self.toggle_theme, self._fonts, self._dpi,
            variant="neutral", width=70, height=32, font_size=9, bold=False,
        )
        self._theme_button.pack(side="left")

        # 2. Live Link Status Strip
        self._status_bar = tk.Frame(
            self._body, highlightthickness=1, bd=0, padx=self._px(14), pady=self._px(6)
        )
        self._status_bar.pack(fill="x", pady=(0, self._px(11)))

        self._link_dot = tk.Canvas(
            self._status_bar, width=self._px(10), height=self._px(10), highlightthickness=0, bd=0
        )
        self._link_dot.pack(side="left", padx=(0, self._px(8)))

        self._status_lbl = tk.Label(
            self._status_bar, textvariable=self.status_var, font=self._fonts.ui_font(9, bold=True)
        )
        self._status_lbl.pack(side="left")

        self._sample_badge = tk.Label(
            self._status_bar,
            textvariable=self.sample_badge_var,
            font=self._fonts.mono_font(8, bold=True),
            padx=self._px(8),
            pady=self._px(2),
        )
        self._sample_badge.pack(side="right")

        self._ble_tag = tk.Label(
            self._status_bar, text="BLE GATT · FFF0", font=self._fonts.mono_font(8)
        )
        self._ble_tag.pack(side="right", padx=(0, self._px(10)))

        # 3. Hero Multimeter Readout Card
        self._hero_card = tk.Frame(self._body, highlightthickness=1, bd=0)
        self._hero_card.pack(fill="x", pady=(0, self._px(11)))

        self._accent_strip = tk.Frame(self._hero_card, height=max(3, self._px(3)))
        self._accent_strip.pack(fill="x", side="top")

        self._hero_inner = tk.Frame(
            self._hero_card, padx=self._px(20), pady=self._px(14)
        )
        self._hero_inner.pack(fill="x")

        # Hero header: mode badge + range + right flag pills
        self._hero_hdr = tk.Frame(self._hero_inner)
        self._hero_hdr.pack(fill="x")

        self._mode_badge = tk.Label(
            self._hero_hdr,
            textvariable=self.mode_var,
            font=self._fonts.ui_font(9, bold=True),
            padx=self._px(9),
            pady=self._px(2),
        )
        self._mode_badge.pack(side="left")

        self._range_lbl = tk.Label(
            self._hero_hdr, textvariable=self.range_var, font=self._fonts.mono_font(9)
        )
        self._range_lbl.pack(side="left", padx=(self._px(10), 0))

        self._flags_box = tk.Frame(self._hero_hdr)
        self._flags_box.pack(side="right")

        # Giant Primary Digits + Unit
        self._display_row = tk.Frame(self._hero_inner)
        self._display_row.pack(fill="x", pady=(self._px(8), self._px(12)))

        self._digits_lbl = tk.Label(
            self._display_row,
            textvariable=self.digits_var,
            font=self._fonts.mono_font(50, bold=True),
            anchor="w",
        )
        self._digits_lbl.pack(side="left")

        self._unit_lbl = tk.Label(
            self._display_row,
            textvariable=self.unit_var,
            font=self._fonts.tech_font(24, bold=False),
            anchor="sw",
        )
        self._unit_lbl.pack(side="left", padx=(self._px(10), 0), pady=(self._px(22), 0))

        # 4-Tile Recessed Statistics Bar (MIN / AVG / MAX / P-P)
        self._stats_row = tk.Frame(self._hero_inner)
        self._stats_row.pack(fill="x")
        for col in range(4):
            self._stats_row.columnconfigure(col, weight=1, uniform="stat")

        self._stat_tiles: list[tuple[tk.Frame, tk.Label, tk.Label]] = []
        stat_specs = (
            ("最小值 MIN", self.min_var),
            ("平均值 AVG", self.avg_var),
            ("最大值 MAX", self.max_var),
            ("峰峰值 P-P", self.pp_var),
        )
        for col, (caption, var) in enumerate(stat_specs):
            pad_l = 0 if col == 0 else self._px(5)
            pad_r = 0 if col == 3 else self._px(5)
            tile = tk.Frame(
                self._stats_row,
                highlightthickness=1,
                bd=0,
                padx=self._px(12),
                pady=self._px(8),
            )
            tile.grid(row=0, column=col, sticky="ew", padx=(pad_l, pad_r))
            cap_lbl = tk.Label(tile, text=caption, font=self._fonts.ui_font(8), anchor="w")
            cap_lbl.pack(fill="x")
            val_lbl = tk.Label(
                tile, textvariable=var, font=self._fonts.mono_font(12, bold=True), anchor="w"
            )
            val_lbl.pack(fill="x", pady=(self._px(2), 0))
            self._stat_tiles.append((tile, cap_lbl, val_lbl))

        # 4. Real-Time 60-Second Trend Card
        self._trend_card = tk.Frame(self._body, highlightthickness=1, bd=0)
        self._trend_card.pack(fill="both", expand=True)

        self._trend_inner = tk.Frame(
            self._trend_card, padx=self._px(16), pady=self._px(12)
        )
        self._trend_inner.pack(fill="both", expand=True)

        self._trend_hdr = tk.Frame(self._trend_inner)
        self._trend_hdr.pack(fill="x", pady=(0, self._px(8)))

        self._trend_title = tk.Label(
            self._trend_hdr, text="实时趋势波形", font=self._fonts.ui_font(10, bold=True)
        )
        self._trend_title.pack(side="left")

        self._trend_meta = tk.Label(
            self._trend_hdr, textvariable=self.chart_meta_var, font=self._fonts.mono_font(8)
        )
        self._trend_meta.pack(side="left", padx=(self._px(12), 0))

        self._reset_btn = ModernButton(
            self._trend_hdr, "↺ 清空趋势与统计", self.reset_samples, self._fonts, self._dpi,
            variant="neutral", width=132, height=28, radius=7, font_size=8, bold=False,
        )
        self._reset_btn.pack(side="right")

        self.chart = tk.Canvas(self._trend_inner, highlightthickness=0, bd=0)
        self.chart.pack(fill="both", expand=True)
        self.chart.bind("<Configure>", lambda _e: self.draw_chart())

        self.update_controls()

    # -- Theme Engine -------------------------------------------------------

    def toggle_theme(self) -> None:
        self._theme = LIGHT_THEME if self._theme["is_dark"] else DARK_THEME
        self._apply_theme()
        self.draw_chart()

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
        self._toolbar.configure(bg=bg)
        self._brand_title.configure(bg=bg, fg=t["text"])

        self.device_box.set_theme(t, bg)
        self.scan_button.set_theme(t, bg)
        self.connect_button.set_theme(t, bg)
        self.disconnect_button.set_theme(t, bg)
        self._theme_button.configure(text="☀ 浅色" if t["is_dark"] else "☾ 深色")
        self._theme_button.set_theme(t, bg)

        # Status bar
        self._status_bar.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        self._link_dot.configure(bg=surf)
        self._ble_tag.configure(bg=surf, fg=t["text_muted"])
        self._sample_badge.configure(bg=well, fg=t["text_secondary"])
        self._apply_status_colors()

        # Hero readout card
        self._hero_card.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        self._hero_inner.configure(bg=surf)
        self._hero_hdr.configure(bg=surf)
        self._flags_box.configure(bg=surf)
        self._display_row.configure(bg=surf)
        self._stats_row.configure(bg=surf)
        self._range_lbl.configure(bg=surf, fg=t["text_secondary"])
        self._unit_lbl.configure(bg=surf, fg=t["text_secondary"])
        self._apply_mode_accent()
        self._render_flag_pills()

        for tile, cap_lbl, val_lbl in self._stat_tiles:
            tile.configure(bg=well, highlightbackground=border, highlightcolor=border)
            cap_lbl.configure(bg=well, fg=t["text_muted"])
            val_lbl.configure(bg=well, fg=t["text"])

        # Trend card
        self._trend_card.configure(bg=surf, highlightbackground=border, highlightcolor=border)
        self._trend_inner.configure(bg=surf)
        self._trend_hdr.configure(bg=surf)
        self._trend_title.configure(bg=surf, fg=t["text"])
        self._trend_meta.configure(bg=surf, fg=t["text_muted"])
        self._reset_btn.set_theme(t, surf)
        self.chart.configure(bg=surf)

    def _apply_mode_accent(self) -> None:
        t = self._theme
        fg_key, soft_key, _ = _mode_color_keys(self._active_mode, self._active_overload)
        accent = t[fg_key]
        soft = t[soft_key]
        self._accent_strip.configure(bg=accent if self._active_mode else t["border_strong"])
        self._digits_lbl.configure(bg=t["surface"], fg=accent if self._active_mode else t["text_muted"])
        if self._active_mode:
            self._mode_badge.configure(bg=soft, fg=accent)
            self._mode_pill.configure(bg=soft, fg=accent)
            self.mode_pill_var.set(f"BLE · {self._active_mode}")
        else:
            self._mode_badge.configure(bg=t["well"], fg=t["text_secondary"])
            self._mode_pill.configure(bg=t["surface"], fg=t["text_muted"])
            self.mode_pill_var.set("BLE · 正点原子")

    def _apply_status_colors(self) -> None:
        t = self._theme
        lvl = self._status_level
        if lvl == "ok":
            dot_col = t["ok"] if not self._rx_blink else t["volt_fg"]
            txt_col = t["text"]
            self._sample_badge.configure(bg=t["ok_soft"], fg=t["ok"])
        elif lvl == "error":
            dot_col = t["danger"]
            txt_col = t["danger"]
            self._sample_badge.configure(bg=t["danger_soft"], fg=t["danger"])
        elif lvl == "warn":
            dot_col = t["warn"]
            txt_col = t["warn"]
            self._sample_badge.configure(bg=t["warn_soft"], fg=t["warn"])
        elif lvl == "scanning":
            dot_col = t["accent"]
            txt_col = t["text"]
            self._sample_badge.configure(bg=t["accent_soft"], fg=t["accent"])
        else:
            dot_col = t["text_muted"]
            txt_col = t["text_secondary"]
            self._sample_badge.configure(bg=t["well"], fg=t["text_secondary"])

        self._status_lbl.configure(bg=t["surface"], fg=txt_col)
        c = self._link_dot
        c.delete("all")
        s = self._px(10)
        c.create_oval(1, 1, s - 1, s - 1, fill=dot_col, outline="")

    def _render_flag_pills(self) -> None:
        for lbl in self._flag_pills:
            lbl.destroy()
        self._flag_pills.clear()

        t = self._theme
        items: list[tuple[str, str, str]] = []
        if self._active_overload:
            items.append(("▲ 过载 OL", t["danger_soft"], t["danger"]))
        flag_styles = {
            "HOLD": (t["warn_soft"], t["warn"]),
            "REL": (t["accent_soft"], t["accent"]),
            "锁定": (t["aux_soft"], t["aux_fg"]),
            "充电中": (t["ok_soft"], t["ok"]),
        }
        for flag in self._active_flags:
            bg_c, fg_c = flag_styles.get(flag, (t["well"], t["text_secondary"]))
            items.append((flag, bg_c, fg_c))

        for text, bg_c, fg_c in items:
            pill = tk.Label(
                self._flags_box,
                text=text,
                font=self._fonts.mono_font(8, bold=True),
                bg=bg_c,
                fg=fg_c,
                padx=self._px(8),
                pady=self._px(2),
            )
            pill.pack(side="left", padx=(self._px(6), 0))
            self._flag_pills.append(pill)

    # -- BLE Control Logic (strictly preserved) -----------------------------

    def update_controls(self) -> None:
        idle = self.job is None
        self.scan_button.configure(state="normal" if idle else "disabled")
        self.device_box.configure(state="readonly" if idle else "disabled")
        self.connect_button.configure(
            state="normal" if idle and self.device_box.current() >= 0 else "disabled"
        )
        self.disconnect_button.configure(state="disabled" if idle else "normal")

    def set_status(self, text: str, level: str = "idle") -> None:
        self.status_var.set(text)
        self._status_level = level
        self._apply_status_colors()

    def scan(self, autoconnect: bool = False) -> None:
        self.set_status("正在扫描 DM40A 蓝牙设备…", "scanning")

        async def operation():
            return await scan_meters(), autoconnect

        self.job = BluetoothJob(operation, self.events)
        self.update_controls()

    def connect(self) -> None:
        index = self.device_box.current()
        if self.job is not None or index < 0:
            return
        name, device = self.devices[index]
        self.clear_readout()
        self.reset_samples()
        self.set_status(f"正在连接 {name}…", "scanning")

        async def operation():
            await stream_readings(
                device,
                lambda reading: self.events.put(("reading", (monotonic(), reading))),
                lambda: self.events.put(("ready", name)),
            )

        self.job = BluetoothJob(operation, self.events)
        self.update_controls()

    def disconnect(self) -> None:
        if self.job is not None:
            self.job.cancel()
        self.clear_readout()
        self.set_status("已停止蓝牙连接", "idle")

    def close(self) -> None:
        self.closing = True
        self.disconnect()
        self.root.withdraw()

    def clear_readout(self) -> None:
        self.last_read = None
        self._active_mode = ""
        self._active_range = ""
        self._active_unit = ""
        self._active_overload = False
        self._active_flags = ()
        self.mode_var.set("待机 · 等待读数")
        self.range_var.set("")
        self.digits_var.set("—")
        self.unit_var.set("")
        self._apply_mode_accent()
        self._render_flag_pills()

    def reset_samples(self) -> None:
        self.samples.clear()
        self.group = None
        self.count = 0
        self.total = Decimal(0)
        self.minimum = self.maximum = None
        self.sample_badge_var.set("采样 0")
        self.min_var.set("—")
        self.avg_var.set("—")
        self.max_var.set("—")
        self.pp_var.set("—")
        self.draw_chart()

    def show_reading(self, received: float, reading: Reading) -> None:
        self._rx_blink = not self._rx_blink
        if self.last_read is None or self._status_level != "ok":
            self.set_status("已连接 · 正在实时采样", "ok")
        else:
            self._apply_status_colors()
        self.last_read = received

        mode_changed = (
            reading.mode != self._active_mode or reading.overload != self._active_overload
        )
        flags_changed = reading.flags != self._active_flags or reading.overload != self._active_overload
        self._active_mode = reading.mode
        self._active_range = reading.meter_range
        self._active_unit = reading.unit
        self._active_overload = reading.overload
        self._active_flags = reading.flags

        self.mode_var.set(reading.mode or "测量读数")
        self.range_var.set(f"量程 {reading.meter_range}" if reading.meter_range else "")
        self.digits_var.set(reading.display)
        self.unit_var.set(reading.unit)
        if mode_changed:
            self._apply_mode_accent()
        if flags_changed:
            self._render_flag_pills()

        group = (reading.mode, reading.unit)
        if self.group != group:
            self.reset_samples()
            self.group = group

        value = reading.value
        self.samples.append((received, value))
        if value is not None:
            self.count += 1
            self.total += value
            self.minimum = value if self.minimum is None else min(self.minimum, value)
            self.maximum = value if self.maximum is None else max(self.maximum, value)
            avg = self.total / self.count
            pp = self.maximum - self.minimum
            unit_suffix = f" {reading.unit}" if reading.unit else ""
            self.sample_badge_var.set(f"采样 {self.count}")
            self.min_var.set(f"{self.minimum:f}{unit_suffix}")
            self.avg_var.set(f"{avg:.6g}{unit_suffix}")
            self.max_var.set(f"{self.maximum:f}{unit_suffix}")
            self.pp_var.set(f"{pp:f}{unit_suffix}")

    def draw_chart(self) -> None:
        chart = self.chart
        chart.delete("all")
        t = self._theme
        now = monotonic()
        while self.samples and self.samples[0][0] < now - TREND_SECONDS:
            self.samples.popleft()

        w = max(chart.winfo_width(), self._px(240))
        h = max(chart.winfo_height(), self._px(140))

        # Recessed chart well
        draw_rounded_rect(
            chart, 1, 1, w - 1, h - 1, self._px(8),
            fill=t["well"], outline=t["border"], width=1,
        )

        left = self._px(78)
        top = self._px(16)
        right = w - self._px(18)
        bottom = h - self._px(28)
        if right <= left + 20 or bottom <= top + 20:
            return

        values = [float(val) for _, val in self.samples if val is not None]
        if not values:
            for index in range(5):
                frac = index / 4.0
                gy = top + frac * (bottom - top)
                chart.create_line(left, gy, right, gy, fill=t["gridline"], dash=(2, 4))
            chart.create_text(
                (left + right) / 2, (top + bottom) / 2,
                text="等待有效测量数据…", fill=t["text_muted"], font=self._fonts.ui_font(10),
            )
            return

        low, high = min(values), max(values)
        margin = (high - low) * 0.12 or max(abs(high) * 0.005, 1e-6)
        low, high = low - margin, high + margin
        if min(values) >= 0.0 and low < 0.0 and min(values) <= (high - low) * 0.25:
            low = 0.0
        span = max(1e-9, high - low)

        # Grid & Axes
        for index in range(5):
            frac = index / 4.0
            x = left + frac * (right - left)
            y = top + frac * (bottom - top)
            chart.create_line(left, y, right, y, fill=t["gridline"], dash=(2, 4))
            chart.create_line(x, top, x, bottom, fill=t["gridline"], dash=(2, 4))
            chart.create_text(
                left - self._px(8), y,
                text=f"{high - frac * span:.5g}",
                anchor="e", fill=t["text_muted"], font=self._fonts.mono_font(8),
            )
            chart.create_text(
                x, bottom + self._px(7),
                text=f"{(frac - 1) * TREND_SECONDS:g}s",
                anchor="n", fill=t["text_muted"], font=self._fonts.mono_font(8),
            )

        # Split samples into contiguous segments (respecting OL and stale gaps)
        fg_key, _, fill_key = _mode_color_keys(self._active_mode, False)
        line_col = t[fg_key]
        fill_col = t[fill_key]

        segments: list[list[tuple[float, float]]] = []
        current_seg: list[tuple[float, float]] = []
        last_ts: Optional[float] = None
        for timestamp, value in self.samples:
            if value is None:
                if current_seg:
                    segments.append(current_seg)
                    current_seg = []
                last_ts = None
                continue
            x = right + (timestamp - now) / TREND_SECONDS * (right - left)
            x = max(left, min(right, x))
            y = bottom - (float(value) - low) / span * (bottom - top)
            if last_ts is not None and timestamp - last_ts > STALE_SECONDS:
                if current_seg:
                    segments.append(current_seg)
                    current_seg = []
            current_seg.append((x, y))
            last_ts = timestamp
        if current_seg:
            segments.append(current_seg)

        # Render shaded fill polygons then crisp traces
        for seg in segments:
            if len(seg) >= 2:
                flat = [coord for pt in seg for coord in pt]
                poly = [seg[0][0], bottom] + flat + [seg[-1][0], bottom]
                chart.create_polygon(poly, fill=fill_col, outline="")
                chart.create_line(
                    *flat, fill=line_col, width=max(1.8, 2.0 * self._dpi),
                    capstyle="round", joinstyle="round",
                )
            elif len(seg) == 1:
                px_x, px_y = seg[0]
                r = self._px(2.5)
                chart.create_oval(px_x - r, px_y - r, px_x + r, px_y + r, fill=line_col, outline="")

        # Subtle dashed average reference line drawn cleanly above fill
        if self.count > 0:
            avg_val = float(self.total / self.count)
            if low <= avg_val <= high:
                ay = bottom - (avg_val - low) / span * (bottom - top)
                chart.create_line(left, ay, right, ay, fill=t["avg_line"], dash=(5, 4), width=1)
                tag_txt = f"AVG {avg_val:.5g}"
                lbl_id = chart.create_text(
                    left + self._px(8), ay - self._px(8),
                    text=tag_txt, anchor="w",
                    fill=t["text_secondary"], font=self._fonts.mono_font(7, bold=True),
                )
                bx1, by1, bx2, by2 = chart.bbox(lbl_id)
                pad = self._px(3)
                bg_id = draw_rounded_rect(
                    chart, bx1 - pad, by1 - 1, bx2 + pad, by2 + 1, self._px(3),
                    fill=t["well"], outline=t["border"], width=1,
                )
                chart.tag_lower(bg_id, lbl_id)

        # Live glowing tip dot on the latest valid point
        if segments and segments[-1]:
            lx, ly = segments[-1][-1]
            r = self._px(3.5)
            chart.create_oval(
                lx - r, ly - r, lx + r, ly + r, fill=line_col, outline=t["well"], width=1.5
            )

    def drain_events(self) -> None:
        autoconnect = False
        try:
            while True:
                event, data = self.events.get_nowait()
                if event == "done":
                    cancelled = self.job.cancel_requested if self.job is not None else True
                    self.job = None
                    if data is not None and not cancelled:
                        autoconnect = self.show_devices(*data)
                    self.update_controls()
                elif self.job is not None and self.job.cancel_requested:
                    continue
                elif event == "ready":
                    self.set_status(f"已连接 {data} · 等待首帧读数", "scanning")
                elif event == "reading":
                    self.show_reading(*data)
                elif event == "error":
                    self.clear_readout()
                    self.set_status(f"蓝牙通信失败 · {data}", "error")
        except Empty:
            pass

        if self.closing and self.job is None:
            self.root.destroy()
            return
        if autoconnect and self.job is None:
            self.connect()
        if self.last_read is not None and monotonic() - self.last_read > STALE_SECONDS:
            self.clear_readout()
            self.set_status("等待新读数 · 蓝牙响应超时", "warn")
        self.draw_chart()
        self.root.after(120, self.drain_events)

    def show_devices(self, devices: list, auto: bool) -> bool:
        self.devices = devices
        self.device_box.set_values([f"{name} · {device.address}" for name, device in devices])
        if not devices:
            self.device_box.set("")
            self.set_status("未找到 DM40A，请开启万用表蓝牙并断开其他已连接应用", "warn")
            self.update_controls()
            return False
        self.device_box.current(0)
        self.set_status(f"已发现 {len(devices)} 台 DM40A，可选择后点击「连接」", "idle")
        self.update_controls()
        return auto and len(devices) == 1


if __name__ == "__main__":
    enable_windows_dpi_awareness()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--theme", choices=("dark", "light"), default="dark", help="Initial color theme"
    )
    parser.add_argument(
        "--no-autoscan", action="store_true", help="Do not scan BLE devices automatically on startup"
    )
    args = parser.parse_args()
    root = tk.Tk()
    MeterWindow(root, theme_name=args.theme, autoscan=not args.no_autoscan)
    root.mainloop()
