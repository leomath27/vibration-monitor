"""FlexLogger automation and the full sweep, without NI hardware.

* The FlexLogger Automation API is replaced by a recording fake, to check the calls the
  station makes (log naming, test properties, start/stop, channel writes, notes).
* The end-to-end sweep runs the C simulator as the device against a synthetic reference."""
import os
import sys
import types

import pytest

from conftest import SIM
from vibmon_host.ni import sweep
from vibmon_host.ni.analysis import Profile
from vibmon_host.ni.flexlogger_session import FlexLoggerSession

PROFILE = os.path.join(os.path.dirname(__file__), "..", "..", "ni", "profiles", "sine_sweep.json")


class Recorder:
    def __init__(self):
        self.calls = []

    def __getattr__(self, name):
        return lambda *a, **k: self.calls.append((name, a))


@pytest.fixture
def fake_flexlogger(monkeypatch):
    rec = Recorder()

    class Channels:
        def get_channel_names(self):
            return ["Ref_accel", "DUT_peak_hz", "DUT_peak_mg", "DUT_rms_mg", "DUT_alarm", "Sweep_cmd_hz"]

        def set_channel_value(self, name, value):
            rec.calls.append(("set_channel_value", (name, value)))

    class Project:
        test_session = rec

        def open_channel_specification_document(self):
            return Channels()

        def open_logging_specification_document(self):
            return rec

        def close(self):
            rec.calls.append(("project_close", ()))

    class Application:
        @classmethod
        def launch(cls, **k):
            return cls()

        def open_project(self, path, timeout=-1):
            rec.calls.append(("open_project", (path,)))
            return Project()

        def close(self):
            rec.calls.append(("app_close", ()))

    class TestProperty:
        def __init__(self, name, value, prompt_on_start):
            self.name, self.value = name, value

    mod = types.ModuleType("flexlogger.automation")
    mod.Application, mod.TestProperty = Application, TestProperty
    monkeypatch.setitem(sys.modules, "flexlogger", types.ModuleType("flexlogger"))
    monkeypatch.setitem(sys.modules, "flexlogger.automation", mod)
    return rec


def names(rec):
    return [c[0] for c in rec.calls]


def test_flexlogger_session_lifecycle(fake_flexlogger):
    with FlexLoggerSession("qual.flxproj", "out") as fl:
        assert fl.missing == {"Step_pass"}
        fl.configure("sine", "board-1", "abc123")
        fl.start()
        fl.write("DUT_peak_hz", 100.0)
        fl.write("Step_pass", 1)            # missing channel: skipped, no error
        fl.note("hello")
    n = names(fake_flexlogger)
    assert n[0] == "open_project"
    assert n.index("set_log_file_name") < n.index("start") < n.index("add_note") < n.index("stop")
    assert n[-2:] == ["project_close", "app_close"]
    props = [c for c in fake_flexlogger.calls if c[0] == "set_test_properties"][0][1][0]
    assert {p.name: p.value for p in props} == {"DUT": "board-1", "Firmware": "abc123", "Profile": "sine"}
    writes = [c[1] for c in fake_flexlogger.calls if c[0] == "set_channel_value"]
    assert writes == [("DUT_peak_hz", 100.0)]


needs_sim = pytest.mark.skipif(not os.path.exists(SIM), reason="run `make sim` first")


@needs_sim
def test_simulated_sweep_passes_and_writes_report(tmp_path):
    assert sweep.main(["--profile", PROFILE, "--simulate", "--out", str(tmp_path)]) == 0
    assert "**Result: PASS**" in (tmp_path / "report.md").read_text()


@needs_sim
def test_simulated_sweep_logs_every_step_to_flexlogger(tmp_path, fake_flexlogger):
    prof = Profile.load(PROFILE)
    prof.points = prof.points[:3]
    cur = lambda: sweep.run_sweep.current
    with FlexLoggerSession("qual.flxproj") as fl:
        fl.start()
        steps, health = sweep.run_sweep(prof, sweep.SimDut(cur), sweep.SimReference(cur), sweep.NullDrive(), 2.0, fl,
                                        log=lambda *_: None)
    assert all(s.passed for s in steps) and health["ok"]
    assert names(fake_flexlogger).count("add_note") == 3
    cmd = [v for k, v in (c[1] for c in fake_flexlogger.calls if c[0] == "set_channel_value") if k == "Sweep_cmd_hz"]
    assert cmd == [20.0, 30.0, 40.0]


@needs_sim
def test_detuned_device_fails(tmp_path, monkeypatch):
    """Inject a fault: the reference sees 15 % more vibration than the device reports."""
    orig = sweep.SimReference.capture
    monkeypatch.setattr(sweep.SimReference, "capture", lambda self, s: orig(self, s) * 1.15)
    assert sweep.main(["--profile", PROFILE, "--simulate", "--out", str(tmp_path)]) == 1
