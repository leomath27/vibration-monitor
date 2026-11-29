import random
import struct

from vibmon_host import Decoder, Result, Status, crc16, encode_frame
from vibmon_host.protocol import MSG_ERROR, MSG_RESULT, MSG_STATUS, Error


def result_frame(seq=1, rms=141.4, hz=120.0, amp=200.0, alarm=1, us=800):
    return encode_frame(MSG_RESULT, struct.pack(Result.FMT, seq, rms, hz, amp, alarm, us))


def test_crc_matches_firmware_vector():
    assert crc16(b"123456789") == 0x29B1


def test_round_trip_result():
    msgs = list(Decoder().feed(result_frame(seq=7)))
    assert len(msgs) == 1 and isinstance(msgs[0], Result)
    assert msgs[0].seq == 7 and msgs[0].alarm is True
    assert abs(msgs[0].peak_hz - 120.0) < 1e-6


def test_status_scaling():
    f = encode_frame(MSG_STATUS, struct.pack(Status.FMT, 5000, 123, 4000, 2, 150))
    (s,) = Decoder().feed(f)
    assert s.cpu_load == 12.3 and s.dropped == 2 and s.stack_free == 150


def test_error_message():
    (e,) = Decoder().feed(encode_frame(MSG_ERROR, b"\x01"))
    assert isinstance(e, Error) and "sensor not found" in e.text


def test_byte_at_a_time_and_random_chunks():
    stream = b"".join(result_frame(seq=i) for i in range(50))
    d = Decoder()
    got = [m for b in stream for m in d.feed(bytes([b]))]
    assert [m.seq for m in got] == list(range(50))
    rng = random.Random(1)
    d, got, i = Decoder(), [], 0
    while i < len(stream):
        n = rng.randint(1, 40)
        got += list(d.feed(stream[i:i + n]))
        i += n
    assert len(got) == 50


def test_corruption_is_rejected_and_stream_recovers():
    good = result_frame(seq=1)
    bad = bytearray(result_frame(seq=2))
    bad[10] ^= 0xFF
    junk = b"\x00\xAA\xAA\x13\x55\xFF"
    d = Decoder()
    msgs = list(d.feed(junk + bytes(bad) + good + good[:-3] + good))
    assert [m.seq for m in msgs] == [1, 1]
    assert d.crc_errors >= 1
