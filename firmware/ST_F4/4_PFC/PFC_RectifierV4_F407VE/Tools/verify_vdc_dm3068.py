#!/usr/bin/env python3
"""Verify the deployed DC-link calibration against the DM3068.

The KA6003P output is write-only, so the DM3068 reading is the voltage
reference.  The MCU value is decoded from bytes 12..13 of the normal
32-byte telemetry frame.  The supply is forced off in ``finally``.
"""

from __future__ import annotations

import csv
import datetime as dt
from pathlib import Path
import statistics
import time

import serial

from calibrate_vdc_dm3068 import (
    CURRENT_LIMIT_A,
    DM_HOST,
    DM_MODULE_PATH,
    DM_PORT,
    MCU_PORT,
    SUPPLY_PORT,
    KA_MODULE_PATH,
    load_module,
    read_mcu_frames,
)


OUTPUT_CSV = Path.cwd() / "VDC_DM3068_VERIFICATION.csv"
VERIFY_POINTS_V = (0.0, 10.0, 20.0, 30.0, 40.0, 50.0, 60.0)
MCU_SAMPLES_PER_POINT = 20


def main() -> int:
    ka = load_module("ka6003p_verify", KA_MODULE_PATH)
    dm = load_module("dm3068_verify", DM_MODULE_PATH)

    supply = ka.KA6003PTransmitter(SUPPLY_PORT)
    meter = dm.DM3068Socket(DM_HOST, DM_PORT)
    mcu: serial.Serial | None = None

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
        supply.send_commands(["OUT1"])

        with OUTPUT_CSV.open("w", newline="", encoding="utf-8") as output:
            writer = csv.writer(output)
            writer.writerow(
                [
                    "timestamp",
                    "setpoint_v",
                    "dm3068_v",
                    "mcu_v_mean",
                    "mcu_v_std",
                    "mcu_v_min",
                    "mcu_v_max",
                    "mean_error_v",
                    "mcu_flags",
                ]
            )

            previous = 0.0
            for target in VERIFY_POINTS_V:
                while previous + 1.0 < target:
                    previous += 1.0
                    supply.send_commands([ka.voltage_command(previous)])
                    time.sleep(0.05)

                supply.send_commands([ka.voltage_command(target)])
                previous = target
                time.sleep(0.35)

                dm_v, _ = dm.parse_response(
                    meter.query(":READ?;:VOLT:DC:RANG?")
                )
                mcu.reset_input_buffer()
                frames = read_mcu_frames(mcu, MCU_SAMPLES_PER_POINT, 3.0)
                flags = [frame[4] for frame in frames]
                mcu_values = [
                    int.from_bytes(frame[12:14], "little") / 10.0
                    for frame in frames
                ]

                if any(
                    (flag & 0x07) != 0 or (flag & 0x08) == 0
                    for flag in flags
                ):
                    raise RuntimeError(
                        f"Unsafe MCU flags at {target:.1f} V: "
                        f"{[f'0x{x:02X}' for x in flags]}"
                    )
                if not (-0.2 <= dm_v <= 60.5):
                    raise RuntimeError(
                        f"DM3068 voltage out of bounds: {dm_v:.6f} V"
                    )

                mean_v = statistics.fmean(mcu_values)
                error_v = mean_v - dm_v
                writer.writerow(
                    [
                        dt.datetime.now()
                        .astimezone()
                        .isoformat(timespec="milliseconds"),
                        f"{target:.1f}",
                        f"{dm_v:.9f}",
                        f"{mean_v:.6f}",
                        f"{statistics.pstdev(mcu_values):.6f}",
                        f"{min(mcu_values):.6f}",
                        f"{max(mcu_values):.6f}",
                        f"{error_v:.6f}",
                        f"0x{flags[-1]:02X}",
                    ]
                )
                output.flush()
                print(
                    f"VERIFY target={target:4.1f} V "
                    f"DM={dm_v:10.6f} V MCU={mean_v:7.3f} V "
                    f"ERR={error_v:+7.3f} V flags=0x{flags[-1]:02X}",
                    flush=True,
                )

        print(f"VERIFY_COMPLETE csv={OUTPUT_CSV}", flush=True)
        return 0
    finally:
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
