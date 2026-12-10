from __future__ import annotations

import struct
import time
import tkinter as tk
from tkinter import messagebox, ttk

import serial
from serial.tools import list_ports


BAUD_RATE = 115200
SYNC = b"\xA5\x5A"
FRAME_FORMAT = "<2sBBBBIHHhhhHH"
FRAME_SIZE = struct.calcsize(FRAME_FORMAT)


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

    def feed(self, data: bytes) -> list[dict[str, int | float]]:
        self.buffer.extend(data)
        frames: list[dict[str, int | float]] = []
        while True:
            start = self.buffer.find(SYNC)
            if start < 0:
                self.buffer[:] = self.buffer[-1:] if self.buffer[-1:] == SYNC[:1] else b""
                break
            if start:
                del self.buffer[:start]
            if len(self.buffer) < FRAME_SIZE:
                break

            packet = bytes(self.buffer[:FRAME_SIZE])
            values = struct.unpack(FRAME_FORMAT, packet)
            if values[1] != 1 or crc16_ccitt(packet[:-2]) != values[-1]:
                self.crc_errors += 1
                del self.buffer[0]
                continue

            del self.buffer[:FRAME_SIZE]
            frames.append(
                {
                    "seq": values[2],
                    "flags": values[3],
                    "keys": values[4],
                    "uptime": values[5],
                    "vac_rms": values[6] / 10.0,
                    "vdc": values[7] / 10.0,
                    "iac": values[8] / 100.0,
                    "vac": values[9] / 10.0,
                    "mod": values[10] / 10000.0,
                    "vref": values[11] / 10.0,
                }
            )
        return frames


class PfcMonitor:
    BG = "#10151c"
    PANEL = "#19222d"
    TEXT = "#e7edf4"
    MUTED = "#8b99a8"
    GREEN = "#20c997"
    AMBER = "#f6ad55"
    RED = "#ff5d6c"
    OFF = "#46515e"

    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.port: serial.Serial | None = None
        self.parser = FrameParser()
        self.last_frame_time = 0.0
        self.last_sequence: int | None = None
        self.frame_count = 0
        self.missed_frames = 0
        self.rate_count = 0
        self.rate_started = time.monotonic()
        self.frame_rate = 0.0
        self.auto_attempted = False
        self.port_descriptions: dict[str, str] = {}

        root.title("PFC 固件状态监视器")
        root.geometry("760x520")
        root.minsize(700, 480)
        root.configure(bg=self.BG)
        root.protocol("WM_DELETE_WINDOW", self.close)

        self._build_ui()
        self.refresh_ports()
        root.after(20, self.poll_serial)
        root.after(1000, self.periodic_update)

    def _build_ui(self) -> None:
        title = tk.Label(self.root, text="PFC 固件状态", font=("Microsoft YaHei UI", 20, "bold"),
                         bg=self.BG, fg=self.TEXT)
        title.pack(pady=(16, 8))

        connection = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=10)
        connection.pack(fill="x", padx=16)
        self.port_var = tk.StringVar()
        self.port_box = ttk.Combobox(connection, textvariable=self.port_var, state="readonly", width=38)
        self.port_box.pack(side="left", padx=(0, 8))
        ttk.Button(connection, text="刷新", command=self.refresh_ports).pack(side="left", padx=4)
        self.connect_button = ttk.Button(connection, text="连接", command=self.toggle_connection)
        self.connect_button.pack(side="left", padx=4)
        self.connection_label = tk.Label(connection, text="未连接", bg=self.PANEL, fg=self.MUTED,
                                         font=("Microsoft YaHei UI", 10, "bold"))
        self.connection_label.pack(side="right")

        status_panel = tk.Frame(self.root, bg=self.BG)
        status_panel.pack(fill="x", padx=16, pady=10)
        self.indicators: dict[str, tk.Label] = {}
        for column, name in enumerate(("PFC", "PWM", "故障", "ADC")):
            tile = tk.Frame(status_panel, bg=self.PANEL, padx=12, pady=8)
            tile.grid(row=0, column=column, sticky="nsew", padx=4)
            tk.Label(tile, text=name, bg=self.PANEL, fg=self.MUTED,
                     font=("Microsoft YaHei UI", 10)).pack()
            label = tk.Label(tile, text="--", bg=self.OFF, fg="white", width=13,
                             font=("Microsoft YaHei UI", 11, "bold"), pady=4)
            label.pack(pady=(5, 0))
            self.indicators[name] = label
            status_panel.grid_columnconfigure(column, weight=1)

        values = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=10)
        values.pack(fill="both", expand=True, padx=16)
        self.value_vars: dict[str, tk.StringVar] = {}
        value_items = (
            ("VAC 有效值", "0.0 V"), ("VDC", "0.0 V"), ("IAC", "0.00 A"),
            ("VAC 瞬时值", "0.0 V"), ("调制比", "0.00 %"), ("VDC 给定", "0.0 V"),
            ("运行时间", "00:00:00"), ("数据频率", "0.0 Hz"),
        )
        for index, (name, initial) in enumerate(value_items):
            row, column = divmod(index, 2)
            cell = tk.Frame(values, bg=self.PANEL)
            cell.grid(row=row, column=column, sticky="ew", padx=12, pady=6)
            tk.Label(cell, text=name, bg=self.PANEL, fg=self.MUTED,
                     font=("Microsoft YaHei UI", 10)).pack(side="left")
            variable = tk.StringVar(value=initial)
            tk.Label(cell, textvariable=variable, bg=self.PANEL, fg=self.TEXT,
                     font=("Consolas", 15, "bold")).pack(side="right")
            self.value_vars[name] = variable
            values.grid_columnconfigure(column, weight=1)

        digital = tk.Frame(self.root, bg=self.PANEL, padx=12, pady=9)
        digital.pack(fill="x", padx=16, pady=10)
        self.digital_labels: dict[str, tk.Label] = {}
        for name in ("KEY1", "KEY2", "KEY3", "KEY4", "LED0", "LED1", "LED2"):
            label = tk.Label(digital, text=f"{name} --", bg=self.OFF, fg="white", padx=8, pady=4,
                             font=("Microsoft YaHei UI", 9, "bold"))
            label.pack(side="left", expand=True, padx=3)
            self.digital_labels[name] = label

        self.footer_var = tk.StringVar(value="帧 0  |  丢帧 0  |  CRC错误 0")
        tk.Label(self.root, textvariable=self.footer_var, bg=self.BG, fg=self.MUTED,
                 font=("Consolas", 9)).pack(pady=(0, 10))

    def refresh_ports(self) -> None:
        ports = list(list_ports.comports())
        self.port_descriptions = {item.device: item.description for item in ports}
        devices = [item.device for item in ports]
        self.port_box["values"] = devices
        if self.port_var.get() not in devices:
            preferred = next(
                (item.device for item in ports if any(tag in item.description.upper()
                 for tag in ("STLINK", "ST-LINK", "STM32"))),
                devices[0] if devices else "",
            )
            self.port_var.set(preferred)
        if not self.auto_attempted and self.port_var.get():
            self.auto_attempted = True
            self.root.after(200, self.connect)

    def toggle_connection(self) -> None:
        self.disconnect() if self.port else self.connect()

    def connect(self) -> None:
        device = self.port_var.get()
        if not device:
            messagebox.showwarning("串口", "没有检测到可用串口")
            return
        try:
            self.port = serial.Serial(device, BAUD_RATE, timeout=0)
            self.port.reset_input_buffer()
        except serial.SerialException as exc:
            self.port = None
            messagebox.showerror("连接失败", str(exc))
            return
        self.parser = FrameParser()
        self.last_frame_time = 0.0
        self.last_sequence = None
        self.connect_button.configure(text="断开")
        self.connection_label.configure(text=f"{device} 已连接，等待数据", fg=self.AMBER)

    def disconnect(self) -> None:
        if self.port:
            try:
                self.port.close()
            except serial.SerialException:
                pass
        self.port = None
        self.connect_button.configure(text="连接")
        self.connection_label.configure(text="未连接", fg=self.MUTED)

    def poll_serial(self) -> None:
        if self.port:
            try:
                waiting = self.port.in_waiting
                data = self.port.read(waiting) if waiting else b""
                for frame in self.parser.feed(data):
                    self.update_frame(frame)
            except (serial.SerialException, OSError) as exc:
                self.disconnect()
                self.connection_label.configure(text=f"串口错误: {exc}", fg=self.RED)
        self.root.after(20, self.poll_serial)

    def update_frame(self, frame: dict[str, int | float]) -> None:
        sequence = int(frame["seq"])
        if self.last_sequence is not None:
            delta = (sequence - self.last_sequence) & 0xFF
            if 1 < delta < 128:
                self.missed_frames += delta - 1
        self.last_sequence = sequence
        self.last_frame_time = time.monotonic()
        self.frame_count += 1
        self.rate_count += 1

        flags = int(frame["flags"])
        keys = int(frame["keys"])
        self._indicator("PFC", bool(flags & 0x01), "已启动", "已停止", self.GREEN)
        self._indicator("PWM", bool(flags & 0x02), "输出中", "关闭", self.AMBER)
        self._indicator("故障", bool(flags & 0x04), "已锁存", "正常", self.RED, invert=True)
        self._indicator("ADC", bool(flags & 0x08), "已就绪", "校准中", self.GREEN)

        self.value_vars["VAC 有效值"].set(f"{float(frame['vac_rms']):.1f} V")
        self.value_vars["VDC"].set(f"{float(frame['vdc']):.1f} V")
        self.value_vars["IAC"].set(f"{float(frame['iac']):.2f} A")
        self.value_vars["VAC 瞬时值"].set(f"{float(frame['vac']):.1f} V")
        self.value_vars["调制比"].set(f"{float(frame['mod']) * 100.0:.2f} %")
        self.value_vars["VDC 给定"].set(f"{float(frame['vref']):.1f} V")
        uptime = int(frame["uptime"])
        self.value_vars["运行时间"].set(f"{uptime // 3600:02d}:{uptime // 60 % 60:02d}:{uptime % 60:02d}")

        for index in range(4):
            self._digital(f"KEY{index + 1}", bool(keys & (1 << index)), "按下", "释放")
        for index in range(3):
            self._digital(f"LED{index}", bool(flags & (0x10 << index)), "亮", "灭")

        device = self.port.port if self.port else ""
        self.connection_label.configure(text=f"{device} 数据正常", fg=self.GREEN)

    def _indicator(self, name: str, active: bool, on_text: str, off_text: str,
                   active_color: str, invert: bool = False) -> None:
        color = active_color if active else (self.GREEN if invert else self.OFF)
        self.indicators[name].configure(text=on_text if active else off_text, bg=color)

    def _digital(self, name: str, active: bool, on_text: str, off_text: str) -> None:
        self.digital_labels[name].configure(text=f"{name} {on_text if active else off_text}",
                                            bg=self.AMBER if active else self.OFF)

    def periodic_update(self) -> None:
        now = time.monotonic()
        elapsed = now - self.rate_started
        if elapsed > 0:
            self.frame_rate = self.rate_count / elapsed
            self.rate_count = 0
            self.rate_started = now
            self.value_vars["数据频率"].set(f"{self.frame_rate:.1f} Hz")
        if self.port and self.last_frame_time and now - self.last_frame_time > 1.5:
            self.connection_label.configure(text="已连接，但数据超时", fg=self.RED)
        self.footer_var.set(
            f"帧 {self.frame_count}  |  丢帧 {self.missed_frames}  |  CRC错误 {self.parser.crc_errors}"
        )
        self.refresh_ports()
        self.root.after(1000, self.periodic_update)

    def close(self) -> None:
        self.disconnect()
        self.root.destroy()


def main() -> None:
    root = tk.Tk()
    PfcMonitor(root)
    root.mainloop()


if __name__ == "__main__":
    main()
