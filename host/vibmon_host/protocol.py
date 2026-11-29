"""Decoder for the device's framed telemetry (mirrors firmware/core/protocol.c).

Frame: 0xAA 0x55 | type | len | payload | crc16 (LE, CRC-16/CCITT-FALSE over type..payload)
"""
from __future__ import annotations

import struct
from dataclasses import dataclass
from typing import Iterator, Union

SYNC = b"\xAA\x55"
MAX_PAYLOAD = 64
MSG_RESULT, MSG_STATUS, MSG_ERROR = 0x01, 0x02, 0x03

ERROR_NAMES = {1: "sensor not found (check wiring / DEVID)", 2: "SPI bus error"}


def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode_frame(msg_type: int, payload: bytes) -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload too long")
    body = bytes([msg_type, len(payload)]) + payload
    return SYNC + body + struct.pack("<H", crc16(body))


@dataclass
class Result:
    seq: int
    rms_mg: float
    peak_hz: float
    peak_mg: float
    alarm: bool
    dsp_us: int

    FMT = "<IfffBI"

    @classmethod
    def unpack(cls, p: bytes) -> "Result":
        seq, rms, hz, amp, alarm, us = struct.unpack(cls.FMT, p)
        return cls(seq, rms, hz, amp, bool(alarm), us)


@dataclass
class Status:
    uptime_ms: int
    cpu_load: float
    samples: int
    dropped: int
    stack_free: int

    FMT = "<IHIIH"

    @classmethod
    def unpack(cls, p: bytes) -> "Status":
        up, cpu, samples, dropped, stack = struct.unpack(cls.FMT, p)
        return cls(up, cpu / 10.0, samples, dropped, stack)


@dataclass
class Error:
    code: int

    @property
    def text(self) -> str:
        return ERROR_NAMES.get(self.code, f"error {self.code}")


Message = Union[Result, Status, Error]


class Decoder:
    """Incremental decoder: feed arbitrary chunks, get whole messages out."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.crc_errors = 0
        self.frames_ok = 0

    def feed(self, data: bytes) -> Iterator[Message]:
        self.buf += data
        while True:
            i = self.buf.find(SYNC)
            if i < 0:
                del self.buf[:-1]          # keep a possible half sync byte
                return
            del self.buf[:i]
            if len(self.buf) < 4:
                return
            length = self.buf[3]
            if length > MAX_PAYLOAD:
                self.crc_errors += 1
                del self.buf[:1]
                continue
            total = 4 + length + 2
            if len(self.buf) < total:
                return
            body = bytes(self.buf[2:4 + length])
            (crc_rx,) = struct.unpack_from("<H", self.buf, 4 + length)
            if crc16(body) != crc_rx:
                self.crc_errors += 1
                del self.buf[:1]           # resync on the next 0xAA 0x55
                continue
            del self.buf[:total]
            self.frames_ok += 1
            msg = self._parse(body[0], body[2:])
            if msg is not None:
                yield msg

    @staticmethod
    def _parse(msg_type: int, payload: bytes):
        try:
            if msg_type == MSG_RESULT:
                return Result.unpack(payload)
            if msg_type == MSG_STATUS:
                return Status.unpack(payload)
            if msg_type == MSG_ERROR and len(payload) == 1:
                return Error(payload[0])
        except struct.error:
            return None
        return None
