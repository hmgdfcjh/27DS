#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
纳普 PM9200 数字功率计控制面板（零第三方依赖，支持 CLI / 模块导入 / GUI）

功能
----
* 串口：零第三方依赖 Win32Serial（支持 STM32 USB CDC 虚拟串口 DTR/RTS 置位），
  支持自动探测或指定端口连接（指定 --port 时绝不扫描其他端口）。
* 协议：
  - 主协议：NapiProtocol (NAPUI)，帧头 0x55/0xAA + sum8 校验：
    0x10 Get基本数据 (24B) / 0x11 Get所有数据 (72B) / 0x39 Get所有配置 (76B/88B)。
  - 兼容协议：NapiModbus (Modbus RTU FC 0x03 + CRC16 + Covert32 大端字序)，
    支持 0x0100 常规数据与 0x40/0x7E/0xBC 配置读取。
* 数据安全：所有 IEEE-754 float32 均经 math.isfinite() 清洗，NaN/Inf 转为 None / null，
  JSON 输出严格遵循 RFC 8259 (allow_nan=False)。
* 界面：深色主题 tkinter 实时监控面板，显示电压/电流/功率/频率/功率因数/THD 与只读配置。

命令行（不开界面）
------------------
    python PM9200_Control.py --port COM17 --basic
    python PM9200_Control.py --port COM17 --all --json
    python PM9200_Control.py --port COM17 --config --json
    python PM9200_Control.py --port COM17 --watch 0.5
    python PM9200_Control.py --port COM17 --baud 9600 --addr 1 --protocol napui --basic
"""

import argparse
import ctypes
import json
import math
import os
import struct
import sys
import time
import traceback
import winreg
from ctypes import wintypes

DEFAULT_BAUDRATE = 9600
DEFAULT_ADDR = 1
SUPPORTED_BAUDS = (9600, 19200, 38400, 57600, 115200)
UPDATE_RATE_MAP = {
    0: "0.1s",
    1: "0.25s",
    2: "0.5s",
    3: "1s",
    4: "2s",
    5: "5s",
}

# --------------------------------------------------------------------------
# 配色（与 KA6003P 控制面板对齐）
# --------------------------------------------------------------------------
BG = "#0d1117"
CARD = "#161b22"
EDGE = "#232a33"
TEXT = "#e6edf3"
MUTED = "#8b949e"
DIM = "#5b6675"
ACCENT = "#38bdf8"
AMBER = "#f59e0b"
OK = "#3fb950"
ERR = "#f85149"
BTN = "#1f2630"
BTN_HOVER = "#2b3542"
FONT = "Microsoft YaHei UI"
MONO = "Consolas"


# --------------------------------------------------------------------------
# Win32 串口（不依赖 pyserial，完整 DCB + DTR/RTS 支持 STM32 VCP）
# --------------------------------------------------------------------------
GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
PURGE_RXABORT = 0x0002
PURGE_TXCLEAR = 0x0004
PURGE_RXCLEAR = 0x0008
MAXDWORD = 0xFFFFFFFF
ERROR_OPERATION_ABORTED = 995
SETRTS = 3
SETDTR = 5


class DCB(ctypes.Structure):
    _fields_ = [
        ("DCBlength", wintypes.DWORD),
        ("BaudRate", wintypes.DWORD),
        ("fBinary", wintypes.DWORD, 1),
        ("fParity", wintypes.DWORD, 1),
        ("fOutxCtsFlow", wintypes.DWORD, 1),
        ("fOutxDsrFlow", wintypes.DWORD, 1),
        ("fDtrControl", wintypes.DWORD, 2),
        ("fDsrSensitivity", wintypes.DWORD, 1),
        ("fTXContinueOnXoff", wintypes.DWORD, 1),
        ("fOutX", wintypes.DWORD, 1),
        ("fInX", wintypes.DWORD, 1),
        ("fErrorChar", wintypes.DWORD, 1),
        ("fNull", wintypes.DWORD, 1),
        ("fRtsControl", wintypes.DWORD, 2),
        ("fAbortOnError", wintypes.DWORD, 1),
        ("fDummy2", wintypes.DWORD, 17),
        ("wReserved", wintypes.WORD),
        ("XonLim", wintypes.WORD),
        ("XoffLim", wintypes.WORD),
        ("ByteSize", wintypes.BYTE),
        ("Parity", wintypes.BYTE),
        ("StopBits", wintypes.BYTE),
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


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateFileW.restype = wintypes.HANDLE
kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE,
]
kernel32.GetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
kernel32.BuildCommDCBW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(DCB)]
kernel32.SetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
kernel32.EscapeCommFunction.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.SetCommTimeouts.argtypes = [wintypes.HANDLE, ctypes.POINTER(COMMTIMEOUTS)]
kernel32.SetupComm.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]
kernel32.PurgeComm.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.ReadFile.argtypes = [
    wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
]
kernel32.WriteFile.argtypes = [
    wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
]
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]


class Win32Serial(object):
    def __init__(self, port, baud=DEFAULT_BAUDRATE):
        self.port = port
        self.baud = int(baud)
        self.handle = None
        self.error = ""

    def open(self):
        path = "\\\\.\\%s" % self.port
        handle = kernel32.CreateFileW(
            path, GENERIC_READ | GENERIC_WRITE, 0, None, OPEN_EXISTING, 0, None
        )
        if handle in (None, wintypes.HANDLE(-1).value):
            code = ctypes.get_last_error()
            self.error = "打不开 %s（被占用或不存在，错误码 %d）" % (self.port, code)
            return False
        self.handle = handle
        dcb = DCB()
        dcb.DCBlength = ctypes.sizeof(DCB)
        if not kernel32.GetCommState(handle, ctypes.byref(dcb)):
            # 若 GetCommState 失败，仍保留清零后的 DCBlength 继续由 BuildCommDCBW 填充
            dcb = DCB()
            dcb.DCBlength = ctypes.sizeof(DCB)
        if not kernel32.BuildCommDCBW(
            "baud=%d parity=N data=8 stop=1" % self.baud, ctypes.byref(dcb)
        ):
            self.error = "BuildCommDCBW 失败"
            self.close()
            return False
        dcb.DCBlength = ctypes.sizeof(DCB)
        dcb.BaudRate = self.baud
        dcb.ByteSize = 8
        dcb.Parity = 0
        dcb.StopBits = 0
        dcb.fBinary = 1
        dcb.fParity = 0
        dcb.fOutxCtsFlow = 0
        dcb.fOutxDsrFlow = 0
        dcb.fDtrControl = 1   # DTR_CONTROL_ENABLE（STM32 USB CDC 必需）
        dcb.fDsrSensitivity = 0
        dcb.fOutX = 0
        dcb.fInX = 0
        dcb.fNull = 0
        dcb.fRtsControl = 1   # RTS_CONTROL_ENABLE
        dcb.fAbortOnError = 0
        if not kernel32.SetCommState(handle, ctypes.byref(dcb)):
            code = ctypes.get_last_error()
            self.error = "SetCommState 失败（错误码 %d）" % code
            self.close()
            return False
        kernel32.EscapeCommFunction(handle, SETDTR)
        kernel32.EscapeCommFunction(handle, SETRTS)
        kernel32.SetCommTimeouts(
            handle, ctypes.byref(COMMTIMEOUTS(MAXDWORD, 0, 50, 0, 500))
        )
        kernel32.SetupComm(handle, 4096, 4096)
        kernel32.PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR)
        return True

    def purge(self):
        if self.handle is not None:
            kernel32.PurgeComm(
                self.handle, PURGE_RXABORT | PURGE_RXCLEAR | PURGE_TXCLEAR
            )

    def read(self, size=256):
        if self.handle is None:
            return None
        buf = ctypes.create_string_buffer(size)
        got = wintypes.DWORD(0)
        if not kernel32.ReadFile(self.handle, buf, size, ctypes.byref(got), None):
            code = ctypes.get_last_error()
            if code in (0, ERROR_OPERATION_ABORTED):
                return b""
            self.error = "读串口失败（%d）" % code
            return None
        return buf.raw[: got.value]

    def write(self, data):
        if self.handle is None:
            return 0
        done = wintypes.DWORD(0)
        if not kernel32.WriteFile(
            self.handle, data, len(data), ctypes.byref(done), None
        ):
            code = ctypes.get_last_error()
            self.error = "写串口失败（%d）" % code
            return 0
        return done.value

    def close(self):
        if self.handle is not None:
            kernel32.CloseHandle(self.handle)
            self.handle = None


def list_ports():
    ports = []
    try:
        key = winreg.OpenKey(
            winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM"
        )
    except OSError:
        return ports
    try:
        index = 0
        while True:
            try:
                _, value, _ = winreg.EnumValue(key, index)
            except OSError:
                break
            ports.append(str(value))
            index += 1
    finally:
        winreg.CloseKey(key)

    def sort_key(name):
        digits = "".join(ch for ch in name if ch.isdigit())
        return (int(digits) if digits else 0, name)

    return sorted(set(ports), key=sort_key)


# --------------------------------------------------------------------------
# 协议工具函数（NapiProtocol / NAPUI & NapiModbus）
# --------------------------------------------------------------------------
NAPI_REQ_FLAG = 0x55
NAPI_RSP_FLAG = 0xAA
CMD_GET_BASIC = 0x10
CMD_GET_ALL = 0x11
CMD_GET_CONFIG = 0x39
LEN_BASIC = 24
LEN_ALL = 72
LEN_CONFIG = 88
LEN_CONFIG_PM9200 = 76


def sanitize_float(val):
    """将 NaN / Inf 清洗为 None，正常数值返回 float。"""
    if val is None:
        return None
    f = float(val)
    return f if math.isfinite(f) else None


def _unpack_le_f32(buf, offset):
    return sanitize_float(struct.unpack_from("<f", buf, offset)[0])


def _unpack_be_f32(buf, offset):
    return sanitize_float(struct.unpack_from(">f", buf, offset)[0])


def _unpack_be_u32(buf, offset):
    return struct.unpack_from(">I", buf, offset)[0]


def napi_checksum(data):
    return sum(data) & 0xFF


def build_napi_request(addr, cmd, param=None):
    """构造 NapiProtocol 请求帧（无参 4 字节 / float32 写参 8 字节）。"""
    addr_b = int(addr) & 0xFF
    cmd_b = int(cmd) & 0xFF
    if param is None:
        head = bytes((NAPI_REQ_FLAG, addr_b, cmd_b))
        return head + bytes((napi_checksum(head),))
    payload = struct.pack(">f", float(param))
    head = bytes((NAPI_REQ_FLAG, addr_b, cmd_b)) + payload
    return head + bytes((napi_checksum(head),))


def _verify_napi_frame(frame, expected_cmd, expected_lens, addr=None):
    if isinstance(expected_lens, int):
        expected_lens = (expected_lens,)
    if not isinstance(frame, (bytes, bytearray)) or len(frame) not in expected_lens:
        raise ValueError(
            "NAPUI 帧长度错误：期望 %s，实际 %d" % (expected_lens, len(frame))
        )
    if frame[0] != NAPI_RSP_FLAG:
        raise ValueError("NAPUI 帧头错误：0x%02X" % frame[0])
    if addr is not None and frame[1] != (int(addr) & 0xFF):
        raise ValueError("NAPUI 地址不匹配：期望 %d，实际 %d" % (addr, frame[1]))
    if frame[2] != expected_cmd:
        raise ValueError(
            "NAPUI 命令码不匹配：期望 0x%02X，实际 0x%02X" % (expected_cmd, frame[2])
        )
    expected_sum = napi_checksum(frame[:-1])
    if frame[-1] != expected_sum:
        raise ValueError(
            "NAPUI 校验和错误：期望 0x%02X，实际 0x%02X" % (expected_sum, frame[-1])
        )


def parse_napi_basic(frame, addr=None):
    """解析 0x10 (Get基本数据, 24B)。"""
    _verify_napi_frame(frame, CMD_GET_BASIC, LEN_BASIC, addr=addr)
    return {
        "protocol": "napui",
        "addr": frame[1],
        "voltage": _unpack_le_f32(frame, 3),
        "current": _unpack_le_f32(frame, 7),
        "power": _unpack_le_f32(frame, 11),
        "frequency": _unpack_le_f32(frame, 15),
        "power_factor": _unpack_le_f32(frame, 19),
    }


def parse_napi_all_data(frame, addr=None):
    """
    解析 0x11 (Get所有数据, 72B)。
    实机验证：PM9200 固件在 0x11 中 offset 15 为频率 (Hz)、offset 19 为功率因数（与 0x10 一致；
    官方 Protocol.dll 反编译中曾把这两个字段顺序写反）。
    """
    _verify_napi_frame(frame, CMD_GET_ALL, LEN_ALL, addr=addr)
    return {
        "protocol": "napui",
        "addr": frame[1],
        "voltage": _unpack_le_f32(frame, 3),
        "current": _unpack_le_f32(frame, 7),
        "power": _unpack_le_f32(frame, 11),
        "frequency": _unpack_le_f32(frame, 15),
        "power_factor": _unpack_le_f32(frame, 19),
        "v_thd": _unpack_le_f32(frame, 23),
        "v_thd_abs": _unpack_le_f32(frame, 27),
        "i_thd": _unpack_le_f32(frame, 31),
        "i_thd_abs": _unpack_le_f32(frame, 35),
        "i_upper_limit": _unpack_le_f32(frame, 39),
        "p_upper_limit": _unpack_le_f32(frame, 43),
        "pf_upper_limit": _unpack_le_f32(frame, 47),
        "i_lower_limit": _unpack_le_f32(frame, 51),
        "p_lower_limit": _unpack_le_f32(frame, 55),
        "pf_lower_limit": _unpack_le_f32(frame, 59),
    }


def _rate_text(rate_val):
    if rate_val is None:
        return "---"
    idx = int(round(rate_val))
    return UPDATE_RATE_MAP.get(idx, "索引 %d" % idx)


def parse_napi_config(frame, addr=None):
    """
    解析 0x39 (Get所有配置)。
    兼容两种帧长：
    - 88B (21 floats): Protocol.dll 定义的完整配置帧
    - 76B (18 floats): PM9200 实机返回帧（前 17 项对应倍率/门限/报警开关/继电器，第 18 项为蜂鸣长度）
    """
    _verify_napi_frame(frame, CMD_GET_CONFIG, (LEN_CONFIG_PM9200, LEN_CONFIG), addr=addr)
    fields_common = [
        "voltage_ratio",
        "current_ratio",
        "v_alarm_upper",
        "v_alarm_lower",
        "i_alarm_upper",
        "i_alarm_lower",
        "p_alarm_upper",
        "p_alarm_lower",
        "pf_alarm_upper",
        "pf_alarm_lower",
        "alarm_master_enable",
        "v_alarm_enable",
        "i_alarm_enable",
        "p_alarm_enable",
        "pf_alarm_enable",
        "zero_alarm_allow",
        "alarm_relay_mode",
    ]
    out = {"protocol": "napui", "addr": frame[1], "frame_len": len(frame)}
    for idx, name in enumerate(fields_common):
        out[name] = _unpack_le_f32(frame, 3 + idx * 4)

    if len(frame) == LEN_CONFIG:
        out["alarm_flash_allow"] = _unpack_le_f32(frame, 71)
        out["display_update_rate"] = _unpack_le_f32(frame, 75)
        out["alarm_delay_count"] = _unpack_le_f32(frame, 79)
        out["alarm_beep_length"] = _unpack_le_f32(frame, 83)
    else:
        out["alarm_flash_allow"] = None
        out["display_update_rate"] = None
        out["alarm_delay_count"] = None
        out["alarm_beep_length"] = _unpack_le_f32(frame, 71)

    out["display_update_rate_text"] = _rate_text(out["display_update_rate"])
    relay_mode = out["alarm_relay_mode"]
    if relay_mode is None:
        out["alarm_relay_mode_text"] = "---"
    elif int(round(relay_mode)) == 1:
        out["alarm_relay_mode_text"] = "GONG"
    else:
        out["alarm_relay_mode_text"] = "H--L"
    return out


# ---- NapiModbus (Modbus RTU FC 0x03) ----
def modbus_crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


def build_modbus_read_holding(addr, start_reg, count):
    pdu = struct.pack(">BBHH", int(addr) & 0xFF, 0x03, start_reg, count)
    crc = modbus_crc16(pdu)
    return pdu + struct.pack("<H", crc)


def verify_modbus_response(frame, addr, expected_byte_count):
    expected_len = 5 + expected_byte_count
    if len(frame) != expected_len:
        raise ValueError("Modbus 帧长度错误")
    if frame[0] != (int(addr) & 0xFF) or frame[1] != 0x03 or frame[2] != expected_byte_count:
        raise ValueError("Modbus 帧头不匹配")
    crc_calc = modbus_crc16(frame[:-2])
    crc_wire = struct.unpack_from("<H", frame, len(frame) - 2)[0]
    if crc_calc != crc_wire:
        raise ValueError(
            "Modbus CRC 错误：期望 0x%04X，实际 0x%04X" % (crc_calc, crc_wire)
        )
    return bytes(frame[3:-2])


def parse_modbus_basic(payload, addr=1):
    """解析 NapiModbus RequestPM98xx常规数据 (StartReg=0x0100, Count=52, 104B)。"""
    if len(payload) != 104:
        raise ValueError("Modbus 常规数据长度必须为 104 字节，实际 %d" % len(payload))
    vals = [_unpack_be_f32(payload, i * 4) for i in range(26)]
    integration_time = vals[19]
    total_wh = vals[20]
    avg_power = None
    if integration_time not in (None, 0.0) and total_wh is not None:
        avg_power = sanitize_float(total_wh / integration_time * 3600.0)
    return {
        "protocol": "modbus",
        "addr": addr,
        "voltage": vals[0],
        "current": vals[1],
        "power": vals[2],
        "active_power": vals[2],
        "reactive_power": vals[3],
        "apparent_power": vals[4],
        "power_factor": vals[5],
        "phase_angle": vals[6],
        "frequency": vals[7],
        "voltage_freq": vals[7],
        "current_freq": vals[8],
        "v_peak_pos": vals[9],
        "v_peak_neg": vals[10],
        "i_peak_pos": vals[11],
        "i_peak_neg": vals[12],
        "p_peak_pos": vals[13],
        "p_peak_neg": vals[14],
        "v_crest_factor": vals[15],
        "i_crest_factor": vals[16],
        "v_thd": vals[17],
        "i_thd": vals[18],
        "integration_time": integration_time,
        "total_wh": total_wh,
        "pos_wh": vals[21],
        "neg_wh": vals[22],
        "total_ah": vals[23],
        "pos_ah": vals[24],
        "neg_ah": vals[25],
        "average_power": avg_power,
    }


def parse_modbus_config(blk1, blk2, blk3, addr=1):
    """解析 NapiModbus RequestPM98xx参数数据（三块：0x40/54, 0x7E/62, 0xBC/22）。"""
    if len(blk1) != 108 or len(blk2) != 124 or len(blk3) != 44:
        raise ValueError(
            "Modbus 参数数据长度错误：%d / %d / %d"
            % (len(blk1), len(blk2), len(blk3))
        )
    rate_idx = _unpack_be_u32(blk1, 24)
    relay_mode = _unpack_be_u32(blk3, 32)
    return {
        "protocol": "modbus",
        "addr": addr,
        "ratio_enable": _unpack_be_u32(blk1, 0),
        "voltage_ratio": _unpack_be_f32(blk1, 4),
        "current_ratio": _unpack_be_f32(blk1, 8),
        "power_ratio": _unpack_be_f32(blk1, 12),
        "ext_sensor_ratio": _unpack_be_f32(blk1, 16),
        "sync_source": _unpack_be_u32(blk1, 20),
        "display_update_rate": rate_idx,
        "display_update_rate_text": UPDATE_RATE_MAP.get(rate_idx, "索引 %d" % rate_idx),
        "avg_enable": _unpack_be_u32(blk1, 28),
        "avg_algo": _unpack_be_u32(blk1, 32),
        "avg_count": _unpack_be_u32(blk1, 36),
        "math_item": _unpack_be_u32(blk1, 40),
        "crest_factor_setting": _unpack_be_u32(blk1, 44),
        "integration_state": _unpack_be_u32(blk1, 48),
        "integration_timer": _unpack_be_u32(blk1, 52),
        "log_enable": _unpack_be_u32(blk1, 56),
        "log_interval": _unpack_be_u32(blk1, 60),
        "log_mode": _unpack_be_u32(blk1, 64),
        "harmonic_display": _unpack_be_u32(blk1, 68),
        "harmonic_pll_source": _unpack_be_u32(blk1, 72),
        "harmonic_standard": _unpack_be_u32(blk1, 76),
        "v_range_ctrl": _unpack_be_u32(blk1, 80),
        "i_range_ctrl": _unpack_be_u32(blk1, 84),
        "measure_mode": _unpack_be_u32(blk1, 88),
        "key_lock": _unpack_be_u32(blk1, 92),
        "hold_data": _unpack_be_u32(blk1, 96),
        "max_hold": _unpack_be_u32(blk1, 100),
        "filter_enable": _unpack_be_u32(blk1, 104),
        "alarm_master_enable": _unpack_be_u32(blk2, 0),
        "v_alarm_enable": _unpack_be_u32(blk2, 4),
        "v_alarm_upper": _unpack_be_f32(blk2, 8),
        "v_alarm_lower": _unpack_be_f32(blk2, 12),
        "i_alarm_enable": _unpack_be_u32(blk2, 16),
        "i_alarm_upper": _unpack_be_f32(blk2, 20),
        "i_alarm_lower": _unpack_be_f32(blk2, 24),
        "p_alarm_enable": _unpack_be_u32(blk2, 28),
        "p_alarm_upper": _unpack_be_f32(blk2, 32),
        "p_alarm_lower": _unpack_be_f32(blk2, 36),
        "s_alarm_enable": _unpack_be_u32(blk2, 40),
        "s_alarm_upper": _unpack_be_f32(blk2, 44),
        "s_alarm_lower": _unpack_be_f32(blk2, 48),
        "q_alarm_enable": _unpack_be_u32(blk2, 52),
        "q_alarm_upper": _unpack_be_f32(blk2, 56),
        "q_alarm_lower": _unpack_be_f32(blk2, 60),
        "pf_alarm_enable": _unpack_be_u32(blk2, 64),
        "pf_alarm_upper": _unpack_be_f32(blk2, 68),
        "pf_alarm_lower": _unpack_be_f32(blk2, 72),
        "fv_alarm_enable": _unpack_be_u32(blk2, 76),
        "fv_alarm_upper": _unpack_be_f32(blk2, 80),
        "fv_alarm_lower": _unpack_be_f32(blk2, 84),
        "fi_alarm_enable": _unpack_be_u32(blk2, 88),
        "fi_alarm_upper": _unpack_be_f32(blk2, 92),
        "fi_alarm_lower": _unpack_be_f32(blk2, 96),
        "vp_alarm_enable": _unpack_be_u32(blk2, 100),
        "vp_alarm_upper": _unpack_be_f32(blk2, 104),
        "vp_alarm_lower": _unpack_be_f32(blk2, 108),
        "ip_alarm_enable": _unpack_be_u32(blk2, 112),
        "ip_alarm_upper": _unpack_be_f32(blk2, 116),
        "ip_alarm_lower": _unpack_be_f32(blk2, 120),
        "v_thd_alarm_enable": _unpack_be_u32(blk3, 0),
        "v_thd_alarm_upper": _unpack_be_f32(blk3, 4),
        "v_thd_alarm_lower": _unpack_be_f32(blk3, 8),
        "i_thd_alarm_enable": _unpack_be_u32(blk3, 12),
        "i_thd_alarm_upper": _unpack_be_f32(blk3, 16),
        "i_thd_alarm_lower": _unpack_be_f32(blk3, 20),
        "alarm_delay_count": _unpack_be_u32(blk3, 24),
        "zero_alarm_allow": _unpack_be_u32(blk3, 28),
        "alarm_relay_mode": relay_mode,
        "alarm_relay_mode_text": "GONG" if relay_mode == 1 else "H--L",
        "alarm_flash_allow": _unpack_be_u32(blk3, 36),
        "alarm_beep_length": _unpack_be_u32(blk3, 40),
    }


# --------------------------------------------------------------------------
# PM9200 驱动
# --------------------------------------------------------------------------
class PM9200(object):
    """纳普 PM9200 数字功率计串口驱动（支持 NAPUI 与兼容 Modbus RTU）。"""

    def __init__(
        self,
        port,
        baud=DEFAULT_BAUDRATE,
        addr=DEFAULT_ADDR,
        protocol="auto",
    ):
        self.port = port
        self.baud = int(baud)
        addr_int = int(addr)
        if not (1 <= addr_int <= 255):
            raise ValueError("设备地址必须在 1..255 之间（实际：%s）" % addr)
        self.addr = addr_int
        self.requested_protocol = (protocol or "auto").lower()
        if self.requested_protocol not in ("auto", "napui", "modbus"):
            raise ValueError("不支持的协议：%s" % protocol)
        self.protocol = None
        self.serial = Win32Serial(port, self.baud)
        self.last_error = ""
        self.last_rx_bytes = 0

    def __enter__(self):
        return self

    def __exit__(self, _exc_type, _exc, _tb):
        self.close()

    def open(self):
        if not self.serial.open():
            self.last_error = self.serial.error
            return False
        self.protocol = None
        self.last_error = ""

        if self.requested_protocol in ("auto", "napui"):
            basic = self._read_napi_basic(timeout=0.55)
            if basic is not None:
                self.protocol = "napui"
                return True

        if self.requested_protocol in ("auto", "modbus"):
            mb_basic = self._read_modbus_basic(timeout=0.55)
            if mb_basic is not None:
                self.protocol = "modbus"
                return True

        if not self.last_error:
            self.last_error = (
                "%s 无有效回包（收到 %d 字节；请确认 PM9200 系统设置->通讯方式已切换为 USB 且波特率=%d 地址=%d）"
                % (self.port, self.last_rx_bytes, self.baud, self.addr)
            )
        self.serial.close()
        return False

    def close(self):
        self.serial.close()

    @staticmethod
    def _scan_napi_buf(buf, header, expected_lens):
        min_len = expected_lens[0]
        max_len = expected_lens[-1]
        first_idx = buf.find(header)
        if first_idx < 0:
            # 保留末尾最多 2 字节以防帧头跨 chunk 边界
            if len(buf) > 2:
                del buf[:-2]
            return None
        if first_idx > 0:
            del buf[:first_idx]

        while True:
            pos = 0
            while True:
                idx = buf.find(header, pos)
                if idx < 0:
                    break
                avail = len(buf) - idx
                if avail < min_len:
                    break
                for cand_len in expected_lens:
                    if avail >= cand_len:
                        candidate = bytes(buf[idx : idx + cand_len])
                        if candidate[-1] == napi_checksum(candidate[:-1]):
                            return candidate
                pos = idx + 1
            if len(buf) >= max_len:
                del buf[0]
                nxt = buf.find(header)
                if nxt < 0:
                    if len(buf) > 2:
                        del buf[:-2]
                    return None
                if nxt > 0:
                    del buf[:nxt]
                continue
            return None

    def _transact_napi(self, cmd, expected_lens, timeout):
        if isinstance(expected_lens, int):
            expected_lens = (expected_lens,)
        expected_lens = tuple(sorted(expected_lens))
        max_len = expected_lens[-1]
        req = build_napi_request(self.addr, cmd)
        self.serial.purge()
        written = self.serial.write(req)
        if written != len(req):
            self.last_error = self.serial.error or "串口发送失败"
            return None
        header = bytes((NAPI_RSP_FLAG, self.addr, cmd))
        buf = bytearray()
        total_rx = 0
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.serial.read(max(64, max_len))
            if chunk is None:
                self.last_error = self.serial.error
                return None
            if chunk:
                total_rx += len(chunk)
                buf.extend(chunk)
                matched = self._scan_napi_buf(buf, header, expected_lens)
                if matched is not None:
                    self.last_rx_bytes = total_rx
                    return matched
            else:
                time.sleep(0.015)
        self.last_rx_bytes = total_rx
        self.last_error = (
            "NAPUI 命令 0x%02X 超时（%.2fs，收到 %d 字节）"
            % (cmd, timeout, total_rx)
        )
        return None

    def _transact_modbus(self, start_reg, count, timeout):
        req = build_modbus_read_holding(self.addr, start_reg, count)
        expected_bc = count * 2
        expected_len = 5 + expected_bc
        self.serial.purge()
        written = self.serial.write(req)
        if written != len(req):
            self.last_error = self.serial.error or "串口发送失败"
            return None
        header = bytes((self.addr, 0x03, expected_bc))
        err_header = bytes((self.addr, 0x83))
        buf = bytearray()
        total_rx = 0
        deadline = time.time() + timeout
        while time.time() < deadline:
            chunk = self.serial.read(max(64, expected_len))
            if chunk is None:
                self.last_error = self.serial.error
                return None
            if chunk:
                total_rx += len(chunk)
                buf.extend(chunk)
                err_idx = buf.find(err_header)
                if err_idx >= 0 and len(buf) - err_idx >= 5:
                    exc = bytes(buf[err_idx : err_idx + 5])
                    if modbus_crc16(exc[:-2]) == struct.unpack_from("<H", exc, 3)[0]:
                        self.last_rx_bytes = total_rx
                        self.last_error = "Modbus 异常响应码：0x%02X" % exc[2]
                        return None
                while len(buf) >= 3:
                    idx = buf.find(header)
                    if idx < 0:
                        if len(buf) > 2:
                            del buf[:-2]
                        break
                    if idx > 0:
                        del buf[:idx]
                    if len(buf) < expected_len:
                        break
                    candidate = bytes(buf[:expected_len])
                    try:
                        payload = verify_modbus_response(
                            candidate, self.addr, expected_bc
                        )
                        self.last_rx_bytes = total_rx
                        return payload
                    except ValueError:
                        del buf[0]
            else:
                time.sleep(0.015)
        self.last_rx_bytes = total_rx
        self.last_error = (
            "Modbus 寄存器 0x%04X 超时（%.2fs，收到 %d 字节）"
            % (start_reg, timeout, total_rx)
        )
        return None

    def _read_napi_basic(self, timeout=0.6):
        frame = self._transact_napi(CMD_GET_BASIC, LEN_BASIC, timeout)
        if frame is None:
            return None
        try:
            return parse_napi_basic(frame, addr=self.addr)
        except ValueError as exc:
            self.last_error = str(exc)
            return None

    def _read_modbus_basic(self, timeout=0.8):
        payload = self._transact_modbus(0x0100, 52, timeout)
        if payload is None:
            return None
        try:
            return parse_modbus_basic(payload, addr=self.addr)
        except ValueError as exc:
            self.last_error = str(exc)
            return None

    def read_basic(self, timeout=0.6):
        """读取基本测量值：voltage (V), current (A), power (W), frequency (Hz), power_factor。"""
        proto = self.protocol or self.requested_protocol
        if proto == "modbus":
            data = self._read_modbus_basic(timeout=timeout)
            if data is None:
                return None
            return {
                "protocol": "modbus",
                "addr": data["addr"],
                "voltage": data["voltage"],
                "current": data["current"],
                "power": data["power"],
                "frequency": data["frequency"],
                "power_factor": data["power_factor"],
            }
        return self._read_napi_basic(timeout=timeout)

    def read_all_data(self, timeout=0.8):
        """读取全部测量数据（NAPUI 0x11 或 Modbus 0x0100 52 寄存器）。"""
        proto = self.protocol or self.requested_protocol
        if proto == "modbus":
            return self._read_modbus_basic(timeout=timeout)
        frame = self._transact_napi(CMD_GET_ALL, LEN_ALL, timeout)
        if frame is None:
            return None
        try:
            return parse_napi_all_data(frame, addr=self.addr)
        except ValueError as exc:
            self.last_error = str(exc)
            return None

    def read_config(self, timeout=1.0):
        """读取设备配置（NAPUI 0x39 或 Modbus 0x40/0x7E/0xBC）。"""
        proto = self.protocol or self.requested_protocol
        if proto == "modbus":
            blk1 = self._transact_modbus(64, 54, timeout)
            if blk1 is None:
                return None
            blk2 = self._transact_modbus(126, 62, timeout)
            if blk2 is None:
                return None
            blk3 = self._transact_modbus(188, 22, timeout)
            if blk3 is None:
                return None
            try:
                return parse_modbus_config(blk1, blk2, blk3, addr=self.addr)
            except ValueError as exc:
                self.last_error = str(exc)
                return None
        frame = self._transact_napi(
            CMD_GET_CONFIG, (LEN_CONFIG_PM9200, LEN_CONFIG), timeout
        )
        if frame is None:
            return None
        try:
            return parse_napi_config(frame, addr=self.addr)
        except ValueError as exc:
            self.last_error = str(exc)
            return None


def find_power_meter(
    preferred=None,
    baud=DEFAULT_BAUDRATE,
    addr=DEFAULT_ADDR,
    protocol="auto",
    allow_scan=True,
):
    """
    返回 (port, PM9200)；先试 preferred，仅在 allow_scan=True 时遍历其余串口。
    显式传入 --port 时请设 allow_scan=False，防止误探测其他仪器端口。
    """
    candidates = []
    if preferred:
        candidates.append(preferred)
    if allow_scan:
        for port in list_ports():
            if port not in candidates:
                candidates.append(port)

    for port in candidates:
        device = PM9200(port, baud=baud, addr=addr, protocol=protocol)
        if device.open():
            return port, device
        device.close()
    return None, None


# --------------------------------------------------------------------------
# 数值格式化辅助
# --------------------------------------------------------------------------
def format_scaled_current(val):
    if val is None:
        return "--- mA"
    if abs(val) < 0.5:
        return "%.2f mA" % (val * 1000.0)
    return "%.4f A" % val


def format_scaled_power(val):
    if val is None:
        return "--- W"
    if abs(val) < 0.5:
        return "%.2f mW" % (val * 1000.0)
    if abs(val) >= 1000.0:
        return "%.3f kW" % (val / 1000.0)
    return "%.3f W" % val


def format_num(val, fmt="%.3f", unit="", fallback="---"):
    if val is None:
        return fallback
    text = fmt % val
    return ("%s %s" % (text, unit)).strip()


# --------------------------------------------------------------------------
# 窗口定位
# --------------------------------------------------------------------------
class RECT(ctypes.Structure):
    _fields_ = [
        ("left", wintypes.LONG),
        ("top", wintypes.LONG),
        ("right", wintypes.LONG),
        ("bottom", wintypes.LONG),
    ]


user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SystemParametersInfoW.argtypes = [
    wintypes.UINT, wintypes.UINT, ctypes.c_void_p, wintypes.UINT
]
SPI_GETWORKAREA = 0x0030


def work_area():
    area = RECT()
    if user32.SystemParametersInfoW(SPI_GETWORKAREA, 0, ctypes.byref(area), 0):
        return area.left, area.top, area.right, area.bottom
    return 0, 0, 1920, 1080


# --------------------------------------------------------------------------
# 界面（深色主题，对齐 KA6003P_Control.py）
# --------------------------------------------------------------------------
def apply_theme(root):
    from tkinter import ttk

    style = ttk.Style(root)
    try:
        style.theme_use("clam")
    except Exception:
        pass
    style.configure(
        ".",
        background=BG,
        foreground=TEXT,
        fieldbackground=CARD,
        bordercolor=EDGE,
        lightcolor=CARD,
        darkcolor=CARD,
        troughcolor=CARD,
        focuscolor=ACCENT,
    )
    style.configure(
        "TCombobox",
        background=CARD,
        foreground=TEXT,
        arrowcolor=TEXT,
        padding=4,
    )
    style.map(
        "TCombobox",
        fieldbackground=[("readonly", CARD), ("disabled", BG)],
        foreground=[("readonly", TEXT), ("disabled", DIM)],
    )
    root.option_add("*TCombobox*Listbox.background", CARD)
    root.option_add("*TCombobox*Listbox.foreground", TEXT)
    root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
    root.option_add("*TCombobox*Listbox.selectForeground", BG)
    root.option_add("*TCombobox*Listbox.font", (FONT, 10))


def flat_button(parent, text, command=None, width=None, accent=False, danger=False):
    import tkinter as tk

    if accent:
        bg, fg, hover = ACCENT, BG, "#7dd3fc"
    elif danger:
        bg, fg, hover = ERR, "#ffffff", "#ef4444"
    else:
        bg, fg, hover = BTN, TEXT, BTN_HOVER
    button = tk.Button(
        parent,
        text=text,
        command=command,
        bg=bg,
        fg=fg,
        activebackground=hover,
        activeforeground=fg,
        relief="flat",
        bd=0,
        highlightthickness=0,
        padx=12,
        pady=5,
        cursor="hand2",
        font=(FONT, 9),
        disabledforeground=DIM,
    )
    if width:
        button.configure(width=width)
    return button


class MeterApp(object):
    POLL_MS = 500

    def __init__(
        self,
        root,
        port_hint=None,
        baud=DEFAULT_BAUDRATE,
        addr=DEFAULT_ADDR,
        protocol="auto",
    ):
        import tkinter as tk

        self.root = root
        self.device = None
        self.port_hint = port_hint
        self.init_baud = int(baud)
        self.init_addr = int(addr)
        self.init_protocol = protocol or "auto"
        self._poll_failures = 0

        root.title("PM9200 数字功率计控制面板")
        root.configure(bg=BG)
        root.geometry("920x680")
        root.minsize(860, 620)
        apply_theme(root)

        self._build_header()
        self._build_readout()
        self._build_config_card()
        self._build_log()

        self.log(
            "面板就绪：纳普 PM9200（默认 9600 8N1 · 地址 1 · 需前面板通讯方式=USB）"
        )
        self.refresh_ports()
        root.after(10, self.center)
        root.after(self.POLL_MS, self.poll)
        root.after(600, self.auto_connect)
        root.protocol("WM_DELETE_WINDOW", self.on_close)

    def center(self):
        try:
            self.root.update_idletasks()
            left, top, right, bottom = work_area()
            width = self.root.winfo_width()
            height = self.root.winfo_height()
            x = left + max((right - left - width) // 2, 0)
            y = top + max((bottom - top - height) // 2, 0)
            self.root.geometry("+%d+%d" % (x, y))
        except Exception:
            pass

    def _build_header(self):
        import tkinter as tk
        from tkinter import ttk

        bar = tk.Frame(self.root, bg=BG)
        bar.pack(fill="x", padx=16, pady=(14, 4))

        tk.Label(bar, text="PM9200", bg=BG, fg=TEXT, font=(FONT, 13, "bold")).pack(
            side="left"
        )
        tk.Label(
            bar, text="数字功率计 · 测量与配置只读面板", bg=BG, fg=DIM, font=(FONT, 8)
        ).pack(side="left", padx=(8, 14))

        self.dot = tk.Label(bar, text="●", bg=BG, fg=DIM, font=(FONT, 10))
        self.dot.pack(side="left")
        self.status_var = tk.StringVar(value="未连接")
        tk.Label(
            bar, textvariable=self.status_var, bg=BG, fg=MUTED, font=(FONT, 9)
        ).pack(side="left", padx=(2, 10))

        tk.Label(bar, text="端口", bg=BG, fg=MUTED, font=(FONT, 9)).pack(side="left")
        self.port_var = tk.StringVar(value="")
        self.port_box = ttk.Combobox(
            bar, textvariable=self.port_var, width=8, font=(FONT, 9), state="readonly"
        )
        self.port_box.pack(side="left", padx=(4, 4))

        tk.Label(bar, text="波特率", bg=BG, fg=MUTED, font=(FONT, 9)).pack(
            side="left", padx=(4, 0)
        )
        self.baud_var = tk.StringVar(value=str(self.init_baud))
        self.baud_box = ttk.Combobox(
            bar,
            textvariable=self.baud_var,
            values=[str(b) for b in SUPPORTED_BAUDS],
            width=7,
            font=(FONT, 9),
            state="readonly",
        )
        self.baud_box.pack(side="left", padx=(4, 4))

        tk.Label(bar, text="地址", bg=BG, fg=MUTED, font=(FONT, 9)).pack(
            side="left", padx=(4, 0)
        )
        self.addr_var = tk.StringVar(value=str(self.init_addr))
        self.addr_entry = tk.Entry(
            bar,
            textvariable=self.addr_var,
            width=4,
            bg=CARD,
            fg=TEXT,
            insertbackground=TEXT,
            relief="flat",
            highlightthickness=1,
            highlightbackground=EDGE,
            highlightcolor=ACCENT,
            font=(MONO, 9),
        )
        self.addr_entry.pack(side="left", ipady=3, padx=(4, 6))

        self.refresh_btn = flat_button(bar, "刷新", self.refresh_ports)
        self.refresh_btn.pack(side="left")
        self.connect_btn = flat_button(
            bar, "连接", self.toggle_connect, width=6, accent=True
        )
        self.connect_btn.pack(side="left", padx=(8, 0))

        self.proto_var = tk.StringVar(value="协议：未识别（支持 NAPUI / NapiModbus）")
        tk.Label(
            self.root, textvariable=self.proto_var, bg=BG, fg=DIM, font=(MONO, 8), anchor="w"
        ).pack(fill="x", padx=18)

    def _build_readout(self):
        import tkinter as tk

        card = tk.Frame(
            self.root, bg=CARD, highlightbackground=EDGE, highlightthickness=1
        )
        card.pack(fill="x", padx=16, pady=(6, 8))

        top = tk.Frame(card, bg=CARD)
        top.pack(fill="x", padx=18, pady=(12, 8))

        # 左列：主电气参数 U / I / P
        left = tk.Frame(top, bg=CARD)
        left.pack(side="left", fill="both", expand=True)
        tk.Label(left, text="实时测量（回读）", bg=CARD, fg=MUTED, font=(FONT, 8)).pack(
            anchor="w"
        )
        self.v_var = tk.StringVar(value="--- V")
        tk.Label(
            left,
            textvariable=self.v_var,
            bg=CARD,
            fg=ACCENT,
            font=("Segoe UI Semibold", 32),
            anchor="w",
        ).pack(anchor="w")

        row_ip = tk.Frame(left, bg=CARD)
        row_ip.pack(anchor="w", pady=(2, 0))
        self.i_var = tk.StringVar(value="--- mA")
        tk.Label(
            row_ip,
            textvariable=self.i_var,
            bg=CARD,
            fg=AMBER,
            font=("Segoe UI Semibold", 18),
            width=13,
            anchor="w",
        ).pack(side="left")
        self.p_var = tk.StringVar(value="--- W")
        tk.Label(
            row_ip,
            textvariable=self.p_var,
            bg=CARD,
            fg=OK,
            font=("Segoe UI Semibold", 18),
            anchor="w",
        ).pack(side="left", padx=(12, 0))

        # 右列：频率与功率因数
        right = tk.Frame(top, bg=CARD)
        right.pack(side="left", fill="y", padx=(16, 4))
        tk.Label(right, text="频率 / 功率因数", bg=CARD, fg=MUTED, font=(FONT, 8)).pack(
            anchor="w"
        )
        self.freq_var = tk.StringVar(value="频率：--- Hz")
        tk.Label(
            right,
            textvariable=self.freq_var,
            bg=CARD,
            fg=TEXT,
            font=(MONO, 13),
            anchor="w",
        ).pack(anchor="w", pady=(8, 4))
        self.pf_var = tk.StringVar(value="PF  ：---")
        tk.Label(
            right,
            textvariable=self.pf_var,
            bg=CARD,
            fg=TEXT,
            font=(MONO, 13),
            anchor="w",
        ).pack(anchor="w", pady=(2, 0))
        self.extra_var = tk.StringVar(value="")
        tk.Label(
            right,
            textvariable=self.extra_var,
            bg=CARD,
            fg=MUTED,
            font=(MONO, 8),
            anchor="w",
        ).pack(anchor="w", pady=(6, 0))

        # 次行：THD 与仪表面板上下限
        sep = tk.Frame(card, bg=EDGE, height=1)
        sep.pack(fill="x", padx=18)

        sub = tk.Frame(card, bg=CARD)
        sub.pack(fill="x", padx=18, pady=(8, 10))
        self.thd_var = tk.StringVar(value="U_THD: --- %   |   I_THD: --- %")
        tk.Label(
            sub, textvariable=self.thd_var, bg=CARD, fg=MUTED, font=(MONO, 9), anchor="w"
        ).pack(side="left")
        self.limits_var = tk.StringVar(value="测量限值：---")
        tk.Label(
            sub, textvariable=self.limits_var, bg=CARD, fg=DIM, font=(MONO, 8), anchor="e"
        ).pack(side="right")

    def _build_config_card(self):
        import tkinter as tk

        card = tk.Frame(
            self.root, bg=CARD, highlightbackground=EDGE, highlightthickness=1
        )
        card.pack(fill="x", padx=16, pady=(0, 8))

        head = tk.Frame(card, bg=CARD)
        head.pack(fill="x", padx=16, pady=(10, 6))
        tk.Label(
            head, text="仪器配置（0x39 / 参数只读）", bg=CARD, fg=MUTED, font=(FONT, 9)
        ).pack(side="left")
        self.read_cfg_btn = flat_button(
            head, "读取配置", self.refresh_config, accent=True
        )
        self.read_cfg_btn.pack(side="right")

        grid = tk.Frame(card, bg=CARD)
        grid.pack(fill="x", padx=16, pady=(0, 12))

        self.cfg_vars = {
            "ratio": tk.StringVar(value="倍率：U=---  I=---"),
            "rate": tk.StringVar(value="更新速率：---  |  报警总开关：---"),
            "alarm_misc": tk.StringVar(value="继电器：---  |  零点报警：---  |  延迟/蜂鸣：---"),
            "v_alarm": tk.StringVar(value="U 报警：---"),
            "i_alarm": tk.StringVar(value="I 报警：---"),
            "p_alarm": tk.StringVar(value="P 报警：---"),
            "pf_alarm": tk.StringVar(value="PF 报警：---"),
        }
        tk.Label(
            grid, textvariable=self.cfg_vars["ratio"], bg=CARD, fg=TEXT, font=(MONO, 9), anchor="w"
        ).grid(row=0, column=0, sticky="w", padx=(0, 18), pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["rate"], bg=CARD, fg=TEXT, font=(MONO, 9), anchor="w"
        ).grid(row=0, column=1, sticky="w", pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["alarm_misc"], bg=CARD, fg=MUTED, font=(MONO, 9), anchor="w"
        ).grid(row=1, column=0, columnspan=2, sticky="w", pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["v_alarm"], bg=CARD, fg=MUTED, font=(MONO, 8), anchor="w"
        ).grid(row=2, column=0, sticky="w", padx=(0, 18), pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["i_alarm"], bg=CARD, fg=MUTED, font=(MONO, 8), anchor="w"
        ).grid(row=2, column=1, sticky="w", pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["p_alarm"], bg=CARD, fg=MUTED, font=(MONO, 8), anchor="w"
        ).grid(row=3, column=0, sticky="w", padx=(0, 18), pady=2)
        tk.Label(
            grid, textvariable=self.cfg_vars["pf_alarm"], bg=CARD, fg=MUTED, font=(MONO, 8), anchor="w"
        ).grid(row=3, column=1, sticky="w", pady=2)

    def _build_log(self):
        import tkinter as tk
        from tkinter import ttk

        frame = tk.Frame(self.root, bg=BG)
        frame.pack(fill="both", expand=True, padx=16, pady=(0, 14))
        tk.Label(frame, text="日志", bg=BG, fg=MUTED, font=(FONT, 8)).pack(anchor="w")
        box = tk.Frame(frame, bg=CARD, highlightbackground=EDGE, highlightthickness=1)
        box.pack(fill="both", expand=True, pady=(2, 0))
        self.log_text = tk.Text(
            box,
            bg=CARD,
            fg=TEXT,
            bd=0,
            highlightthickness=0,
            wrap="none",
            insertbackground=TEXT,
            font=(MONO, 9),
            height=8,
        )
        scroll = ttk.Scrollbar(box, orient="vertical", command=self.log_text.yview)
        self.log_text.configure(yscrollcommand=scroll.set)
        self.log_text.pack(side="left", fill="both", expand=True, padx=(8, 0), pady=8)
        scroll.pack(side="right", fill="y")
        self.log_text.configure(state="disabled")

    def log(self, message):
        line = "[%s] %s" % (time.strftime("%H:%M:%S"), message)
        self.log_text.configure(state="normal")
        self.log_text.insert("end", line + "\n")
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def refresh_ports(self):
        ports = list_ports()
        self.port_box["values"] = ports
        if self.port_hint:
            self.port_var.set(self.port_hint)
        elif ports and not self.port_var.get():
            self.port_var.set(ports[0])
        self.log("可用串口：%s" % (", ".join(ports) if ports else "无"))

    def _parsed_addr(self):
        try:
            val = int(self.addr_var.get().strip())
            if 1 <= val <= 255:
                return val
        except ValueError:
            pass
        self.addr_var.set("1")
        return 1

    def _connect_port(self, preferred, allow_scan):
        baud = int(self.baud_var.get() or self.init_baud)
        addr = self._parsed_addr()
        if allow_scan:
            self.log("正在探测 PM9200（%d 8N1，地址 %d）…" % (baud, addr))
        else:
            self.log("正在连接 %s（%d 8N1，地址 %d）…" % (preferred, baud, addr))

        port, device = find_power_meter(
            preferred=preferred,
            baud=baud,
            addr=addr,
            protocol=self.init_protocol,
            allow_scan=allow_scan,
        )
        if device is None:
            self.log(
                "未连接 PM9200：请检查系统->系统设置->通讯方式是否为 USB，并确认串口与波特率"
            )
            self.status_var.set("未找到设备")
            self.dot.configure(fg=ERR)
            return

        self.device = device
        self._poll_failures = 0
        self.port_var.set(port)
        proto_name = (device.protocol or "napui").upper()
        self.proto_var.set(
            "协议：%s · %d 8N1 · 地址 %d · 只读监控" % (proto_name, baud, addr)
        )
        self.status_var.set("已连接 %s (%s)" % (port, proto_name))
        self.dot.configure(fg=OK)
        self.connect_btn.configure(
            text="断开", bg=ERR, fg="#ffffff", activebackground="#ef4444"
        )
        self.port_box.configure(state="disabled")
        self.baud_box.configure(state="disabled")
        self.addr_entry.configure(state="disabled")
        self.log("已连接 %s（协议 %s，%d 8N1，地址 %d）" % (port, proto_name, baud, addr))
        self.refresh_config()

    def auto_connect(self):
        if self.device is not None:
            return
        if self.port_hint:
            self._connect_port(self.port_hint, allow_scan=False)
        else:
            self._connect_port(None, allow_scan=True)

    def toggle_connect(self):
        if self.device is not None:
            self.disconnect()
        else:
            selected = self.port_var.get().strip() or self.port_hint
            self._connect_port(selected, allow_scan=(selected is None))

    def disconnect(self):
        if self.device is not None:
            self.device.close()
            self.device = None
        self.port_box.configure(state="readonly")
        self.baud_box.configure(state="readonly")
        self.addr_entry.configure(state="normal")
        self.connect_btn.configure(
            text="连接", bg=ACCENT, fg=BG, activebackground="#7dd3fc"
        )
        self.status_var.set("未连接")
        self.dot.configure(fg=DIM)
        self.v_var.set("--- V")
        self.i_var.set("--- mA")
        self.p_var.set("--- W")
        self.freq_var.set("频率：--- Hz")
        self.pf_var.set("PF  ：---")
        self.extra_var.set("")
        self.thd_var.set("U_THD: --- %   |   I_THD: --- %")
        self.limits_var.set("测量限值：---")
        self.log("已断开")

    def _fmt_alarm_line(self, label, enable_val, low_val, high_val, unit=""):
        en = "开" if (enable_val is not None and round(enable_val) != 0) else "关"
        lo = format_num(low_val, "%.3f", unit)
        hi = format_num(high_val, "%.3f", unit)
        return "%s 报警：%s  [%s ~ %s]" % (label, en, lo, hi)

    def refresh_config(self):
        if self.device is None:
            self.log("未连接，无法读取配置")
            return
        cfg = self.device.read_config(timeout=1.0)
        if cfg is None:
            self.log("读取配置失败：%s" % (self.device.last_error or "无响应"))
            return
        self.cfg_vars["ratio"].set(
            "倍率：U=%s  I=%s"
            % (
                format_num(cfg.get("voltage_ratio"), "%.4f"),
                format_num(cfg.get("current_ratio"), "%.4f"),
            )
        )
        master_on = (
            "开"
            if (cfg.get("alarm_master_enable") is not None and round(cfg["alarm_master_enable"]) != 0)
            else "关"
        )
        self.cfg_vars["rate"].set(
            "更新速率：%s  |  报警总开关：%s"
            % (cfg.get("display_update_rate_text", "---"), master_on)
        )
        zero_on = (
            "允许"
            if (cfg.get("zero_alarm_allow") is not None and round(cfg["zero_alarm_allow"]) != 0)
            else "禁止"
        )
        flash_on = (
            "开"
            if (cfg.get("alarm_flash_allow") is not None and round(cfg["alarm_flash_allow"]) != 0)
            else "关"
        )
        self.cfg_vars["alarm_misc"].set(
            "继电器：%s  |  零点报警：%s  |  闪烁：%s  |  延迟=%s  蜂鸣=%s"
            % (
                cfg.get("alarm_relay_mode_text", "---"),
                zero_on,
                flash_on,
                format_num(cfg.get("alarm_delay_count"), "%.0f"),
                format_num(cfg.get("alarm_beep_length"), "%.0f"),
            )
        )
        self.cfg_vars["v_alarm"].set(
            self._fmt_alarm_line(
                "U", cfg.get("v_alarm_enable"), cfg.get("v_alarm_lower"), cfg.get("v_alarm_upper"), "V"
            )
        )
        self.cfg_vars["i_alarm"].set(
            self._fmt_alarm_line(
                "I", cfg.get("i_alarm_enable"), cfg.get("i_alarm_lower"), cfg.get("i_alarm_upper"), "A"
            )
        )
        self.cfg_vars["p_alarm"].set(
            self._fmt_alarm_line(
                "P", cfg.get("p_alarm_enable"), cfg.get("p_alarm_lower"), cfg.get("p_alarm_upper"), "W"
            )
        )
        self.cfg_vars["pf_alarm"].set(
            self._fmt_alarm_line(
                "PF", cfg.get("pf_alarm_enable"), cfg.get("pf_alarm_lower"), cfg.get("pf_alarm_upper"), ""
            )
        )
        self.log("已读取配置（更新速率 %s，报警总开关=%s）" % (cfg.get("display_update_rate_text"), master_on))

    def _update_readout(self, data):
        self.v_var.set(format_num(data.get("voltage"), "%.3f", "V", "--- V"))
        self.i_var.set(format_scaled_current(data.get("current")))
        self.p_var.set(format_scaled_power(data.get("power")))
        self.freq_var.set("频率：%s" % format_num(data.get("frequency"), "%.3f", "Hz", "--- Hz"))
        self.pf_var.set("PF  ：%s" % format_num(data.get("power_factor"), "%.4f", "", "---"))

        if "apparent_power" in data:
            self.extra_var.set(
                "S=%s  Q=%s  φ=%s"
                % (
                    format_num(data.get("apparent_power"), "%.3f", "VA"),
                    format_num(data.get("reactive_power"), "%.3f", "Var"),
                    format_num(data.get("phase_angle"), "%.2f", "°"),
                )
            )
        else:
            self.extra_var.set("")

        self.thd_var.set(
            "U_THD: %s (%s)   |   I_THD: %s (%s)"
            % (
                format_num(data.get("v_thd"), "%.3f", "%", "--- %"),
                format_num(data.get("v_thd_abs"), "%.3f", "V", "--- V"),
                format_num(data.get("i_thd"), "%.3f", "%", "--- %"),
                format_num(data.get("i_thd_abs"), "%.4f", "A", "--- A"),
            )
        )
        if "i_upper_limit" in data:
            self.limits_var.set(
                "量程限值 I:[%s~%s]A  P:[%s~%s]W"
                % (
                    format_num(data.get("i_lower_limit"), "%.3f"),
                    format_num(data.get("i_upper_limit"), "%.3f"),
                    format_num(data.get("p_lower_limit"), "%.2f"),
                    format_num(data.get("p_upper_limit"), "%.2f"),
                )
            )

    def poll(self):
        if self.device is not None:
            try:
                data = self.device.read_all_data(timeout=0.45)
                if data is None:
                    data = self.device.read_basic(timeout=0.35)
                if data is not None:
                    self._poll_failures = 0
                    self._update_readout(data)
                else:
                    self._poll_failures += 1
                    if self._poll_failures == 5:
                        self.log("轮询连续超时：%s" % self.device.last_error)
            except Exception as exc:
                self.log("轮询异常：%s" % exc)
        self.root.after(self.POLL_MS, self.poll)

    def on_close(self):
        if self.device is not None:
            self.device.close()
            self.device = None
        self.root.destroy()


def run_gui(port_hint=None, baud=DEFAULT_BAUDRATE, addr=DEFAULT_ADDR, protocol="auto"):
    import tkinter as tk

    root = tk.Tk()
    MeterApp(root, port_hint=port_hint, baud=baud, addr=addr, protocol=protocol)
    root.mainloop()


# --------------------------------------------------------------------------
# 命令行
# --------------------------------------------------------------------------
def _print_human_data(data, title):
    print("== %s (%s) ==" % (title, data.get("protocol", "").upper()))
    print("  电压 U     : %s" % format_num(data.get("voltage"), "%.4f", "V"))
    print(
        "  电流 I     : %s (%s)"
        % (format_num(data.get("current"), "%.6f", "A"), format_scaled_current(data.get("current")))
    )
    print(
        "  有功功率 P : %s (%s)"
        % (format_num(data.get("power"), "%.4f", "W"), format_scaled_power(data.get("power")))
    )
    print("  频率 f     : %s" % format_num(data.get("frequency"), "%.4f", "Hz"))
    print("  功率因数 PF: %s" % format_num(data.get("power_factor"), "%.4f"))
    if "v_thd" in data:
        print(
            "  谐波 THD   : U=%s (%s), I=%s (%s)"
            % (
                format_num(data.get("v_thd"), "%.3f", "%"),
                format_num(data.get("v_thd_abs"), "%.3f", "V"),
                format_num(data.get("i_thd"), "%.3f", "%"),
                format_num(data.get("i_thd_abs"), "%.4f", "A"),
            )
        )


def _print_human_config(cfg):
    print("== 设备配置 (%s) ==" % cfg.get("protocol", "").upper())
    print(
        "  电压倍率=%s  电流倍率=%s  更新速率=%s"
        % (
            format_num(cfg.get("voltage_ratio"), "%.4f"),
            format_num(cfg.get("current_ratio"), "%.4f"),
            cfg.get("display_update_rate_text", "---"),
        )
    )
    print(
        "  报警总开关=%s  零点报警=%s  继电器=%s  闪烁=%s  延迟=%s  蜂鸣=%s"
        % (
            format_num(cfg.get("alarm_master_enable"), "%.0f"),
            format_num(cfg.get("zero_alarm_allow"), "%.0f"),
            cfg.get("alarm_relay_mode_text", "---"),
            format_num(cfg.get("alarm_flash_allow"), "%.0f"),
            format_num(cfg.get("alarm_delay_count"), "%.0f"),
            format_num(cfg.get("alarm_beep_length"), "%.0f"),
        )
    )
    print(
        "  报警门限   : U[%s~%s V] I[%s~%s A] P[%s~%s W] PF[%s~%s]"
        % (
            format_num(cfg.get("v_alarm_lower"), "%.3f"),
            format_num(cfg.get("v_alarm_upper"), "%.3f"),
            format_num(cfg.get("i_alarm_lower"), "%.3f"),
            format_num(cfg.get("i_alarm_upper"), "%.3f"),
            format_num(cfg.get("p_alarm_lower"), "%.3f"),
            format_num(cfg.get("p_alarm_upper"), "%.3f"),
            format_num(cfg.get("pf_alarm_lower"), "%.3f"),
            format_num(cfg.get("pf_alarm_upper"), "%.3f"),
        )
    )


def build_arg_parser():
    parser = argparse.ArgumentParser(
        description="纳普 PM9200 数字功率计控制工具（CLI 与 GUI，零第三方依赖）"
    )
    parser.add_argument("--port", help="指定串口（如 COM17）；指定时不会扫描其他串口")
    parser.add_argument(
        "--baud", type=int, default=DEFAULT_BAUDRATE, help="波特率（默认 9600）"
    )
    parser.add_argument(
        "--addr", type=int, default=DEFAULT_ADDR, help="从机地址 1..255（默认 1）"
    )
    parser.add_argument(
        "--protocol",
        choices=("auto", "napui", "modbus"),
        default="auto",
        help="协议类型（默认 auto：先试 NAPUI 再试 Modbus）",
    )
    parser.add_argument("--probe", action="store_true", help="探测连接并读取基本数据")
    parser.add_argument("--basic", action="store_true", help="读取基本数据（0x10）")
    parser.add_argument("--all", action="store_true", help="读取所有测量数据（0x11）")
    parser.add_argument("--config", action="store_true", help="读取设备配置（0x39）")
    parser.add_argument(
        "--watch",
        nargs="?",
        const=0.5,
        type=float,
        default=None,
        help="持续轮询输出（默认 0.5 秒间隔，Ctrl+C 退出）",
    )
    parser.add_argument(
        "--json", action="store_true", help="以严格 RFC 8259 JSON 输出（NaN/Inf 转为 null）"
    )
    return parser


def main(argv=None):
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if not (1 <= args.addr <= 255):
        err_msg = "设备地址必须在 1..255 之间（实际：%s）" % args.addr
        if args.json:
            print(
                json.dumps(
                    {"ok": False, "error": err_msg},
                    ensure_ascii=False,
                    allow_nan=False,
                )
            )
        else:
            print(err_msg, file=sys.stderr)
        return 1

    has_action = any(
        [args.probe, args.basic, args.all, args.config, args.watch is not None]
    )
    if has_action:
        allow_scan = args.port is None
        found_port, device = find_power_meter(
            preferred=args.port,
            baud=args.baud,
            addr=args.addr,
            protocol=args.protocol,
            allow_scan=allow_scan,
        )
        if device is None:
            ports_str = ", ".join(list_ports()) or "无"
            err_msg = (
                "未连接 PM9200（目标端口=%s，波特率=%d，地址=%d，协议=%s；系统可用串口：%s；"
                "若首次使用 USB，请在仪器触摸屏 系统->系统设置->通讯方式 切换为 USB）"
                % (args.port or "自动扫描", args.baud, args.addr, args.protocol, ports_str)
            )
            if args.json:
                print(
                    json.dumps(
                        {"ok": False, "error": err_msg},
                        ensure_ascii=False,
                        allow_nan=False,
                    )
                )
            else:
                print(err_msg, file=sys.stderr)
            return 1

        try:
            if args.watch is not None:
                interval = max(0.05, float(args.watch))
                try:
                    while True:
                        sample = (
                            device.read_all_data() if args.all else device.read_basic()
                        )
                        if sample is None:
                            if args.json:
                                print(
                                    json.dumps(
                                        {"ok": False, "port": found_port, "error": device.last_error},
                                        ensure_ascii=False,
                                        allow_nan=False,
                                    ),
                                    flush=True,
                                )
                            else:
                                print(
                                    "[%s] 读取失败：%s" % (time.strftime("%H:%M:%S"), device.last_error),
                                    flush=True,
                                )
                        else:
                            if args.json:
                                payload = {"ok": True, "port": found_port, "ts": time.time(), **sample}
                                print(
                                    json.dumps(payload, ensure_ascii=False, allow_nan=False),
                                    flush=True,
                                )
                            else:
                                print(
                                    "[%s] U=%s  I=%s  P=%s  f=%s  PF=%s"
                                    % (
                                        time.strftime("%H:%M:%S"),
                                        format_num(sample.get("voltage"), "%.3f", "V"),
                                        format_scaled_current(sample.get("current")),
                                        format_scaled_power(sample.get("power")),
                                        format_num(sample.get("frequency"), "%.3f", "Hz"),
                                        format_num(sample.get("power_factor"), "%.4f"),
                                    ),
                                    flush=True,
                                )
                        time.sleep(interval)
                except KeyboardInterrupt:
                    return 0

            result = {
                "ok": True,
                "port": found_port,
                "baud": args.baud,
                "addr": args.addr,
                "protocol": device.protocol,
            }
            if args.probe or args.basic:
                basic = device.read_basic()
                if basic is None:
                    result["ok"] = False
                    result["error"] = device.last_error
                else:
                    result["basic"] = basic
                    if not args.json:
                        _print_human_data(basic, "基本数据 %s" % found_port)
            if args.all:
                all_data = device.read_all_data()
                if all_data is None:
                    result["ok"] = False
                    result["error"] = device.last_error
                else:
                    result["all"] = all_data
                    if not args.json:
                        _print_human_data(all_data, "所有数据 %s" % found_port)
            if args.config:
                cfg = device.read_config()
                if cfg is None:
                    result["ok"] = False
                    result["error"] = device.last_error
                else:
                    result["config"] = cfg
                    if not args.json:
                        _print_human_config(cfg)

            if args.json:
                print(
                    json.dumps(
                        result, ensure_ascii=False, indent=2, allow_nan=False
                    )
                )
            elif not result["ok"]:
                print("错误：%s" % result.get("error", "读取失败"), file=sys.stderr)
            return 0 if result["ok"] else 1
        finally:
            device.close()

    try:
        run_gui(
            port_hint=args.port,
            baud=args.baud,
            addr=args.addr,
            protocol=args.protocol,
        )
    except Exception:
        detail = traceback.format_exc()
        try:
            with open(
                os.path.join(os.path.expanduser("~"), "PM9200_crash.log"),
                "a",
                encoding="utf-8",
            ) as handle:
                handle.write(detail + "\n")
        except Exception:
            pass
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main())
