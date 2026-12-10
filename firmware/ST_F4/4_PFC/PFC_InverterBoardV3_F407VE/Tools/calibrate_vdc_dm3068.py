#!/usr/bin/env python3
"""Calibrate PA5 DC-link voltage sensing against a RIGOL DM3068.

The firmware used during this sweep keeps the normal 32-byte telemetry frame
but temporarily places raw PA5 ADC counts in bytes 20..21. The KA6003P is a
write-only command interface, so the DM3068 reading is the authoritative
voltage for fitting and safety checks.
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import importlib.util
from pathlib import Path
import statistics
import sys
import time

import serial


WORKSPACE = Path(r"C:\Users\ROG\Desktop\PFC逆变器")
KA_MODULE_PATH = Path(
    r"C:\Users\ROG\Desktop\KA6003P控制包\KA6003P控制包\KA6003P_Control.py"
)
DM_MODULE_PATH = Path(
    r"C:\Users\ROG\Desktop\DM3068局域网控制包"
    r"\DM3068局域网控制包\DM3068_Python_Control.py"
)
OUTPUT_CSV = WORKSPACE / "VDC_DM3068_CALIBRATION_RAW.csv"

SUPPLY_PORT = "COM4"
MCU_PORT = "COM7"
DM_HOST = "192.168.66.84"
DM_PORT = 5555

CURRENT_LIMIT_A = 1.0
MAX_SETPOINT_V = 60.0  # KA6003P package and instrument rating limit.
STEP_V = 0.1
SETTLE_S = 0.12
MCU_SAMPLES_PER_POINT = 5
MCU_FRAME_SIZE = 32


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise ImportError(f"Cannot load {path}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (
                crc << 1
            ) & 0xFFFF
    return crc


def read_mcu_frames(
    port: serial.Serial, count: int, timeout_s: float = 2.0
) -> list[bytes]:
    frames: list[bytes] = []
    buffer = bytearray()
    deadline = time.monotonic() + timeout_s

    while len(frames) < count and time.monotonic() < deadline:
        buffer.extend(port.read(256))
        while True:
            index = buffer.find(b"\xA5\x5A\x02")
            if index < 0:
                if len(buffer) > 2:
                    del buffer[:-2]
                break
            if index:
                del buffer[:index]
            if len(buffer) < MCU_FRAME_SIZE:
                break
            frame = bytes(buffer[:MCU_FRAME_SIZE])
            del buffer[:MCU_FRAME_SIZE]
            expected = int.from_bytes(frame[30:32], "little")
            if crc16_ccitt(frame[:30]) == expected:
                frames.append(frame)
                if len(frames) >= count:
                    break

    if len(frames) != count:
        raise TimeoutError(
            f"Only {len(frames)}/{count} valid MCU frames arrived on {MCU_PORT}"
        )
    return frames


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--start", type=float, default=0.0)
    parser.add_argument("--end", type=float, default=MAX_SETPOINT_V)
    parser.add_argument("--append", action="store_true")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    start_tenth = int(round(args.start / STEP_V))
    end_tenth = int(round(args.end / STEP_V))
    if not 0 <= start_tenth <= end_tenth <= int(MAX_SETPOINT_V / STEP_V):
        raise ValueError(
            f"Sweep bounds must satisfy 0 <= start <= end <= {MAX_SETPOINT_V}"
        )

    ka = load_module("ka6003p_control", KA_MODULE_PATH)
    dm = load_module("dm3068_control", DM_MODULE_PATH)

    supply = ka.KA6003PTransmitter(SUPPLY_PORT)
    meter = dm.DM3068Socket(DM_HOST, DM_PORT)
    mcu: serial.Serial | None = None
    csv_file = None

    previous_dm_v = -1.0
    try:
        supply.open()
        supply.send_commands(
            [
                ka.voltage_command(0.0),
                ka.current_command(CURRENT_LIMIT_A),
                "OCP0",
                "OUT0",
            ]
        )

        meter.connect()
        meter.write(":CONF:VOLT:DC 200")
        meter.write(":VOLT:DC:NPLC 1")
        meter.write(":VOLT:DC:ZERO:AUTO ON")
        meter.write(":INP:IMP:AUTO OFF")
        time.sleep(0.25)

        mcu = serial.Serial(MCU_PORT, 115200, timeout=0.05)
        mcu.reset_input_buffer()

        append = args.append and OUTPUT_CSV.exists()
        csv_file = OUTPUT_CSV.open(
            "a" if append else "w", newline="", encoding="utf-8"
        )
        writer = csv.writer(csv_file)
        if not append:
            writer.writerow(
                [
                    "timestamp",
                    "setpoint_v",
                    "dm3068_v",
                    "dm3068_range_v",
                    "adc_raw_mean",
                    "adc_raw_std",
                    "adc_raw_min",
                    "adc_raw_max",
                    "mcu_flags",
                    "mcu_sequence_first",
                    "mcu_sequence_last",
                ]
            )
        csv_file.flush()

        supply.send_commands(["OUT1"])
        start_v = start_tenth * STEP_V
        if start_v > 1.0:
            ramp_v = 1.0
            while ramp_v < start_v:
                supply.send_commands([ka.voltage_command(ramp_v)])
                time.sleep(0.05)
                ramp_v += 1.0

        point_count = end_tenth - start_tenth + 1
        for point_index, tenth in enumerate(
            range(start_tenth, end_tenth + 1)
        ):
            setpoint_v = round(tenth * STEP_V, 1)
            supply.send_commands([ka.voltage_command(setpoint_v)])
            time.sleep(SETTLE_S)

            raw_response = meter.query(":READ?;:VOLT:DC:RANG?")
            dm_v, dm_range_v = dm.parse_response(raw_response)

            mcu.reset_input_buffer()
            frames = read_mcu_frames(mcu, MCU_SAMPLES_PER_POINT)
            flags = [frame[4] for frame in frames]
            raw_adc = [
                int.from_bytes(frame[20:22], "little") for frame in frames
            ]

            if any((flag & 0x07) != 0 or (flag & 0x08) == 0 for flag in flags):
                raise RuntimeError(
                    f"Unsafe MCU state at {setpoint_v:.1f} V: "
                    f"{[f'0x{x:02X}' for x in flags]}"
                )
            if not (-0.2 <= dm_v <= 61.0):
                raise RuntimeError(
                    f"DM3068 voltage out of bounds at {setpoint_v:.1f} V: {dm_v}"
                )
            allowed_error = max(0.25, 0.01 * max(setpoint_v, 1.0))
            if abs(dm_v - setpoint_v) > allowed_error:
                raise RuntimeError(
                    f"Supply tracking error at {setpoint_v:.1f} V: "
                    f"DM3068={dm_v:.6f} V, allowed={allowed_error:.3f} V"
                )
            if dm_v + 0.05 < previous_dm_v:
                raise RuntimeError(
                    f"DM3068 voltage decreased unexpectedly: "
                    f"{previous_dm_v:.6f} -> {dm_v:.6f} V"
                )
            if max(raw_adc) >= 3950:
                raise RuntimeError(
                    f"PA5 ADC near saturation at {setpoint_v:.1f} V: "
                    f"max raw={max(raw_adc)}"
                )

            previous_dm_v = dm_v
            writer.writerow(
                [
                    dt.datetime.now().astimezone().isoformat(timespec="milliseconds"),
                    f"{setpoint_v:.1f}",
                    f"{dm_v:.9f}",
                    "" if dm_range_v is None else f"{dm_range_v:.9f}",
                    f"{statistics.fmean(raw_adc):.6f}",
                    f"{statistics.pstdev(raw_adc):.6f}",
                    min(raw_adc),
                    max(raw_adc),
                    f"0x{flags[-1]:02X}",
                    frames[0][3],
                    frames[-1][3],
                ]
            )
            csv_file.flush()

            if point_index % 50 == 0 or point_index == point_count - 1:
                print(
                    f"PROGRESS {setpoint_v:4.1f}/{args.end:.1f} V  "
                    f"DM={dm_v:.6f} V  "
                    f"ADC={statistics.fmean(raw_adc):.2f}  "
                    f"flags=0x{flags[-1]:02X}",
                    flush=True,
                )

        print(
            f"SWEEP_COMPLETE start={args.start:.1f} end={args.end:.1f} "
            f"rows={point_count} csv={OUTPUT_CSV}",
            flush=True,
        )
        return 0
    finally:
        if csv_file is not None:
            csv_file.close()
        if mcu is not None:
            mcu.close()
        meter.close()
        try:
            supply.send_commands(["OUT0", ka.voltage_command(0.0)])
            print("SUPPLY_OUTPUT_OFF", flush=True)
        finally:
            supply.close()


if __name__ == "__main__":
    raise SystemExit(main())
