"""Hardware-in-the-loop tests against a real NUCLEO-F446RE + ADXL345.

    VIBMON_PORT=/dev/tty.usbmodem1103 pytest tests/test_hil.py -v

Skipped automatically when VIBMON_PORT is not set (e.g. in CI)."""
import os
import time

import pytest

from vibmon_host import Decoder, Error, Result, Status

PORT = os.environ.get("VIBMON_PORT")
pytestmark = pytest.mark.skipif(not PORT, reason="set VIBMON_PORT to run on hardware")


@pytest.fixture(scope="module")
def capture():
    import serial
    with serial.Serial(PORT, 115200, timeout=0.1) as ser:
        ser.reset_input_buffer()
        d, msgs, t0 = Decoder(), [], time.time()
        while time.time() - t0 < 5.0:
            msgs += list(d.feed(ser.read(256)))
    return d, msgs


def test_no_device_error_and_no_crc_errors(capture):
    d, msgs = capture
    assert not [m for m in msgs if isinstance(m, Error)]
    assert d.crc_errors == 0


def test_window_rate_matches_800hz_odr(capture):
    _, msgs = capture
    results = [m for m in msgs if isinstance(m, Result)]
    assert 13 <= len(results) <= 17          # 800 Hz / 256 = 3.125 windows/s over 5 s
    assert all(b.seq == a.seq + 1 for a, b in zip(results, results[1:]))


def test_board_at_rest_is_quiet(capture):
    _, msgs = capture
    results = [m for m in msgs if isinstance(m, Result)]
    assert all(r.rms_mg < 30 for r in results), "board should be still on the desk"
    assert not any(r.alarm for r in results)


def test_health(capture):
    _, msgs = capture
    statuses = [m for m in msgs if isinstance(m, Status)]
    assert len(statuses) >= 4
    s = statuses[-1]
    assert s.dropped == 0
    assert s.cpu_load < 50
    assert s.stack_free > 32
    rate = (statuses[-1].samples - statuses[0].samples) / ((statuses[-1].uptime_ms - statuses[0].uptime_ms) / 1000)
    assert 760 < rate < 840                  # ADXL345 ODR is 800 Hz +/- tolerance


def test_results_are_timely(capture):
    _, msgs = capture
    results = [m for m in msgs if isinstance(m, Result)]
    assert max(r.dsp_us for r in results) < 5000
