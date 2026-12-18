"""NI test-station analysis: runs anywhere, no NI drivers needed."""
import numpy as np
import pytest

from vibmon_host import Result
from vibmon_host.ni.analysis import (Limits, Profile, StepResult, SweepPoint, ToneEstimate,
                                     estimate_tone, evaluate_step, find_resonances, write_report)

FS = 25600.0


def sine(hz, mg, seconds=2.0, noise_g=0.0, seed=0):
    t = np.arange(int(seconds * FS)) / FS
    return mg / 1000 * np.sin(2 * np.pi * hz * t) + 1.0 + np.random.default_rng(seed).normal(0, noise_g, t.size)


@pytest.mark.parametrize("hz", [20.0, 47.3, 133.3, 250.0, 380.0, 1000.0])
def test_reference_estimate_is_accurate_with_gravity_and_noise(hz):
    est = estimate_tone(sine(hz, 250, noise_g=0.005), FS)
    assert abs(est.peak_hz - hz) < 0.1
    assert abs(est.peak_mg - 250) < 250 * 0.01
    assert abs(est.rms_mg - 250 / np.sqrt(2)) < 5


def r(hz, mg, alarm=False):
    return Result(0, mg / np.sqrt(2), hz, mg, alarm, 900)


def test_step_passes_within_limits():
    s = evaluate_step(SweepPoint(100, 250), ToneEstimate(100.0, 250.0, 176.8), [r(100.4, 255)] * 5, Limits())
    assert s.passed and s.dut_windows == 5


def test_step_fails_on_frequency_and_amplitude():
    s = evaluate_step(SweepPoint(100, 250), ToneEstimate(100.0, 250.0, 176.8), [r(103.2, 300)] * 5, Limits())
    assert not s.passed
    assert "frequency" in s.reason and "amplitude" in s.reason


def test_step_fails_without_device_frames():
    s = evaluate_step(SweepPoint(100, 250), ToneEstimate(100.0, 250.0, 176.8), [], Limits())
    assert not s.passed and "no RESULT" in s.reason


def test_median_rejects_one_bad_window():
    frames = [r(100, 250)] * 6 + [r(160, 900)]
    assert evaluate_step(SweepPoint(100, 250), ToneEstimate(100, 250, 177), frames, Limits()).passed


def step(hz, ref_mg):
    return StepResult(hz, hz, ref_mg, hz, ref_mg, 5, 0, 0, False, True)


def test_resonance_detection():
    steps = [step(h, m) for h, m in [(50, 250), (100, 260), (150, 610), (200, 255), (250, 250)]]
    assert find_resonances(steps) == [150]


def test_profile_and_report(tmp_path):
    prof = Profile.load(__import__("pathlib").Path(__file__).parents[2] / "ni" / "profiles" / "sine_sweep.json")
    assert prof.points[0].hz == 20 and prof.points[-1].hz <= 400     # stays under the 400 Hz Nyquist limit
    path = write_report([step(100, 250), step(200, 250)], prof, tmp_path, {"dropped": 0, "cpu_max": 12.0, "ok": True})
    text = path.read_text()
    assert "PASS" in text and (tmp_path / "sweep.csv").exists()
