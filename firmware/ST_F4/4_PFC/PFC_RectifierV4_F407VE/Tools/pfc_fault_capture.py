from __future__ import annotations

"""COM16-only PFC fault capture tool.

The GUI and this program cannot own COM16 at the same time. Close the GUI
before running this tool. A detected fault is never cleared or restarted
automatically: the tool sends STOP, downloads the frozen pre-fault buffer,
writes CSV/JSON, and exits.
"""

import argparse
import csv
import json
import struct
import sys
import time
from datetime import datetime
from pathlib import Path
from typing import Any

import serial


BAUD_RATE = 115200
DEFAULT_PORT = "COM16"
TELEMETRY_SYNC = b"\xA5\x5A"
DEBUG_SYNC = b"\xD6\x6D"
COMMAND_SYNC = b"\xC3\x3C"
COMMAND_VERSION = 1
DEBUG_FRAME_SIZE = 32

TELEMETRY_FORMATS = {
    2: "<2sBBBBIHHhhhHHHhHH",
    3: "<2sBBBBBBIHHhhhHHHhHhH",
    4: "<2sBBBBBBIHHhhhHHHhHhBBH",
}

CMD_PING = 0x01
CMD_STOP = 0x02
CMD_CLEAR = 0x03
CMD_START = 0x04
CMD_DUMP = 0x05
CMD_ARM = 0x06

DEBUG_HEADER = 0x01
DEBUG_SAMPLE = 0x02
DEBUG_END = 0x03
DEBUG_ACK = 0x04

FAULT_NAMES = {
    0x00: "manual_stop",
    0x01: "over_current",
    0x02: "phase_sync",
    0x03: "over_voltage",
}


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class WireParser:
    def __init__(self) -> None:
        self.buffer = bytearray()
        self.crc_errors = 0

    def feed(self, data: bytes) -> list[tuple[str, dict[str, Any]]]:
        self.buffer.extend(data)
        events: list[tuple[str, dict[str, Any]]] = []
        while True:
            telemetry_at = self.buffer.find(TELEMETRY_SYNC)
            debug_at = self.buffer.find(DEBUG_SYNC)
            candidates = [position for position in (telemetry_at, debug_at) if position >= 0]
            if not candidates:
                self.buffer[:] = self.buffer[-1:] if self.buffer[-1:] in (b"\xA5", b"\xD6") else b""
                break
            start = min(candidates)
            if start:
                del self.buffer[:start]
            if len(self.buffer) < 3:
                break

            if self.buffer[:2] == TELEMETRY_SYNC:
                version = self.buffer[2]
                frame_format = TELEMETRY_FORMATS.get(version)
                if frame_format is None:
                    del self.buffer[0]
                    continue
                size = struct.calcsize(frame_format)
                if len(self.buffer) < size:
                    break
                packet = bytes(self.buffer[:size])
                values = struct.unpack(frame_format, packet)
                if crc16_ccitt(packet[:-2]) != values[-1]:
                    self.crc_errors += 1
                    del self.buffer[0]
                    continue
                del self.buffer[:size]
                if version >= 3:
                    events.append(("telemetry", {
                        "version": 3,
                        "sequence": values[2],
                        "flags": values[3],
                        "keys": values[4],
                        "fault_code": values[5],
                        "capture_state": values[6],
                        "uptime_s": values[7],
                        "vac_rms_v": values[8] / 10.0,
                        "vdc_v": values[9] / 10.0,
                        "iac_a": values[10] / 100.0,
                        "vac_v": values[11] / 10.0,
                        "modulation": values[12] / 10000.0,
                        "vdc_reference_v": values[13] / 10.0,
                        "iac_rms_a": values[14] / 100.0,
                        "iac_raw": values[15],
                        "idc_a": values[16] / 100.0,
                        "idc_raw": values[17],
                        "input_power_w": values[18] / 10.0,
                    }))
                else:
                    events.append(("telemetry", {
                        "version": 2,
                        "sequence": values[2],
                        "flags": values[3],
                        "keys": values[4],
                        "fault_code": None,
                        "capture_state": None,
                        "uptime_s": values[5],
                        "vac_rms_v": values[6] / 10.0,
                        "vdc_v": values[7] / 10.0,
                        "iac_a": values[8] / 100.0,
                        "vac_v": values[9] / 10.0,
                        "modulation": values[10] / 10000.0,
                        "vdc_reference_v": values[11] / 10.0,
                        "iac_rms_a": values[12] / 100.0,
                        "iac_raw": values[13],
                        "idc_a": values[14] / 100.0,
                        "idc_raw": values[15],
                        "input_power_w": None,
                    }))
                continue

            if len(self.buffer) < DEBUG_FRAME_SIZE:
                break
            packet = bytes(self.buffer[:DEBUG_FRAME_SIZE])
            received_crc = struct.unpack_from("<H", packet, 30)[0]
            if crc16_ccitt(packet[:30]) != received_crc:
                self.crc_errors += 1
                del self.buffer[0]
                continue
            del self.buffer[:DEBUG_FRAME_SIZE]
            frame_type = packet[3]
            index = struct.unpack_from("<H", packet, 4)[0]
            if frame_type == DEBUG_ACK:
                events.append(("ack", {
                    "command": packet[6],
                    "status": packet[7],
                    "sequence": packet[8],
                    "fault_code": packet[9],
                    "capture_state": packet[10],
                    "sample_count": struct.unpack_from("<H", packet, 12)[0],
                }))
            elif frame_type == DEBUG_HEADER:
                events.append(("header", {
                    "sample_count": struct.unpack_from("<H", packet, 6)[0],
                    "sample_rate_hz": struct.unpack_from("<H", packet, 8)[0],
                    "fault_code": struct.unpack_from("<H", packet, 10)[0],
                    "capture_state": struct.unpack_from("<H", packet, 12)[0],
                    "freeze_uptime_ms": struct.unpack_from("<I", packet, 14)[0],
                    "buffer_capacity": struct.unpack_from("<H", packet, 18)[0],
                    "sample_size": struct.unpack_from("<H", packet, 20)[0],
                    "vdc_reference_v": struct.unpack_from("<H", packet, 22)[0] / 10.0,
                }))
            elif frame_type == DEBUG_SAMPLE:
                values = struct.unpack_from("<4HhhHhhhhH", packet, 6)
                events.append(("sample", {
                    "index": index,
                    "iac_raw": values[0],
                    "vdc_raw": values[1],
                    "vac_raw": values[2],
                    "idc_raw": values[3],
                    "vac_v": values[4] / 10.0,
                    "iac_a": values[5] / 100.0,
                    "vdc_v": values[6] / 10.0,
                    "idc_a": values[7] / 100.0,
                    "modulation": values[8] / 10000.0,
                    "phase": values[9] / 10000.0,
                    "iref_a": values[10] / 100.0,
                    "iamp_a": values[11] / 100.0,
                }))
            elif frame_type == DEBUG_END:
                events.append(("end", {
                    "sample_count": struct.unpack_from("<H", packet, 6)[0],
                    "fault_code": struct.unpack_from("<H", packet, 8)[0],
                }))
        return events


class CaptureClient:
    def __init__(self, port: str) -> None:
        self.serial = serial.Serial(port, BAUD_RATE, timeout=0.05, write_timeout=1.0)
        self.serial.reset_input_buffer()
        self.parser = WireParser()
        self.command_sequence = 0
        self.last_telemetry: dict[str, Any] | None = None
        self.deferred_events: list[tuple[str, dict[str, Any]]] = []

    def close(self) -> None:
        self.serial.close()

    def read_events(self, duration_s: float = 0.1) -> list[tuple[str, dict[str, Any]]]:
        deadline = time.monotonic() + duration_s
        events = self.deferred_events
        self.deferred_events = []
        while time.monotonic() < deadline:
            data = self.serial.read(max(1, self.serial.in_waiting))
            if data:
                parsed = self.parser.feed(data)
                for kind, value in parsed:
                    if kind == "telemetry":
                        self.last_telemetry = value
                    events.append((kind, value))
            elif events:
                break
        return events

    def wait_telemetry(self, timeout_s: float = 3.0) -> dict[str, Any]:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            for kind, value in self.read_events(0.2):
                if kind == "telemetry":
                    return value
        raise TimeoutError("COM16 did not provide a valid telemetry frame")

    def command(self, command: int, timeout_s: float = 2.0) -> dict[str, Any]:
        self.command_sequence = (self.command_sequence + 1) & 0xFF
        body = COMMAND_SYNC + bytes((COMMAND_VERSION, command, self.command_sequence, 0))
        packet = body + struct.pack("<H", crc16_ccitt(body))
        self.serial.write(packet)
        self.serial.flush()
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            events = self.read_events(0.2)
            for index, (kind, value) in enumerate(events):
                if (kind == "ack" and value["command"] == command and
                        value["sequence"] == self.command_sequence):
                    self.deferred_events.extend(events[:index])
                    self.deferred_events.extend(events[index + 1:])
                    return value
        raise TimeoutError(f"command 0x{command:02X} acknowledgement timed out")

    def dump(self, timeout_s: float = 20.0) -> tuple[dict[str, Any], list[dict[str, Any]]]:
        ack = self.command(CMD_DUMP)
        if ack["status"] != 0:
            raise RuntimeError(f"DUMP rejected with status {ack['status']}")
        header: dict[str, Any] | None = None
        samples: list[dict[str, Any]] = []
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            for kind, value in self.read_events(0.3):
                if kind == "header":
                    header = value
                elif kind == "sample":
                    samples.append(value)
                elif kind == "end":
                    if header is None:
                        raise RuntimeError("capture END arrived before HEADER")
                    expected = int(header["sample_count"])
                    if len(samples) != expected:
                        raise RuntimeError(f"capture incomplete: {len(samples)}/{expected} samples")
                    return header, samples
        raise TimeoutError("capture download timed out")


def save_capture(output_dir: Path, header: dict[str, Any], samples: list[dict[str, Any]],
                 last_telemetry: dict[str, Any] | None, crc_errors: int) -> tuple[Path, Path]:
    output_dir.mkdir(parents=True, exist_ok=True)
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    fault_code = int(header["fault_code"])
    stem = f"pfc_fault_{timestamp}_0x{fault_code:02X}"
    csv_path = output_dir / f"{stem}.csv"
    json_path = output_dir / f"{stem}.json"
    rate = int(header["sample_rate_hz"])
    final_index = max(0, len(samples) - 1)
    rows: list[dict[str, Any]] = []
    for sample in samples:
        row = dict(sample)
        row["time_before_stop_ms"] = (int(sample["index"]) - final_index) * 1000.0 / rate
        rows.append(row)
    fieldnames = [
        "index", "time_before_stop_ms", "iac_raw", "vdc_raw", "vac_raw", "idc_raw",
        "vac_v", "iac_a", "vdc_v", "idc_a", "modulation", "phase", "iref_a", "iamp_a",
    ]
    with csv_path.open("w", newline="", encoding="utf-8-sig") as stream:
        writer = csv.DictWriter(stream, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)
    metadata = {
        "captured_at": datetime.now().astimezone().isoformat(timespec="seconds"),
        "fault_code": fault_code,
        "fault_name": FAULT_NAMES.get(fault_code, "unknown"),
        "header": header,
        "last_telemetry": last_telemetry,
        "received_samples": len(samples),
        "wire_crc_errors": crc_errors,
        "csv": str(csv_path.resolve()),
    }
    json_path.write_text(json.dumps(metadata, ensure_ascii=False, indent=2), encoding="utf-8")
    return csv_path, json_path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="PFC COM16 pre-fault waveform capture")
    parser.add_argument("--port", default=DEFAULT_PORT)
    parser.add_argument("--start", action="store_true",
                        help="clear a non-faulted stopped state and start one monitored run")
    parser.add_argument("--clear-existing", action="store_true",
                        help="discard an existing fault only when used together with --start")
    parser.add_argument("--timeout", type=float, default=0.0,
                        help="monitor timeout in seconds; 0 waits indefinitely")
    parser.add_argument("--output", type=Path,
                        default=Path(__file__).resolve().parents[1] / "debug_captures")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    client: CaptureClient | None = None
    try:
        client = CaptureClient(args.port)
        telemetry = client.wait_telemetry()
        if telemetry["version"] < 3:
            raise RuntimeError("MCU is not running the V3 serial-debug firmware")
        ping = client.command(CMD_PING)
        if ping["status"] != 0:
            raise RuntimeError(f"PING rejected with status {ping['status']}")
        print(f"{args.port} connected: VAC={telemetry['vac_rms_v']:.1f}V "
              f"VDC={telemetry['vdc_v']:.1f}V flags=0x{telemetry['flags']:02X}")

        if telemetry["flags"] & 0x04:
            if not (args.start and args.clear_existing):
                print("Existing fault found; downloading it without clearing or restarting.")
                header, samples = client.dump()
                csv_path, json_path = save_capture(args.output, header, samples,
                                                    client.last_telemetry, client.parser.crc_errors)
                print(f"Saved {len(samples)} samples: {csv_path}")
                print(f"Metadata: {json_path}")
                return 0

        if args.start:
            stop_ack = client.command(CMD_STOP)
            if stop_ack["status"] != 0:
                raise RuntimeError(f"STOP rejected with status {stop_ack['status']}")
            if args.clear_existing:
                clear_ack = client.command(CMD_CLEAR)
                if clear_ack["status"] != 0:
                    raise RuntimeError(f"CLEAR rejected with status {clear_ack['status']}")
            start_ack = client.command(CMD_START)
            if start_ack["status"] != 0:
                raise RuntimeError(f"START rejected with status {start_ack['status']}")
            print("One monitored run started. It will never auto-restart after a fault.")
        else:
            print("Monitor-only mode; the script did not start or clear the PFC.")

        started = time.monotonic()
        last_print = 0.0
        while args.timeout <= 0.0 or time.monotonic() - started < args.timeout:
            for kind, value in client.read_events(0.25):
                if kind != "telemetry":
                    continue
                if time.monotonic() - last_print >= 1.0:
                    print(f"RUN={bool(value['flags'] & 0x02)} VDC={value['vdc_v']:.1f}V "
                          f"IAC={value['iac_rms_a']:.2f}A P={value['input_power_w']:.1f}W "
                          f"fault=0x{int(value['fault_code'] or 0):02X}")
                    last_print = time.monotonic()
                if value["flags"] & 0x04:
                    client.command(CMD_STOP)
                    header, samples = client.dump()
                    csv_path, json_path = save_capture(args.output, header, samples,
                                                        client.last_telemetry, client.parser.crc_errors)
                    print(f"Fault 0x{int(header['fault_code']):02X}; PWM stopped.")
                    print(f"Saved {len(samples)} samples: {csv_path}")
                    print(f"Metadata: {json_path}")
                    return 0
        print("Monitor timeout reached; no fault was cleared or restarted.")
        return 0
    except (OSError, serial.SerialException, TimeoutError, RuntimeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Interrupted; no automatic clear or restart was issued.")
        return 130
    finally:
        if client is not None:
            client.close()


if __name__ == "__main__":
    raise SystemExit(main())
