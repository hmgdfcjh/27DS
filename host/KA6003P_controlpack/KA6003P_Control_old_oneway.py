#!/usr/bin/env python3
"""KORAD KA6003P one-way serial transmitter.

This version never queries the power supply. It only opens the selected COM
port and sends these documented commands:

    VSET1:<voltage>
    ISET1:<current>
    OUT0 / OUT1
    OCP0 / OCP1

There is no *IDN?, VOUT1?, IOUT1?, VSET1?, ISET1? or STATUS? polling.
The GUI reports only what this program sent; it does not claim that the power
supply received or applied the command.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
from dataclasses import dataclass
from datetime import datetime
import json
import os
from pathlib import Path
import queue
import threading
import time
from typing import Any, Callable
import winreg

import tkinter as tk
from tkinter import messagebox, ttk


APP_DIR = Path(__file__).resolve().parent
LAST_COMMAND_PATH = APP_DIR / "ka6003p_last_command.json"
DEFAULT_BAUD = 9600
MAX_VOLTAGE = 60.0
MAX_CURRENT = 3.0
CHANNEL = 1


class PowerSupplyError(RuntimeError):
    """User-facing serial or input error."""


@dataclass(frozen=True)
class SerialPortInfo:
    port: str
    source: str

    @property
    def label(self) -> str:
        if (
            self.source.upper().startswith("USB SERIAL DEVICE")
            or self.source.startswith("USB 串行设备")
            or self.source.upper() in (r"\DEVICE\USBSER000", "USBSER000")
        ):
            return f"{self.port}  —  USB 串行设备"
        return f"{self.port}  —  {self.source}"


def _port_sort_key(port: str) -> tuple[int, str]:
    suffix = port.upper().removeprefix("COM")
    return (int(suffix) if suffix.isdigit() else 99999, port)


def discover_serial_ports() -> list[SerialPortInfo]:
    """Read Windows' current COM-port map using the standard library."""
    found: dict[str, SerialPortInfo] = {}
    try:
        key = winreg.OpenKey(
            winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM"
        )
    except OSError:
        return []
    try:
        index = 0
        while True:
            try:
                name, value, _ = winreg.EnumValue(key, index)
            except OSError:
                break
            index += 1
            port = str(value).upper()
            if port.startswith("COM"):
                found[port] = SerialPortInfo(port=port, source=name)
    finally:
        winreg.CloseKey(key)
    return sorted(found.values(), key=lambda item: _port_sort_key(item.port))


def choose_default_port(explicit: str | None = None) -> str:
    if explicit:
        return explicit.upper()
    ports = discover_serial_ports()
    usb_ports = [
        item
        for item in ports
        if item.source.upper().startswith("USB SERIAL DEVICE")
        or item.source.startswith("USB 串行设备")
    ]
    if not usb_ports:
        usb_ports = [
            item
            for item in ports
            if item.source.upper() in (r"\DEVICE\USBSER000", "USBSER000")
        ]
    if usb_ports:
        return usb_ports[0].port
    if ports:
        return ports[0].port
    raise PowerSupplyError("没有检测到串口，请检查 USB 连接和设备驱动")


if os.name == "nt":
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
else:
    kernel32 = None


class DCB(ctypes.Structure):
    _fields_ = [
        ("DCBlength", wintypes.DWORD),
        ("BaudRate", wintypes.DWORD),
        ("Flags", wintypes.DWORD),
        ("wReserved", wintypes.WORD),
        ("XonLim", wintypes.WORD),
        ("XoffLim", wintypes.WORD),
        ("ByteSize", ctypes.c_ubyte),
        ("Parity", ctypes.c_ubyte),
        ("StopBits", ctypes.c_ubyte),
        ("XonChar", ctypes.c_char),
        ("XoffChar", ctypes.c_char),
        ("ErrorChar", ctypes.c_char),
        ("EofChar", ctypes.c_char),
        ("EvtChar", ctypes.c_char),
        ("wReserved1", wintypes.WORD),
    ]


class COMMTIMEOUTS(ctypes.Structure):
    _fields_ = [
        ("ReadIntervalTimeout", wintypes.DWORD),
        ("ReadTotalTimeoutMultiplier", wintypes.DWORD),
        ("ReadTotalTimeoutConstant", wintypes.DWORD),
        ("WriteTotalTimeoutMultiplier", wintypes.DWORD),
        ("WriteTotalTimeoutConstant", wintypes.DWORD),
    ]


if kernel32 is not None:
    kernel32.CreateFileW.argtypes = [
        wintypes.LPCWSTR,
        wintypes.DWORD,
        wintypes.DWORD,
        wintypes.LPVOID,
        wintypes.DWORD,
        wintypes.DWORD,
        wintypes.HANDLE,
    ]
    kernel32.CreateFileW.restype = wintypes.HANDLE
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel32.CloseHandle.restype = wintypes.BOOL
    kernel32.GetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
    kernel32.GetCommState.restype = wintypes.BOOL
    kernel32.SetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
    kernel32.SetCommState.restype = wintypes.BOOL
    kernel32.SetCommTimeouts.argtypes = [
        wintypes.HANDLE,
        ctypes.POINTER(COMMTIMEOUTS),
    ]
    kernel32.SetCommTimeouts.restype = wintypes.BOOL
    kernel32.SetupComm.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
    kernel32.SetupComm.restype = wintypes.BOOL
    kernel32.PurgeComm.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel32.PurgeComm.restype = wintypes.BOOL
    kernel32.WriteFile.argtypes = [
        wintypes.HANDLE,
        wintypes.LPCVOID,
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
        wintypes.LPVOID,
    ]
    kernel32.WriteFile.restype = wintypes.BOOL


def _windows_error(action: str) -> PowerSupplyError:
    code = ctypes.get_last_error()
    message = ctypes.FormatError(code).strip()
    return PowerSupplyError(f"{action}失败（Windows 错误 {code}：{message}）")


class WindowsSerialTransmitter:
    """Write-only Windows serial connection; no receive method exists."""

    GENERIC_READ = 0x80000000
    GENERIC_WRITE = 0x40000000
    OPEN_EXISTING = 3
    PURGE_TXCLEAR = 0x0004
    PURGE_RXCLEAR = 0x0008
    INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

    def __init__(self, port: str, baud: int = DEFAULT_BAUD) -> None:
        self.port = port.upper()
        self.baud = baud
        self.handle: int | None = None
        self.lock = threading.RLock()

    def open(self) -> None:
        if os.name != "nt" or kernel32 is None:
            raise PowerSupplyError("本程序的免依赖串口功能仅支持 Windows")
        if self.handle is not None:
            return
        handle = kernel32.CreateFileW(
            rf"\\.\{self.port}",
            self.GENERIC_READ | self.GENERIC_WRITE,
            0,
            None,
            self.OPEN_EXISTING,
            0,
            None,
        )
        if handle == self.INVALID_HANDLE_VALUE:
            raise _windows_error(f"打开 {self.port}")
        self.handle = handle
        try:
            kernel32.SetupComm(handle, 1024, 1024)
            dcb = DCB()
            dcb.DCBlength = ctypes.sizeof(DCB)
            if not kernel32.GetCommState(handle, ctypes.byref(dcb)):
                raise _windows_error("读取串口配置")
            dcb.BaudRate = self.baud
            dcb.Flags = 0x00000001 | 0x00000010 | 0x00001000
            dcb.ByteSize = 8
            dcb.Parity = 0
            dcb.StopBits = 0
            if not kernel32.SetCommState(handle, ctypes.byref(dcb)):
                raise _windows_error("设置串口为 9600 8N1")
            timeouts = COMMTIMEOUTS(
                ReadIntervalTimeout=0xFFFFFFFF,
                ReadTotalTimeoutMultiplier=0,
                ReadTotalTimeoutConstant=0,
                WriteTotalTimeoutMultiplier=0,
                WriteTotalTimeoutConstant=500,
            )
            if not kernel32.SetCommTimeouts(handle, ctypes.byref(timeouts)):
                raise _windows_error("设置串口超时")
            self.purge()
        except Exception:
            self.close()
            raise

    def close(self) -> None:
        handle, self.handle = self.handle, None
        if handle is not None and kernel32 is not None:
            kernel32.CloseHandle(handle)

    def purge(self) -> None:
        if self.handle is None or kernel32 is None:
            raise PowerSupplyError("串口尚未打开")
        if not kernel32.PurgeComm(
            self.handle, self.PURGE_RXCLEAR | self.PURGE_TXCLEAR
        ):
            raise _windows_error("清空串口缓冲区")

    def send(self, command: str) -> None:
        """Send ASCII exactly as documented, without CR or LF."""
        if self.handle is None or kernel32 is None:
            raise PowerSupplyError("串口尚未打开")
        data = command.encode("ascii")
        buffer = ctypes.create_string_buffer(data)
        written = wintypes.DWORD()
        with self.lock:
            self.purge()
            if not kernel32.WriteFile(
                self.handle, buffer, len(data), ctypes.byref(written), None
            ):
                raise _windows_error("发送串口命令")
            if written.value != len(data):
                raise PowerSupplyError("串口命令没有完整发送")
            # A short spacing protects consecutive commands without waiting
            # for any response from the power supply.
            time.sleep(0.04)


def validate_voltage(value: float) -> None:
    if not 0.0 <= value <= MAX_VOLTAGE:
        raise PowerSupplyError(f"电压必须在 0～{MAX_VOLTAGE:g} V 之间")


def validate_current(value: float) -> None:
    if not 0.0 <= value <= MAX_CURRENT:
        raise PowerSupplyError(f"电流必须在 0～{MAX_CURRENT:g} A 之间")


def voltage_command(value: float) -> str:
    validate_voltage(value)
    return f"VSET{CHANNEL}:{value:05.2f}"


def current_command(value: float) -> str:
    validate_current(value)
    return f"ISET{CHANNEL}:{value:.3f}"


def atomic_write_json(path: Path, value: dict[str, Any]) -> None:
    body = json.dumps(value, ensure_ascii=False, indent=2).encode("utf-8")
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(body)
    os.replace(temporary, path)


def record_sent_commands(port: str, commands: list[str]) -> dict[str, Any]:
    record = {
        "status": "sent_unverified",
        "timestamp": datetime.now().astimezone().isoformat(timespec="milliseconds"),
        "port": port,
        "baud": DEFAULT_BAUD,
        "commands": commands,
        "note": "单向发送模式：程序没有读取电源回执或实际状态",
    }
    atomic_write_json(LAST_COMMAND_PATH, record)
    return record


class KA6003PTransmitter:
    """Allowed one-way command surface. There is intentionally no query API."""

    def __init__(self, port: str) -> None:
        self.port = port.upper()
        self.serial = WindowsSerialTransmitter(self.port, DEFAULT_BAUD)

    def open(self) -> None:
        self.serial.open()

    def close(self) -> None:
        self.serial.close()

    def send_commands(self, commands: list[str]) -> dict[str, Any]:
        for command in commands:
            self.serial.send(command)
        return record_sent_commands(self.port, commands)

    def set_voltage_current(self, voltage: float, current: float) -> dict[str, Any]:
        return self.send_commands(
            [voltage_command(voltage), current_command(current)]
        )

    def set_output(self, enabled: bool) -> dict[str, Any]:
        return self.send_commands([f"OUT{1 if enabled else 0}"])

    def set_ocp(self, enabled: bool) -> dict[str, Any]:
        return self.send_commands([f"OCP{1 if enabled else 0}"])


class ControlPanel:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("KORAD KA6003P 单向控制")
        self.root.geometry("720x460")
        self.root.minsize(650, 420)
        self.root.protocol("WM_DELETE_WINDOW", self.close)

        self.device: KA6003PTransmitter | None = None
        self.busy = False
        self.events: queue.Queue[
            tuple[bool, Any, Callable[[Any], None] | None]
        ] = queue.Queue()

        self._build_style()
        self._build_ui()
        self.refresh_ports()
        self.root.after(100, self._drain_events)
        self.root.after(300, self._auto_connect)

    def _build_style(self) -> None:
        style = ttk.Style(self.root)
        if "vista" in style.theme_names():
            style.theme_use("vista")
        style.configure("Title.TLabel", font=("Segoe UI", 20, "bold"))
        style.configure("Status.TLabel", font=("Segoe UI", 12, "bold"))
        style.configure("Action.TButton", font=("Segoe UI", 11, "bold"), padding=9)

    def _build_ui(self) -> None:
        outer = ttk.Frame(self.root, padding=18)
        outer.pack(fill="both", expand=True)

        header = ttk.Frame(outer)
        header.pack(fill="x")
        ttk.Label(
            header, text="KA6003P 单向控制", style="Title.TLabel"
        ).pack(side="left")
        self.connection_var = tk.StringVar(value="未连接")
        ttk.Label(
            header, textvariable=self.connection_var, style="Status.TLabel"
        ).pack(side="right")
        ttk.Label(
            outer,
            text="只发送命令，不读取电源状态，不等待回执",
            foreground="#667085",
        ).pack(anchor="w", pady=(2, 12))

        connection = ttk.LabelFrame(outer, text="串口", padding=10)
        connection.pack(fill="x")
        self.port_var = tk.StringVar()
        self.port_combo = ttk.Combobox(
            connection, textvariable=self.port_var, state="readonly", width=31
        )
        self.port_combo.pack(side="left", padx=(0, 8))
        ttk.Button(connection, text="刷新", command=self.refresh_ports).pack(
            side="left", padx=4
        )
        self.connect_button = ttk.Button(
            connection, text="连接", command=self.toggle_connection
        )
        self.connect_button.pack(side="left", padx=4)

        settings = ttk.LabelFrame(outer, text="电压与限流", padding=14)
        settings.pack(fill="x", pady=12)
        ttk.Label(settings, text="电压（0～60 V）").grid(
            row=0, column=0, sticky="w"
        )
        ttk.Label(settings, text="限流（0～3 A）").grid(
            row=0, column=1, sticky="w"
        )
        self.voltage_var = tk.StringVar(value="0.00")
        self.current_var = tk.StringVar(value="0.000")
        ttk.Entry(settings, textvariable=self.voltage_var, width=15).grid(
            row=1, column=0, padx=(0, 16), pady=(5, 0)
        )
        ttk.Entry(settings, textvariable=self.current_var, width=15).grid(
            row=1, column=1, padx=(0, 16), pady=(5, 0)
        )
        self.settings_button = ttk.Button(
            settings,
            text="立即发送电压和限流",
            style="Action.TButton",
            command=self.send_settings,
        )
        self.settings_button.grid(row=1, column=2, padx=4, pady=(5, 0))

        actions = ttk.LabelFrame(outer, text="输出与 OCP", padding=14)
        actions.pack(fill="x")
        ttk.Button(
            actions,
            text="输出开启",
            style="Action.TButton",
            command=lambda: self.send_output(True),
        ).pack(side="left", expand=True, fill="x", padx=4)
        ttk.Button(
            actions,
            text="输出关闭",
            style="Action.TButton",
            command=lambda: self.send_output(False),
        ).pack(side="left", expand=True, fill="x", padx=4)
        ttk.Button(
            actions,
            text="OCP 开启",
            style="Action.TButton",
            command=lambda: self.send_ocp(True),
        ).pack(side="left", expand=True, fill="x", padx=4)
        ttk.Button(
            actions,
            text="OCP 关闭",
            style="Action.TButton",
            command=lambda: self.send_ocp(False),
        ).pack(side="left", expand=True, fill="x", padx=4)

        status = ttk.LabelFrame(outer, text="最近操作", padding=12)
        status.pack(fill="both", expand=True, pady=(12, 0))
        self.message_var = tk.StringVar(value="准备就绪")
        ttk.Label(
            status, textvariable=self.message_var, wraplength=650
        ).pack(anchor="w")
        ttk.Label(
            status,
            text=f"本地发送记录：{LAST_COMMAND_PATH}",
            foreground="#667085",
        ).pack(anchor="w", pady=(10, 0))

    def refresh_ports(self) -> None:
        ports = discover_serial_ports()
        labels = [item.label for item in ports]
        self.port_combo["values"] = labels
        if not labels:
            self.port_var.set("")
            self.message_var.set("没有检测到串口，请检查 USB 连接")
            return
        preferred = next(
            (
                index
                for index, item in enumerate(ports)
                if item.source.upper().startswith("USB SERIAL DEVICE")
                or item.source.startswith("USB 串行设备")
                or item.source.upper() in (r"\DEVICE\USBSER000", "USBSER000")
            ),
            0,
        )
        self.port_combo.current(preferred)
        self.message_var.set(f"检测到 {len(ports)} 个串口")

    def selected_port(self) -> str:
        label = self.port_var.get().strip()
        if not label:
            raise PowerSupplyError("请先选择串口")
        return label.split()[0].upper()

    def _auto_connect(self) -> None:
        if self.port_var.get() and self.device is None and not self.busy:
            self.connect()

    def toggle_connection(self) -> None:
        if self.device is None:
            self.connect()
        else:
            self.disconnect()

    def connect(self) -> None:
        try:
            port = self.selected_port()
        except PowerSupplyError as exc:
            messagebox.showerror("连接失败", str(exc), parent=self.root)
            return

        def work() -> KA6003PTransmitter:
            device = KA6003PTransmitter(port)
            try:
                device.open()
                return device
            except Exception:
                device.close()
                raise

        def success(device: KA6003PTransmitter) -> None:
            self.device = device
            self.connect_button.configure(text="断开")
            self.port_combo.configure(state="disabled")
            self.connection_var.set(f"已连接 {device.port}")
            self.message_var.set(
                f"{device.port} 已打开；未读取型号或任何电源状态"
            )

        self._run_async(work, success, f"正在打开 {port}…")

    def disconnect(self) -> None:
        if self.busy:
            return
        if self.device is not None:
            self.device.close()
            self.device = None
        self.connect_button.configure(text="连接")
        self.port_combo.configure(state="readonly")
        self.connection_var.set("未连接")
        self.message_var.set("串口已关闭")

    def _require_device(self) -> KA6003PTransmitter | None:
        if self.device is None:
            messagebox.showerror(
                "尚未连接", "请先连接 USB 串口", parent=self.root
            )
            return None
        return self.device

    def send_settings(self) -> None:
        device = self._require_device()
        if device is None:
            return
        try:
            voltage = float(self.voltage_var.get())
            current = float(self.current_var.get())
            commands = [voltage_command(voltage), current_command(current)]
        except (ValueError, PowerSupplyError) as exc:
            messagebox.showerror("参数错误", str(exc), parent=self.root)
            return
        self._send(
            lambda: device.send_commands(commands),
            f"发送 {commands[0]} 和 {commands[1]}",
        )

    def send_output(self, enabled: bool) -> None:
        device = self._require_device()
        if device is not None:
            command = f"OUT{1 if enabled else 0}"
            self._send(
                lambda: device.send_commands([command]),
                f"发送 {command}",
            )

    def send_ocp(self, enabled: bool) -> None:
        device = self._require_device()
        if device is not None:
            command = f"OCP{1 if enabled else 0}"
            self._send(
                lambda: device.send_commands([command]),
                f"发送 {command}",
            )

    def _send(
        self, work: Callable[[], dict[str, Any]], description: str
    ) -> None:
        def success(record: dict[str, Any]) -> None:
            commands = "、".join(record["commands"])
            self.message_var.set(
                f"{record['timestamp']}　已发送：{commands}（未读取回执）"
            )

        self._run_async(work, success, description + "…")

    def _run_async(
        self,
        work: Callable[[], Any],
        success: Callable[[Any], None],
        message: str,
    ) -> None:
        if self.busy:
            return
        self.busy = True
        self.message_var.set(message)
        self.connect_button.configure(state="disabled")
        self.settings_button.configure(state="disabled")

        def runner() -> None:
            try:
                self.events.put((True, work(), success))
            except Exception as exc:
                self.events.put((False, exc, None))

        threading.Thread(target=runner, daemon=True).start()

    def _drain_events(self) -> None:
        try:
            while True:
                ok, value, callback = self.events.get_nowait()
                self.busy = False
                self.connect_button.configure(state="normal")
                self.settings_button.configure(state="normal")
                if ok and callback is not None:
                    callback(value)
                elif not ok:
                    self.message_var.set(str(value))
                    messagebox.showerror("发送失败", str(value), parent=self.root)
        except queue.Empty:
            pass
        self.root.after(80, self._drain_events)

    def close(self) -> None:
        if self.device is not None:
            self.device.close()
            self.device = None
        self.root.destroy()


def direct_send(args: argparse.Namespace) -> dict[str, Any]:
    commands: list[str] = []
    if args.set_voltage is not None:
        commands.append(voltage_command(args.set_voltage))
    if args.set_current is not None:
        commands.append(current_command(args.set_current))
    if args.ocp is not None:
        commands.append(f"OCP{1 if args.ocp == 'on' else 0}")
    if args.output is not None:
        commands.append(f"OUT{1 if args.output == 'on' else 0}")
    if not commands:
        raise PowerSupplyError("没有指定要发送的命令")

    port = choose_default_port(args.port)
    device = KA6003PTransmitter(port)
    device.open()
    try:
        return device.send_commands(commands)
    finally:
        device.close()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="KORAD KA6003P one-way serial control"
    )
    parser.add_argument("--port", help="串口，例如 COM11；默认自动选择 USB 串口")
    parser.add_argument("--set-voltage", type=float, help="发送 CH1 电压，0～60 V")
    parser.add_argument("--set-current", type=float, help="发送 CH1 限流，0～3 A")
    parser.add_argument("--output", choices=("on", "off"), help="直接发送输出开关")
    parser.add_argument("--ocp", choices=("on", "off"), help="直接发送 OCP 开关")
    return parser


def main() -> int:
    args = build_parser().parse_args()
    direct = any(
        value is not None
        for value in (
            args.set_voltage,
            args.set_current,
            args.output,
            args.ocp,
        )
    )
    if direct:
        try:
            result = direct_send(args)
            print(json.dumps(result, ensure_ascii=False, indent=2))
            return 0
        except PowerSupplyError as exc:
            print(json.dumps({"status": "error", "error": str(exc)}, ensure_ascii=False))
            return 1

    root = tk.Tk()
    ControlPanel(root)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
