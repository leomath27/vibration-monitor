"""Automated sine-sweep qualification of the vibration monitor against an NI reference.

For each step of the profile: drive the shaker, let it settle, then capture the NI reference
accelerometer and the device's RESULT frames over the same dwell, compare them, push the numbers
into FlexLogger and log pass/fail. Ends with sweep.csv and report.md in --out.

Hardware (Windows, NI-DAQmx + FlexLogger):
    python -m vibmon_host.ni.sweep --profile ../ni/profiles/sine_sweep.json --port COM5 ^
        --ref cDAQ1Mod1/ai0 --drive Dev1/ao0 --flexlogger ../ni/vibmon_qual.flxproj --out results

No hardware (CI): the C simulator is the device and the reference is synthesized:
    python -m vibmon_host.ni.sweep --profile ../ni/profiles/sine_sweep.json --simulate --out results
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time
from contextlib import ExitStack
from typing import List, Tuple

import numpy as np

from ..protocol import Decoder, Result, Status
from .analysis import Profile, StepResult, SweepPoint, ToneEstimate, estimate_tone, evaluate_step, write_report

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SIM = os.path.join(REPO, "build", "sim")


# ---------------------------------------------------------------- device under test
def split(msgs) -> Tuple[List[Result], List[Status]]:
    return [m for m in msgs if isinstance(m, Result)], [m for m in msgs if isinstance(m, Status)]


class SerialDut:
    def __init__(self, port: str, baud: int = 115200):
        import serial
        self.ser = serial.Serial(port, baud, timeout=0.1)
        self.dec = Decoder()

    def capture(self, seconds: float):
        self.ser.reset_input_buffer()
        self.dec = Decoder()
        msgs, t0 = [], time.time()
        while time.time() - t0 < seconds:
            msgs += list(self.dec.feed(self.ser.read(256)))
        return split(msgs)

    def close(self):
        self.ser.close()


class SimDut:
    """The C software-in-the-loop simulator: real driver + DSP + protocol on a fake ADXL345."""

    def __init__(self, point_source):
        if not os.path.exists(SIM):
            raise SystemExit("build the simulator first: make sim")
        self.point = point_source

    def capture(self, seconds: float):
        p: SweepPoint = self.point()
        out = subprocess.run([SIM, "--tone", f"{p.hz}", f"{p.amplitude_mg}", f"{seconds}"],
                             check=True, capture_output=True).stdout
        return split(Decoder().feed(out))

    def close(self):
        pass


# ---------------------------------------------------------------- reference + drive
class SimReference:
    rate = 25600.0

    def __init__(self, point_source, seed: int = 1):
        self.point = point_source
        self.rng = np.random.default_rng(seed)

    def capture(self, seconds: float) -> np.ndarray:
        p = self.point()
        t = np.arange(int(seconds * self.rate)) / self.rate
        return (p.amplitude_mg / 1000.0) * np.sin(2 * np.pi * p.hz * t) + self.rng.normal(0, 0.002, t.size)

    def close(self):
        pass


class NullDrive:
    def play(self, hz, volts):
        pass

    def stop(self):
        pass

    def close(self):
        pass


# ---------------------------------------------------------------- runner
def run_sweep(profile: Profile, dut, ref, drive, volts_per_g: float, fl=None, log=print):
    steps: List[StepResult] = []
    health = {"dropped": 0, "cpu_max": 0.0}
    for i, p in enumerate(profile.points):
        run_sweep.current = p
        drive.play(p.hz, volts_per_g * p.amplitude_mg / 1000.0)
        time.sleep(profile.settle_s if not isinstance(drive, NullDrive) else 0)
        if fl:
            fl.write("Sweep_cmd_hz", p.hz)
            fl.note(f"step {i + 1}/{len(profile.points)}: {p.hz:g} Hz at {p.amplitude_mg:g} mg")
        # The device and the reference measure the same dwell. On hardware the serial capture
        # runs on a thread while the DAQ read blocks.
        if isinstance(ref, SimReference):
            ref_data = ref.capture(p.dwell_s)
            results, statuses = dut.capture(p.dwell_s)
        else:
            import threading
            box = {}
            th = threading.Thread(target=lambda: box.update(r=dut.capture(p.dwell_s)))
            th.start()
            ref_data = ref.capture(p.dwell_s)
            th.join()
            results, statuses = box["r"]
        ref_est: ToneEstimate = estimate_tone(ref_data, ref.rate)
        steady = results[1:] if len(results) > 2 else results   # first window straddles the change
        s = evaluate_step(p, ref_est, steady, profile.limits)
        steps.append(s)
        for st in statuses:
            health["dropped"] = max(health["dropped"], st.dropped)
            health["cpu_max"] = max(health["cpu_max"], st.cpu_load)
        if fl:
            fl.write("DUT_peak_hz", s.dut_hz)
            fl.write("DUT_peak_mg", s.dut_mg)
            if steady:
                fl.write("DUT_rms_mg", float(np.median([r.rms_mg for r in steady])))
            fl.write("DUT_alarm", float(s.alarm))
            fl.write("Step_pass", float(s.passed))
        log(f"{p.hz:7.1f} Hz  ref {s.ref_hz:7.2f} Hz {s.ref_mg:6.1f} mg | dut {s.dut_hz:7.2f} Hz "
            f"{s.dut_mg:6.1f} mg | Δf {s.freq_err_hz:+5.2f} Hz ΔA {s.amp_err_pct:+5.1f} %  "
            f"{'PASS' if s.passed else 'FAIL ' + s.reason}")
    drive.stop()
    lim = profile.limits
    health["ok"] = health["dropped"] <= lim.max_dropped and health["cpu_max"] <= lim.max_cpu_pct
    return steps, health


run_sweep.current = None


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="NI FlexLogger + DAQmx vibration qualification sweep")
    ap.add_argument("--profile", required=True)
    ap.add_argument("--out", default="results")
    ap.add_argument("--simulate", action="store_true", help="C simulator as DUT, synthetic reference")
    ap.add_argument("--port", help="device serial port")
    ap.add_argument("--ref", default="cDAQ1Mod1/ai0", help="NI-9234 IEPE channel")
    ap.add_argument("--ref-sensitivity", type=float, default=100.0, help="mV/g from the sensor's cal sheet")
    ap.add_argument("--drive", default="Dev1/ao0", help="analog output feeding the shaker amplifier")
    ap.add_argument("--volts-per-g", type=float, default=2.0, help="drive calibration")
    ap.add_argument("--flexlogger", help="FlexLogger .flxproj to run the test session in")
    ap.add_argument("--attach", action="store_true", help="use the FlexLogger instance already open")
    ap.add_argument("--dut-id", default="NUCLEO-F446RE + ADXL345")
    ap.add_argument("--firmware", default=os.environ.get("GITHUB_SHA", "local"))
    args = ap.parse_args(argv)

    profile = Profile.load(args.profile)
    current = lambda: run_sweep.current
    with ExitStack() as stack:
        if args.simulate:
            dut, ref, drive = SimDut(current), SimReference(current), NullDrive()
        else:
            if not args.port:
                ap.error("--port is required unless --simulate")
            from .daq import ReferenceAccel, ShakerDrive
            dut = SerialDut(args.port)
            ref = ReferenceAccel(args.ref, args.ref_sensitivity)
            drive = ShakerDrive(args.drive)
        for x in (dut, ref, drive):
            stack.callback(x.close)
        fl = None
        if args.flexlogger:
            from .flexlogger_session import FlexLoggerSession
            fl = stack.enter_context(FlexLoggerSession(args.flexlogger, os.path.abspath(args.out), args.attach))
            if fl.missing:
                print(f"note: FlexLogger project lacks channels {sorted(fl.missing)}; those values are not logged",
                      file=sys.stderr)
            fl.configure(profile.name, args.dut_id, args.firmware)
            fl.start()
        steps, health = run_sweep(profile, dut, ref, drive, args.volts_per_g, fl)
        if fl:
            fl.note(f"sweep done: {sum(s.passed for s in steps)}/{len(steps)} steps passed")

    report = write_report(steps, profile, args.out, health)
    ok = all(s.passed for s in steps) and health["ok"]
    print(f"\n{'PASS' if ok else 'FAIL'}  report: {report}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
