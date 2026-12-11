"""Read-only DM40A BLE transport and measurement decoder."""

import asyncio
import struct
from dataclasses import dataclass
from decimal import Decimal

SERVICE_UUID = "0000fff0-0000-1000-8000-00805f9b34fb"
WRITE_UUID = "0000fff3-0000-1000-8000-00805f9b34fb"
NOTIFY_UUID = "0000fff1-0000-1000-8000-00805f9b34fb"
IDENTIFY = bytes.fromhex("AF FF FF 00 00 53")
POLL = bytes.fromhex("AF 05 03 09 00 40")
IDENTIFY_REPLY = bytes.fromhex("DF FF FF 00 03")
POLL_REPLY = bytes.fromhex("DF 05 03 09 0B")
REPLY_LENGTHS = {IDENTIFY_REPLY: 9, POLL_REPLY: 17}

MEASUREMENT_MODES = {
    (0, 0): ("直流电压", ("mV", "V")),
    (0, 1): ("交流电压", ("mV", "V")),
    (0, 2): ("交直流电压", ("mV", "V")),
    (1, 0): ("直流电流", ("µA", "mA", "A")),
    (1, 1): ("交流电流", ("µA", "mA", "A")),
    (1, 2): ("交直流电流", ("µA", "mA", "A")),
    (2, 0): ("电阻", ("Ω", "kΩ", "MΩ")),
    (2, 1): ("在线电阻", ("Ω", "kΩ", "MΩ")),
    (3, 0): ("电容", ("nF", "µF", "mF")),
    (4, 0): ("二极管", ("mV", "V")),
    (4, 1): ("通断", ("Ω", "kΩ", "MΩ")),
    (5, 0): ("频率", ("Hz", "kHz", "MHz")),
    (5, 1): ("温度", ("°C", "°F")),
}
RANGES = {
    0: ("400 mV", "4 V", "40 V", "400 V", "1000 V", "AUTO", "AUTO+"),
    1: ("400 µA", "4 mA", "40 mA", "400 mA", "4 A", "10 A", "AUTO", "AUTO+"),
    2: ("400 Ω", "4 kΩ", "40 kΩ", "400 kΩ", "4 MΩ", "40 MΩ", "AUTO"),
}


class FrameBuffer:
    """Extract the two expected reply types from successive notifications."""

    def __init__(self):
        self.pending = bytearray()

    def feed(self, data):
        self.pending.extend(data)
        while self.pending:
            marker = self.pending.find(0xDF)
            if marker == -1:
                self.pending.clear()
                break
            del self.pending[:marker]
            if len(self.pending) < 5:
                break
            length = REPLY_LENGTHS.get(bytes(self.pending[:5]))
            if length and len(self.pending) < length:
                break
            if length and sum(self.pending[:length]) % 256 == 0:
                frame = bytes(self.pending[:length])
                del self.pending[:length]
                yield frame
            else:
                del self.pending[0]


@dataclass(frozen=True)
class Reading:
    mode: str
    meter_range: str
    value: Decimal | None
    unit: str
    overload: bool
    flags: tuple[str, ...]

    @property
    def display(self):
        if self.overload:
            return "OL"
        return format(self.value, "f") if self.value is not None else "—"


def decode_reading(frame):
    if len(frame) != 17 or not frame.startswith(POLL_REPLY) or sum(frame) % 256:
        raise ValueError("无效的 DM40A 测量帧")

    gear, status, _, _, info, _, _, counts = struct.unpack_from("<BBBBBHHH", frame, 5)
    function, range_index, variant = gear & 7, (gear >> 3) & 7, gear >> 6
    mode, units = MEASUREMENT_MODES.get((function, variant), ("未识别的档位", ()))
    range_labels = RANGES.get(function, ())
    meter_range = range_labels[range_index] if range_index < len(range_labels) else ""
    unit_index = (info >> 4) & 3
    unit = units[unit_index] if unit_index < len(units) else ""
    flags = tuple(label for bit, label in ((3, "充电中"), (5, "REL"), (6, "锁定"), (7, "HOLD"))
                  if status & (1 << bit))

    overload = counts == 0xFFFF
    value = None
    if unit and not overload:
        if function == 4 and variant == 1 and info >> 6 == 2:
            counts += 65520
        value = Decimal(counts).scaleb(-((info >> 1) & 7))
        if info & 1:
            value = value.copy_negate()
    return Reading(mode, meter_range, value, unit, overload, flags)


async def scan_meters():
    """Return (name, BLEDevice) pairs from DM40A advertisements."""
    from bleak import BleakScanner

    matches = {}
    first_match = asyncio.Event()

    def on_advertisement(device, advertisement):
        for name in (advertisement.local_name, device.name):
            if name and "DM40A" in name.upper():
                matches[device.address] = (name, device)
                first_match.set()
                break

    async with BleakScanner(on_advertisement):
        try:
            await asyncio.wait_for(first_match.wait(), timeout=15)
        except asyncio.TimeoutError:
            pass
        else:
            await asyncio.sleep(2)
    return sorted(matches.values(), key=lambda entry: (entry[0], entry[1].address))


async def stream_readings(device, on_reading, on_ready):
    """Identify a DM40A and poll its main display until cancelled or disconnected."""
    from bleak import BleakClient

    loop = asyncio.get_running_loop()
    frames = FrameBuffer()
    incoming = asyncio.Queue()

    def on_notification(_characteristic, data):
        for frame in frames.feed(data):
            incoming.put_nowait(frame)

    async with BleakClient(device, timeout=12) as client:
        service = client.services.get_service(SERVICE_UUID)
        if service is None:
            raise RuntimeError("设备未提供 DM40A 的 FFF0 服务")
        write = service.get_characteristic(WRITE_UUID)
        notify = service.get_characteristic(NOTIFY_UUID)
        if write is None or notify is None:
            raise RuntimeError("设备缺少 FFF3 写入或 FFF1 通知特征")

        async def exchange(request, reply, timeout):
            frames.pending.clear()
            while not incoming.empty():
                incoming.get_nowait()
            await asyncio.wait_for(client.write_gatt_char(write, request, response=False), timeout)
            deadline = loop.time() + timeout
            while True:
                frame = await asyncio.wait_for(incoming.get(), max(0, deadline - loop.time()))
                if frame.startswith(reply):
                    return frame

        await asyncio.wait_for(client.start_notify(notify, on_notification), 5)
        try:
            identity = await exchange(IDENTIFY, IDENTIFY_REPLY, 2.0)
        except asyncio.TimeoutError:
            raise RuntimeError("万用表未回应识别请求，请检查蓝牙图标和其他上位机的连接") from None
        if identity[5:8] != b"\x05\x03A":
            raise RuntimeError("设备识别回复与 DM40A 不匹配")

        on_ready()
        misses = 0
        while client.is_connected:
            started = loop.time()
            try:
                frame = await exchange(POLL, POLL_REPLY, 0.75)
            except asyncio.TimeoutError:
                misses += 1
                if misses == 3:
                    raise RuntimeError("连续三次未收到有效读数，请重新连接") from None
            else:
                misses = 0
                on_reading(decode_reading(frame))
            await asyncio.sleep(max(0, 0.25 - (loop.time() - started)))

    raise RuntimeError("万用表蓝牙连接已断开")
