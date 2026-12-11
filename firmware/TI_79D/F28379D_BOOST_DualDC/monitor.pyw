"""Dual DC sampling and manual Buck control over the F28379D serial port."""

import argparse
from dataclasses import dataclass
from decimal import Decimal, DecimalException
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
MAX_LINE_BYTES = 192
STALE_SECONDS = 1.5
BUCK_STALE_SECONDS = 0.45
KEEPALIVE_SECONDS = 0.25
DUTY_MIN = 50
VIN_MIN = 5.0
VOLTAGE_TARGET_MIN = 50   # decivolts
DEFAULT_VOLTAGE_TARGET = 300
FAULT_NAMES = ("ADC 缺样", "输入电压越限", "输出电压越限", "输出过流", "串口保活超时", "串口接收错误",
               "输入电压不足以达到目标", "输出电压跟踪异常", "输出峰值过流", "所需占空比超过 80%")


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

    @property
    def voltage_loop(self) -> bool:
        return self.voltage_target_max > 0


BUCK_24V_LIMITS = BuckLimits(24, 800)
BUCK_45V_CLOSED_LIMITS = BuckLimits(63, 800, voltage_target_max=450, voltage_request_ratio=0.752, fault_count=10)
BUCK_PROFILES = {
    b"BUCKDC1": BUCK_24V_LIMITS,
    b"BUCKHV1": BuckLimits(63, 550),
    b"BUCKCL1": BuckLimits(63, 550, voltage_target_max=300, voltage_request_ratio=0.52, fault_count=8),
    b"BUCKCL2": BuckLimits(63, 800, voltage_target_max=300, voltage_request_ratio=0.75, fault_count=10),
    b"BUCKCL3": BUCK_45V_CLOSED_LIMITS,
    b"BUCKCL4": BUCK_45V_CLOSED_LIMITS,
}


@dataclass(frozen=True)
class BuckReading:
    running: bool
    target: int
    applied: int
    faults: int
    limits: BuckLimits = BUCK_24V_LIMITS
    voltage_target_dv: int = 0
    voltage_reference_mv: int = 0


@dataclass(frozen=True)
class Frame:
    sequence: int
    samples: int
    channels: tuple[Channel, ...]
    microvolts: Optional[tuple[int, int]] = None
    buck: Optional[BuckReading] = None

    @classmethod
    def from_line(cls, line: bytes) -> "Frame":
        tag, *fields = line.rstrip(b"\r").split(b",")
        limits = BUCK_PROFILES.get(tag)
        if limits is None:
            expected_fields = {b"BOOSTDC1": 14, b"BOOSTDC2": 16}.get(tag)
        else:
            expected_fields = 22 if limits.voltage_loop else 20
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

        v03, v04 = fields[14:16]
        if not all(value.removeprefix(b"-").isdigit() for value in (v03, v04)):
            raise ValueError("Voltage fields must be signed decimal integers")
        voltages = (int(v03), int(v04))
        if any(not -(2**31) <= value < 2**31 for value in voltages):
            raise ValueError("Voltage field out of range")
        if not samples and any(voltages):
            raise ValueError("An empty window must carry zero voltages")
        if tag == b"BOOSTDC2":
            return cls(sequence, samples, channels, voltages)

        if not all(field.isdigit() for field in fields[16:]):
            raise ValueError("Buck status fields must contain decimal digits")
        running, target, applied, faults = map(int, fields[16:20])
        voltage_target, voltage_reference = map(int, fields[20:22]) if limits.voltage_loop else (0, 0)
        fault_limit = 1 << limits.fault_count
        if running not in (0, 1) or faults >= fault_limit:
            raise ValueError("Buck run state or fault flags are out of range")
        if running:
            if faults or not DUTY_MIN <= target <= limits.duty_max or not DUTY_MIN <= applied <= limits.duty_max:
                raise ValueError("Running Buck status is inconsistent")
            if limits.voltage_loop and (not VOLTAGE_TARGET_MIN <= voltage_target <= limits.voltage_target_max
                                        or not 0 <= voltage_reference <= limits.voltage_target_max * 100):
                raise ValueError("Voltage loop reference is out of range")
        elif target or applied or voltage_target or voltage_reference:
            raise ValueError("An idle Buck must carry zero duty and voltage reference")
        buck = BuckReading(bool(running), target, applied, faults, limits, voltage_target, voltage_reference)
        return cls(sequence, samples, channels, voltages, buck)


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
    def __init__(self, parent: ttk.Frame, title: str, scale: VoltageScale, voltage_style: str) -> None:
        super().__init__(parent, text=title, padding=(18, 14))
        self.scale = scale
        self.voltage = tk.StringVar(self, "— V")
        self.current = tk.StringVar(self, "— A")
        self.power = tk.StringVar(self, "— W")
        self.calibration = tk.StringVar(self, "等待采样")
        self.columnconfigure(0, weight=1, uniform="metric")
        self.columnconfigure(1, weight=1, uniform="metric")

        ttk.Label(self, text="电压").grid(row=0, column=0, columnspan=2, sticky="w")
        ttk.Label(self, textvariable=self.voltage, style=voltage_style).grid(
            row=1, column=0, columnspan=2, sticky="w"
        )
        ttk.Label(self, textvariable=self.calibration).grid(row=2, column=0, columnspan=2, sticky="w")
        ttk.Separator(self, orient="horizontal").grid(row=3, column=0, columnspan=2, sticky="ew", pady=(12, 10))
        for column, (title, reading) in enumerate((("电流估算", self.current), ("功率估算", self.power))):
            ttk.Label(self, text=title).grid(row=4, column=column, sticky="w")
            ttk.Label(self, textvariable=reading, style="Metric.TLabel").grid(row=5, column=column, sticky="w")

    def update_reading(self, voltage: Channel, current: Channel, samples: int,
                       microvolts: Optional[int] = None, *, buck_mode: bool = False) -> float:
        mean = voltage.mean(samples)
        if microvolts is None:
            volts = self.scale.volts(mean)
            self.calibration.set(self.scale.label)
        else:
            volts = microvolts / 1_000_000
            self.calibration.set("MCU 电压标定 · DM3068 参考")
        self.voltage.set(f"{volts:.3f} V")
        if buck_mode:
            # Nominal differential ADC span of 6 V and AMC1301 × shunt gain of 0.205 V/A.
            amps = (current.mean(samples) - 32768.0) * (6.0 / 65536.0) / 0.205
            self.current.set(f"{amps:+.3f} A")
            self.power.set(f"{volts * amps:+.3f} W")
        else:
            self.current.set("— A")
            self.power.set("— W")
        return volts

    def clear_reading(self) -> None:
        self.voltage.set("— V")
        self.current.set("— A")
        self.power.set("— W")
        self.calibration.set("等待采样")


class Monitor:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.port = None
        self.ports = {}
        self.decoder = SerialFrames()
        self.last_frame_time = None
        self.latest_buck = None
        self.input_voltage = None
        self.full_window = False
        self.requested_run_at = None
        self.last_keepalive = 0.0
        self.port_choice = tk.StringVar(root)
        self.status = tk.StringVar(root, "串口未连接")
        self.summary = tk.StringVar(root, "采样窗口 —")
        self.difference = tk.StringVar(root, "电压差（03 − 04） —")
        self.duty = tk.StringVar(root, "50.0")
        self.voltage_request = tk.IntVar(root, DEFAULT_VOLTAGE_TARGET)
        self.voltage_setpoint = tk.StringVar(root, f"{DEFAULT_VOLTAGE_TARGET / 10:.1f} V")
        self.voltage_request.trace_add("write", self.update_voltage_setpoint)
        self.voltage_range = tk.StringVar(root)
        self.buck_status = tk.StringVar(root, "Buck · 等待固件状态")
        self.mcu_target = tk.StringVar(root, "—")
        self.mcu_applied = tk.StringVar(root, "—")
        self.voltage_readback = tk.StringVar(root, "—")
        self.voltage_label = tk.StringVar(root, "按待设值估算 Vout")
        self.buck_config = tk.StringVar(root)

        root.title("79D · Buck 控制与双路采样")
        root.minsize(850, 640)
        root.protocol("WM_DELETE_WINDOW", self.close)
        style = ttk.Style(root)
        style.configure(".", font=("Microsoft YaHei UI", 10))
        style.configure("InputVoltage.TLabel", font=("Consolas", 40, "bold"), foreground="#ad490c")
        style.configure("OutputVoltage.TLabel", font=("Consolas", 40, "bold"), foreground="#1856b0")
        style.configure("Metric.TLabel", font=("Consolas", 21, "bold"))
        style.configure("Status.TLabel", font=("Microsoft YaHei UI", 10, "bold"))

        body = ttk.Frame(root, padding=20)
        body.pack(fill="both", expand=True)
        body.columnconfigure(0, weight=1, uniform="side")
        body.columnconfigure(1, weight=1, uniform="side")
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

        self.board_03 = BoardPanel(body, "输入侧 · SMP-27AD-03 · J21", SCALE_03, "InputVoltage.TLabel")
        self.board_04 = BoardPanel(body, "输出侧 · SMP-27AD-04 · J3", SCALE_04, "OutputVoltage.TLabel")
        self.board_03.grid(row=2, column=0, sticky="nsew", padx=(0, 6))
        self.board_04.grid(row=2, column=1, sticky="nsew", padx=(6, 0))
        ttk.Label(body, textvariable=self.summary).grid(row=3, column=0, sticky="w", pady=(12, 0))
        ttk.Label(body, textvariable=self.difference).grid(row=3, column=1, sticky="e", pady=(12, 0))
        self.buck_controls = ttk.LabelFrame(body, text="Buck 控制", padding=(12, 10))
        self.buck_controls.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(10, 0))
        buck_controls = self.buck_controls
        buck_controls.columnconfigure(0, weight=1)
        self.duty_controls = ttk.Frame(buck_controls)
        ttk.Label(self.duty_controls, text="待设占空比 (%)").pack(side="left", padx=(0, 8))
        self.duty_entry = ttk.Entry(self.duty_controls, textvariable=self.duty, width=7)
        self.duty_entry.pack(side="left")
        self.voltage_controls = ttk.Frame(buck_controls)
        self.voltage_controls.columnconfigure(0, weight=1)
        ttk.Label(self.voltage_controls, text="目标输出电压").grid(row=0, column=0, sticky="w")
        ttk.Label(self.voltage_controls, textvariable=self.voltage_setpoint, style="Status.TLabel").grid(
            row=0, column=1, sticky="e"
        )
        self.voltage_slider = tk.Scale(
            self.voltage_controls, from_=VOLTAGE_TARGET_MIN, to=DEFAULT_VOLTAGE_TARGET, resolution=1,
            orient="horizontal", showvalue=False, variable=self.voltage_request, borderwidth=0, highlightthickness=1,
        )
        self.voltage_slider.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(2, 0))
        ttk.Label(self.voltage_controls, textvariable=self.voltage_range).grid(
            row=2, column=0, columnspan=2, sticky="w"
        )
        self.arm_button = ttk.Button(buck_controls, text="启用", command=lambda: self.send_request(start=True))
        self.apply_button = ttk.Button(buck_controls, text="应用占空比", command=lambda: self.send_request(start=False))
        self.stop_button = ttk.Button(buck_controls, text="停止", command=self.stop_buck)
        self.reset_button = ttk.Button(buck_controls, text="复位故障", command=lambda: self.send_buck("R"))
        for column, button in enumerate((self.arm_button, self.apply_button, self.stop_button, self.reset_button), 1):
            button.grid(row=0, column=column, padx=(0, 6))
        ttk.Label(buck_controls, textvariable=self.buck_status, wraplength=660).grid(
            row=1, column=0, columnspan=5, sticky="w", pady=(8, 0)
        )
        readbacks = ttk.Frame(buck_controls)
        readbacks.grid(row=2, column=0, columnspan=5, sticky="ew", pady=(8, 0))
        for column, (label, value) in enumerate((
            ("MCU 目标占空比", self.mcu_target),
            ("MCU 已施加占空比", self.mcu_applied),
            (self.voltage_label, self.voltage_readback),
        )):
            readbacks.columnconfigure(column, weight=1)
            caption = {"text": label} if isinstance(label, str) else {"textvariable": label}
            ttk.Label(readbacks, **caption).grid(row=0, column=column, sticky="w", padx=(0, 24))
            ttk.Label(readbacks, textvariable=value, style="Status.TLabel").grid(
                row=1, column=column, sticky="w", padx=(0, 24)
            )
        ttk.Label(buck_controls, textvariable=self.buck_config).grid(
            row=3, column=0, columnspan=5, sticky="w", pady=(8, 0)
        )

        self.update_buck_controls()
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
        self.connect(device)

    def connect(self, device: str) -> None:
        label = next((label for label, port in self.ports.items() if port.upper() == device.upper()), None)
        if label is None:
            self.status.set(f"找不到串口 {device}")
            return
        self.port_choice.set(label)
        try:
            self.port = serial.Serial(self.ports[label], BAUD, timeout=0, write_timeout=0.1)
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
        self.full_window = False
        self.requested_run_at = None
        self.update_buck_controls()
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
                self.update_buck_controls()
                now = monotonic()
                if (self.buck_is_fresh() and self.latest_buck.running and self.requested_run_at is not None
                        and now - self.last_keepalive >= KEEPALIVE_SECONDS):
                    if self.send_buck("K"):
                        self.last_keepalive = now
        self.root.after(40, self.poll_serial)

    def render_frame(self, frame: Frame) -> None:
        self.latest_buck = frame.buck
        self.input_voltage = None
        self.full_window = frame.samples == WINDOW_SAMPLES
        if self.requested_run_at is not None and (
            frame.buck is None or frame.buck.faults
            or (not frame.buck.running and monotonic() - self.requested_run_at > BUCK_STALE_SECONDS)
        ):
            self.requested_run_at = None
        self.summary.set(f"窗口 #{frame.sequence} · 有效点 {frame.samples}/{WINDOW_SAMPLES}")
        if frame.samples == 0:
            self.clear_readings()
            self.status.set(f"{self.port.port} · ADC 窗口无有效采样")
            return

        voltage_03, current_03, voltage_04, current_04 = frame.channels
        uv03, uv04 = frame.microvolts if frame.microvolts is not None else (None, None)
        v03 = self.board_03.update_reading(voltage_03, current_03, frame.samples, uv03,
                                          buck_mode=frame.buck is not None)
        v04 = self.board_04.update_reading(voltage_04, current_04, frame.samples, uv04,
                                          buck_mode=frame.buck is not None)
        if self.full_window:
            self.input_voltage = v03
        self.difference.set(f"电压差（03 − 04） {v03 - v04:+.3f} V")
        if frame.samples < WINDOW_SAMPLES:
            self.status.set(f"{self.port.port} · ADC 缺失 {WINDOW_SAMPLES - frame.samples} 个采样点")
        else:
            self.status.set(f"{self.port.port} · 正在接收双路直流采样")

    def buck_is_fresh(self) -> bool:
        return (self.port is not None and self.latest_buck is not None and self.last_frame_time is not None
                and monotonic() - self.last_frame_time <= BUCK_STALE_SECONDS)

    def update_voltage_setpoint(self, *_trace_args: str) -> None:
        self.voltage_setpoint.set(f"{self.voltage_request.get() / 10:.1f} V")

    def voltage_target_max(self, limits: BuckLimits) -> Optional[int]:
        vin = self.input_voltage
        if not self.buck_is_fresh() or vin is None or not VIN_MIN <= vin <= limits.vin_max:
            return None
        maximum = min(limits.voltage_target_max, int(vin * (limits.voltage_request_ratio * 10)))
        return maximum if maximum >= VOLTAGE_TARGET_MIN else None

    def update_buck_controls(self) -> None:
        buck = self.latest_buck if self.buck_is_fresh() else None
        limits = self.duty_limits()
        voltage_loop = limits.voltage_loop
        vin = self.input_voltage
        vin_ready = vin is not None and VIN_MIN <= vin <= limits.vin_max
        max_voltage = self.voltage_target_max(limits) if voltage_loop else None
        active_controls, inactive_controls = ((self.voltage_controls, self.duty_controls) if voltage_loop else
                                              (self.duty_controls, self.voltage_controls))
        if not active_controls.winfo_manager():
            inactive_controls.grid_remove()
            active_controls.grid(row=0, column=0, sticky="ew", padx=(0, 18))
        self.apply_button.configure(text="应用目标电压" if voltage_loop else "应用占空比")
        self.buck_controls.configure(text="Buck 电压闭环" if voltage_loop else "Buck 开环")
        self.mcu_target.set("—" if buck is None else f"{buck.target / 10:.1f}%")
        self.mcu_applied.set("—" if buck is None else f"{buck.applied / 10:.1f}%")
        self.buck_config.set(
            f"PWM 100 kHz · 死区 500 ns · 占空比 {DUTY_MIN / 10:.1f}–{limits.duty_max / 10:.1f}%"
            f" · 启用输入 {VIN_MIN:.0f}–{limits.vin_max} V" if buck is not None else ""
        )
        if voltage_loop:
            if max_voltage is None:
                self.voltage_range.set("当前输入电压不足" if buck is not None and vin_ready else "等待有效输入电压")
            else:
                if self.voltage_request.get() > max_voltage:
                    self.voltage_request.set(max_voltage)
                if int(self.voltage_slider.cget("to")) != max_voltage:
                    self.voltage_slider.configure(to=max_voltage)
                available = (f"当前可设 {max_voltage / 10:.1f} V" if max_voltage == VOLTAGE_TARGET_MIN else
                             f"当前可调 {VOLTAGE_TARGET_MIN / 10:.1f}–{max_voltage / 10:.1f} V")
                self.voltage_range.set(available)
            self.voltage_label.set("电压参考 / 目标")
            self.voltage_readback.set("—" if buck is None or not buck.running else
                                      f"{buck.voltage_reference_mv / 1000:.2f} / {buck.voltage_target_dv / 10:.1f} V")
        else:
            self.voltage_label.set("按待设值估算 Vout")
            permille = self.requested_duty(limits) if buck is not None and vin_ready else None
            self.voltage_readback.set("—" if permille is None else f"{vin * permille / 1000:.2f} V")
        if buck is None:
            self.requested_run_at = None
            if self.latest_buck is not None:
                self.buck_status.set("Buck · 遥测已超时")
            elif self.last_frame_time is not None:
                self.buck_status.set("Buck · 当前固件为只读采样")
            else:
                self.buck_status.set("Buck · 等待固件状态")
        elif buck.faults:
            faults = [label for bit, label in enumerate(FAULT_NAMES) if buck.faults & (1 << bit)]
            self.buck_status.set(f"Buck · 故障锁定 · {' / '.join(faults)}")
        elif buck.running:
            self.buck_status.set("Buck · 运行中 · 占空比已达上限"
                                 if voltage_loop and buck.applied == limits.duty_max else "Buck · 运行中")
        elif self.requested_run_at is not None:
            self.buck_status.set("Buck · 等待启用确认")
        elif vin is not None and not vin_ready:
            self.buck_status.set(f"Buck · 已关断 · 启用要求输入 {VIN_MIN:.0f}–{limits.vin_max} V")
        else:
            self.buck_status.set("Buck · 已关断")

        can_arm = buck is not None and not buck.running and not buck.faults and self.full_window
        can_arm = can_arm and self.requested_run_at is None
        can_adjust = buck is not None and buck.running and self.requested_run_at is not None
        if voltage_loop:
            can_arm = can_arm and max_voltage is not None
            can_adjust = can_adjust and max_voltage is not None
        can_slide = (can_arm or can_adjust) and max_voltage is not None and max_voltage > VOLTAGE_TARGET_MIN
        self.voltage_slider.configure(state="normal" if can_slide else "disabled")
        self.duty_entry.configure(state="normal" if (can_arm or can_adjust) and not voltage_loop else "disabled")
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

    def send_request(self, *, start: bool) -> None:
        limits = self.duty_limits()
        if limits.voltage_loop:
            request = self.voltage_request.get()
            maximum = self.voltage_target_max(limits)
            if maximum is None or not VOLTAGE_TARGET_MIN <= request <= maximum:
                self.update_buck_controls()
                return
            command = "V" if start else "T"
        else:
            request = self.requested_duty(limits)
            if request is None:
                messagebox.showerror("占空比超出范围",
                                     f"请输入 5.0–{limits.duty_max / 10:.1f}%，最多一位小数。")
                return
            command = "A" if start else "D"
        if self.send_buck(f"{command}{request:03d}") and start:
            self.requested_run_at = monotonic()
            self.update_buck_controls()

    def stop_buck(self) -> None:
        self.requested_run_at = None
        self.send_buck("S")
        self.update_buck_controls()

    def clear_readings(self) -> None:
        self.board_03.clear_reading()
        self.board_04.clear_reading()
        self.difference.set("电压差（03 − 04） —")

    def close(self) -> None:
        self.disconnect("串口已断开")
        self.root.destroy()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="Connect to this serial port on startup, e.g. COM18")
    args = parser.parse_args()
    root = tk.Tk()
    if serial is None:
        root.withdraw()
        messagebox.showerror("缺少 pyserial", "请运行 py -3 -m pip install pyserial 后重新打开上位机。")
        root.destroy()
    else:
        monitor = Monitor(root)
        if args.port:
            monitor.connect(args.port)
        root.mainloop()
