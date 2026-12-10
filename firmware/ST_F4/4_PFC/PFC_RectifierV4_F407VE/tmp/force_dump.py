"""Force-download whatever is currently frozen in MCU RAM via DUMP command,
regardless of fault_code state. Useful when capture_state=FROZEN but fault
was already cleared (KEY4)."""
import sys, time, json
from pathlib import Path
sys.path.insert(0, r"C:\Users\hmg\Desktop\PFC整流器\Tools")
from pfc_fault_capture import (
    CaptureClient, save_capture, CMD_PING, CMD_STOP, CMD_DUMP,
    FAULT_NAMES, DEFAULT_PORT, BAUD_RATE,
)
from datetime import datetime

PORT = DEFAULT_PORT
client = CaptureClient(PORT)
try:
    tel = client.wait_telemetry(timeout_s=3.0)
    print(f"Connected: flags=0x{tel['flags']:02X} "
          f"fault_code=0x{tel['fault_code']:02X} "
          f"capture_state={tel['capture_state']}")
    if tel["capture_state"] != 2:
        print("WARNING: capture_state != FROZEN, no snapshot to download")
        sys.exit(1)

    print("Sending PING...")
    ack = client.command(CMD_PING)
    print(f"  ACK status={ack['status']}")

    print("Sending STOP to defreeze into DUMP-ready state...")
    ack = client.command(CMD_STOP)
    print(f"  ACK status={ack['status']}")

    print("Sending DUMP...")
    header, samples = client.dump(timeout_s=30.0)
    print(f"Got {len(samples)} samples, fault_code=0x{header['fault_code']:02X} "
          f"({FAULT_NAMES.get(header['fault_code'], '?')})")
    print(f"Header: {json.dumps({k:v for k,v in header.items() if k != 'samples'}, indent=2)}")

    output_dir = Path(r"C:\Users\hmg\Desktop\PFC整流器\debug_captures")
    csv_path, json_path = save_capture(output_dir, header, samples, client.last_telemetry, 0)
    print(f"Saved: {csv_path}")
    print(f"Saved: {json_path}")
finally:
    client.close()
