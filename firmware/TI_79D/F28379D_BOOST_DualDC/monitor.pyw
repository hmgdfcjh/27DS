"""Serial monitor for the F28379D dual DC sampling firmware."""

from dataclasses import dataclass
from time import monotonic
import tkinter as tk
from tkinter import messagebox, ttk
from typing import Optional

try:
    import serial
    from serial.tools import list_ports
except ModuleNotFoundError:
    serial = None


BAUD = 115200
WINDOW_SAMPLES = 1000
MAX_LINE_BYTES = 160
STALE_SECONDS = 1.5


@dataclass(frozen=True)
class Channel:
    total: int
    minimum: int
    maximum: int

    def mean(self, samples: int) -> float:
        return self.total / samples


@dataclass(frozen=True)
class Frame:
    sequence: int
    samples: int
    channels: tuple[Channel, ...]
    microvolts: Optional[tuple[int, int]] = None

    @classmethod
    def from_line(cls, line: bytes) -> "Frame":
        tag, *fields = line.rstrip(b"\r").split(b",")
        expected_fields = {b"BOOSTDC1": 14, b"BOOSTDC2": 16}.get(tag)
        if expected_fields != len(fields):
            raise ValueError("Unexpected frame prefix or field count")
        if not all(field.isdigit() for field in fields[:14]):
            raise ValueError("Fields must contain decimal digits")
        sequence, samples, *values = map(int, fields[:14])
        if sequence > 0xFFFFFFFF or samples > WINDOW_SAMPLES:
            raise ValueError("Frame counter is out of range")

        channels = tuple(Channel(*values[i:i + 3]) for i in range(0, len(values), 3))
        for channel in channels:
            if not samples and (channel.total or channel.minimum or channel.maximum):
                raise ValueError("An empty window must carry zeroes")
            if not 0 <= channel.minimum <= channel.maximum <= 65535:
                raise ValueError("ADC bounds are out of range")
            if not samples * channel.minimum <= channel.total <= samples * channel.maximum:
                raise ValueError("ADC sum is inconsistent with the bounds")
        if tag == b"BOOSTDC1":
            return cls(sequence, samples, channels)

        v03, v04 = fields[14:]
        if not all(value.removeprefix(b"-").isdigit() for value in (v03, v04)):
            raise ValueError("Voltage fields must be signed decimal integers")
        voltages = (int(v03), int(v04))
        if any(not -(2**31) <= value < 2**31 for value in voltages):
            raise ValueError("Voltage field out of range")
        if not samples and any(voltages):
            raise ValueError("An empty window must carry zero voltages")
        return cls(sequence, samples, channels, voltages)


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


class BoardPanel(ttk.LabelFrame):
    def __init__(self, parent: ttk.Frame, title: str, scale: VoltageScale) -> None:
        super().__init__(parent, text=title, padding=(16, 12))
        self.scale = scale
        self.voltage = tk.StringVar(self, "— V")
        self.voltage_code = tk.StringVar(self, "—")
        self.current_code = tk.StringVar(self, "—")
        self.calibration = tk.StringVar(self, "等待采样")
        self.columnconfigure(1, weight=1)

        ttk.Label(self, textvariable=self.voltage, style="Voltage.TLabel").grid(
            row=0, column=0, columnspan=2, sticky="w"
        )
        ttk.Label(self, textvariable=self.calibration).grid(row=1, column=0, columnspan=2, sticky="w", pady=(0, 12))

        ttk.Label(self, text="电压 ADC 均值 / 峰峰值").grid(row=2, column=0, sticky="w", padx=(0, 14))
        ttk.Label(self, textvariable=self.voltage_code).grid(row=2, column=1, sticky="e")
        ttk.Label(self, text="电流测量").grid(row=3, column=0, sticky="w", pady=(8, 0))
        ttk.Label(self, text="输入未接").grid(row=3, column=1, sticky="e", pady=(8, 0))
        ttk.Label(self, text="电流输出 ADC 均值").grid(row=4, column=0, sticky="w")
        ttk.Label(self, textvariable=self.current_code).grid(row=4, column=1, sticky="e")

    def update_reading(self, voltage: Channel, current: Channel, samples: int,
                       microvolts: Optional[int] = None) -> float:
        mean = voltage.mean(samples)
        if microvolts is None:
            volts = self.scale.volts(mean)
            self.calibration.set(self.scale.label)
        else:
            volts = microvolts / 1_000_000
            self.calibration.set("MCU 电压标定 · DM3068 参考")
        self.voltage.set(f"{volts:.3f} V")
        self.voltage_code.set(f"{mean:.2f} / {voltage.maximum - voltage.minimum} LSB")
        self.current_code.set(f"{current.mean(samples):.2f} LSB")
        return volts

    def clear_reading(self) -> None:
        self.voltage.set("— V")
        self.voltage_code.set("—")
        self.current_code.set("—")
        self.calibration.set("等待采样")


class Monitor:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.port = None
        self.ports = {}
        self.decoder = SerialFrames()
        self.last_frame_time = None
        self.port_choice = tk.StringVar(root)
        self.status = tk.StringVar(root, "串口未连接")
        self.summary = tk.StringVar(root, "采样窗口 —")
        self.difference = tk.StringVar(root, "电压差（03 − 04） —")

        root.title("79D BOOST · 双路直流采样")
        root.minsize(760, 320)
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.option_add("*Font", ("Microsoft YaHei UI", 10))
        style = ttk.Style(root)
        style.configure("Voltage.TLabel", font=("Consolas", 27, "bold"))
        style.configure("Status.TLabel", font=("Microsoft YaHei UI", 10, "bold"))

        body = ttk.Frame(root, padding=20)
        body.pack(fill="both", expand=True)
        body.columnconfigure(0, weight=1)
        body.columnconfigure(1, weight=1)
        controls = ttk.Frame(body)
        controls.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(0, 12))
        ttk.Label(controls, text="XDS100 串口").pack(side="left", padx=(0, 8))
        self.chooser = ttk.Combobox(controls, textvariable=self.port_choice, state="readonly", width=39)
        self.chooser.pack(side="left", padx=(0, 8))
        self.refresh_button = ttk.Button(controls, text="刷新", command=self.refresh_ports)
        self.refresh_button.pack(side="left", padx=(0, 6))
        self.connect_button = ttk.Button(controls, text="连接", command=self.toggle_connection)
        self.connect_button.pack(side="left")
        ttk.Label(controls, text="115200 · 8N1").pack(side="right")
        ttk.Label(body, textvariable=self.status, style="Status.TLabel", wraplength=690).grid(
            row=1, column=0, columnspan=2, sticky="w", pady=(0, 12)
        )

        self.board_03 = BoardPanel(body, "SMP-27AD-03 · J21", SCALE_03)
        self.board_04 = BoardPanel(body, "SMP-27AD-04 · J3", SCALE_04)
        self.board_03.grid(row=2, column=0, sticky="nsew", padx=(0, 6))
        self.board_04.grid(row=2, column=1, sticky="nsew", padx=(6, 0))
        ttk.Label(body, textvariable=self.summary).grid(row=3, column=0, sticky="w", pady=(12, 0))
        ttk.Label(body, textvariable=self.difference).grid(row=3, column=1, sticky="e", pady=(12, 0))
        ttk.Label(body, text="台架配置 · 两板同测 KA6003P 输出 · Boost 功率板未接").grid(
            row=4, column=0, columnspan=2, sticky="w", pady=(8, 0)
        )

        self.refresh_ports()
        root.after(40, self.poll_serial)

    def refresh_ports(self) -> None:
        previous = self.port_choice.get()
        discovered = sorted(list_ports.comports())
        self.ports = {f"{port.device} · {port.description}": port.device for port in discovered}
        self.chooser.configure(values=list(self.ports))
        if previous in self.ports:
            return
        xds_ports = [label for label in self.ports if "XDS100" in label.upper()]
        self.port_choice.set(xds_ports[0] if len(xds_ports) == 1 else "")

    def toggle_connection(self) -> None:
        if self.port is not None:
            self.disconnect("串口已断开")
            return

        device = self.ports.get(self.port_choice.get())
        if device is None:
            self.status.set("选择 LaunchPad 的 XDS100 串口")
            return
        try:
            self.port = serial.Serial(device, BAUD, timeout=0)
        except serial.SerialException as exc:
            self.status.set(f"打开 {device} 失败 · {exc}")
            return

        self.decoder = SerialFrames()
        self.last_frame_time = None
        self.status.set(f"{device} 已打开 · 等待采样帧")
        self.chooser.configure(state="disabled")
        self.refresh_button.configure(state="disabled")
        self.connect_button.configure(text="断开")

    def disconnect(self, status: str) -> None:
        if self.port is not None:
            try:
                self.port.close()
            except serial.SerialException:
                pass
            self.port = None
        self.last_frame_time = None
        self.clear_readings()
        self.summary.set("采样窗口 —")
        self.status.set(status)
        self.chooser.configure(state="readonly")
        self.refresh_button.configure(state="normal")
        self.connect_button.configure(text="连接")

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
                    self.render_frame(frames[-1])
                elif self.last_frame_time is not None and monotonic() - self.last_frame_time > STALE_SECONDS:
                    self.clear_readings()
                    self.summary.set("采样窗口 —")
                    self.status.set(f"{self.port.port} · 采样数据已超时")
                    self.last_frame_time = None
        self.root.after(40, self.poll_serial)

    def render_frame(self, frame: Frame) -> None:
        self.summary.set(f"窗口 #{frame.sequence} · 有效点 {frame.samples}/{WINDOW_SAMPLES}")
        if frame.samples == 0:
            self.clear_readings()
            self.status.set(f"{self.port.port} · ADC 窗口无有效采样")
            return

        voltage_03, current_03, voltage_04, current_04 = frame.channels
        uv03, uv04 = frame.microvolts if frame.microvolts is not None else (None, None)
        v03 = self.board_03.update_reading(voltage_03, current_03, frame.samples, uv03)
        v04 = self.board_04.update_reading(voltage_04, current_04, frame.samples, uv04)
        self.difference.set(f"电压差（03 − 04） {v03 - v04:+.3f} V")
        if frame.samples < WINDOW_SAMPLES:
            self.status.set(f"{self.port.port} · ADC 缺失 {WINDOW_SAMPLES - frame.samples} 个采样点")
        else:
            self.status.set(f"{self.port.port} · 正在接收双路直流采样")

    def clear_readings(self) -> None:
        self.board_03.clear_reading()
        self.board_04.clear_reading()
        self.difference.set("电压差（03 − 04） —")

    def close(self) -> None:
        self.disconnect("串口已断开")
        self.root.destroy()


if __name__ == "__main__":
    root = tk.Tk()
    if serial is None:
        root.withdraw()
        messagebox.showerror("缺少 pyserial", "请运行 py -3 -m pip install pyserial 后重新打开上位机。")
        root.destroy()
    else:
        Monitor(root)
        root.mainloop()
