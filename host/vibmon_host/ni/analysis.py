"""Pure analysis for the NI test station: no NI software needed, so it is unit-tested in CI.

The reference estimate follows firmware/core/dsp.c (DC removal, Hann window, peak bin with
sub-bin interpolation, scalloping correction), on a much longer and faster record, so a
difference between the two comes from the sensor and firmware, not from the method.
"""
from __future__ import annotations

import json
from dataclasses import dataclass, field, asdict
from pathlib import Path
from typing import Iterable, List, Optional

import numpy as np


@dataclass
class ToneEstimate:
    peak_hz: float
    peak_mg: float      # amplitude of the dominant sine, mg
    rms_mg: float       # AC RMS (DC removed), mg


def estimate_tone(samples_g: np.ndarray, fs: float) -> ToneEstimate:
    """Dominant frequency and amplitude of an acceleration record in g."""
    x = np.asarray(samples_g, dtype=float)
    if x.size < 16:
        raise ValueError("need at least 16 samples")
    x = x - x.mean()
    rms_mg = float(np.sqrt(np.mean(x * x)) * 1000.0)
    n = x.size
    win = np.hanning(n)
    mag = np.abs(np.fft.rfft(x * win))
    mag[0] = 0.0
    k = int(np.argmax(mag))
    delta = 0.0
    if 0 < k < mag.size - 1 and mag[k] > 0:
        # Grandke's estimator, exact for a Hann-windowed sine: from the larger neighbour ratio.
        a, b, c = mag[k - 1], mag[k], mag[k + 1]
        alpha, sign = (c / b, 1.0) if c >= a else (a / b, -1.0)
        delta = float(np.clip(sign * (2 * alpha - 1) / (alpha + 1), -0.5, 0.5))
    peak_hz = (k + delta) * fs / n
    # Hann coherent gain is 0.5; the main lobe drops as sinc(d)/(1-d^2), so undo it.
    scallop = np.sinc(delta) / (1.0 - delta * delta) if abs(delta) < 0.999 else 1.0
    peak_g = 2.0 * mag[k] / (win.sum()) / scallop
    return ToneEstimate(float(peak_hz), float(peak_g * 1000.0), rms_mg)


@dataclass
class SweepPoint:
    hz: float
    amplitude_mg: float
    dwell_s: float = 3.0


@dataclass
class Limits:
    freq_tol_hz: float = 1.5          # firmware bin width is 3.125 Hz
    amp_tol_pct: float = 10.0
    max_dropped: int = 0
    max_cpu_pct: float = 50.0


@dataclass
class Profile:
    name: str
    points: List[SweepPoint]
    limits: Limits = field(default_factory=Limits)
    settle_s: float = 1.0

    @classmethod
    def load(cls, path: str | Path) -> "Profile":
        d = json.loads(Path(path).read_text())
        pts = [SweepPoint(**p) for p in d["points"]]
        return cls(d["name"], pts, Limits(**d.get("limits", {})), d.get("settle_s", 1.0))


@dataclass
class StepResult:
    hz_cmd: float
    ref_hz: float
    ref_mg: float
    dut_hz: float
    dut_mg: float
    dut_windows: int
    freq_err_hz: float
    amp_err_pct: float
    alarm: bool
    passed: bool
    reason: str = ""


def evaluate_step(point: SweepPoint, ref: ToneEstimate, dut: Iterable, limits: Limits) -> StepResult:
    """Compare the device's RESULT frames for one dwell against the NI reference."""
    dut = list(dut)
    if not dut:
        return StepResult(point.hz, ref.peak_hz, ref.peak_mg, float("nan"), float("nan"), 0,
                          float("nan"), float("nan"), False, False, "no RESULT frames from device")
    dut_hz = float(np.median([r.peak_hz for r in dut]))
    dut_mg = float(np.median([r.peak_mg for r in dut]))
    f_err = dut_hz - ref.peak_hz
    a_err = 100.0 * (dut_mg - ref.peak_mg) / ref.peak_mg if ref.peak_mg > 0 else float("inf")
    reasons = []
    if abs(f_err) > limits.freq_tol_hz:
        reasons.append(f"frequency off by {f_err:+.2f} Hz")
    if abs(a_err) > limits.amp_tol_pct:
        reasons.append(f"amplitude off by {a_err:+.1f} %")
    return StepResult(point.hz, ref.peak_hz, ref.peak_mg, dut_hz, dut_mg, len(dut), f_err, a_err,
                      any(r.alarm for r in dut), not reasons, "; ".join(reasons))


def find_resonances(steps: List[StepResult], gain_ratio: float = 1.5) -> List[float]:
    """Frequencies where the reference response rises well above the commanded level
    and its neighbours: a resonance in the fixture or the board mount."""
    out = []
    for i in range(1, len(steps) - 1):
        m = steps[i].ref_mg
        if m > gain_ratio * steps[i - 1].ref_mg and m > gain_ratio * steps[i + 1].ref_mg:
            out.append(steps[i].hz_cmd)
    return out


def write_report(steps: List[StepResult], profile: Profile, out_dir: str | Path,
                 health: Optional[dict] = None) -> Path:
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    import csv
    with open(out / "sweep.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(asdict(steps[0]).keys()))
        w.writeheader()
        for s in steps:
            w.writerow(asdict(s))
    passed = sum(s.passed for s in steps)
    ok = [s for s in steps if s.dut_windows]
    lines = [
        f"# Vibration qualification report: {profile.name}",
        "",
        f"**Result: {'PASS' if passed == len(steps) else 'FAIL'}** ({passed}/{len(steps)} steps)",
        "",
        f"Limits: frequency ±{profile.limits.freq_tol_hz} Hz, amplitude ±{profile.limits.amp_tol_pct} %",
        "",
    ]
    if ok:
        lines += [
            f"* Worst frequency error: {max(abs(s.freq_err_hz) for s in ok):.2f} Hz",
            f"* Worst amplitude error: {max(abs(s.amp_err_pct) for s in ok):.1f} %",
        ]
    res = find_resonances(steps)
    lines.append(f"* Resonances flagged: {', '.join(f'{r:g} Hz' for r in res) if res else 'none'}")
    if health:
        lines += [f"* Device health: max dropped samples {health['dropped']}, "
                  f"peak CPU {health['cpu_max']:.1f} % ({'OK' if health.get('ok') else 'out of limits'})"]
    lines += ["", "| Cmd Hz | Ref Hz | Ref mg | DUT Hz | DUT mg | Δf Hz | ΔA % | Pass |",
              "|---|---|---|---|---|---|---|---|"]
    for s in steps:
        lines.append(f"| {s.hz_cmd:g} | {s.ref_hz:.2f} | {s.ref_mg:.1f} | {s.dut_hz:.2f} | {s.dut_mg:.1f} | "
                     f"{s.freq_err_hz:+.2f} | {s.amp_err_pct:+.1f} | {'✅' if s.passed else '❌ ' + s.reason} |")
    path = out / "report.md"
    path.write_text("\n".join(lines) + "\n")
    return path
