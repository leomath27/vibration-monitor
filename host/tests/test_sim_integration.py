"""Cross-language check: the C simulator (real driver + DSP + encoder running
against the fake ADXL345) is decoded by the Python host tool."""
import os
import subprocess

import pytest

from conftest import SIM
from vibmon_host import Decoder, Result, Status

pytestmark = pytest.mark.skipif(not os.path.exists(SIM), reason="run `make sim` first")


def run(*args):
    out = subprocess.run([SIM, *args], check=True, capture_output=True).stdout
    d = Decoder()
    msgs = list(d.feed(out))
    assert d.crc_errors == 0
    return [m for m in msgs if isinstance(m, Result)], [m for m in msgs if isinstance(m, Status)]


@pytest.mark.parametrize("hz", [25.0, 60.0, 133.3, 250.0, 370.0])
def test_detects_tone_frequency_and_amplitude(hz):
    results, _ = run("--tone", str(hz), "200", "2")
    steady = results[1:]
    assert all(abs(r.peak_hz - hz) < 1.0 for r in steady)
    assert all(abs(r.peak_mg - 200) < 200 * 0.05 for r in steady)
    assert all(abs(r.rms_mg - 141.4) < 7 for r in steady)


def test_alarm_sets_and_clears_with_default_profile():
    results, statuses = run()
    alarm = [r.alarm for r in results]
    assert alarm[0] is False
    assert True in alarm, "alarm never raised during the 300 mg segment"
    assert alarm[-1] is False, "alarm did not clear after vibration stopped"
    first_on = alarm.index(True)
    assert all(alarm[first_on:first_on + 3])          # hysteresis: no chatter
    assert [r.seq for r in results] == list(range(len(results)))
    assert len(statuses) >= 8 and statuses[-1].dropped == 0
