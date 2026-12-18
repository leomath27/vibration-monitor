# NI test station: automated vibration qualification

Qualifies the vibration monitor against a calibrated NI reference, the way avionics hardware is
vibration-tested: a sine sweep across the band, each step checked against limits, everything logged
to one TDMS file with a pass/fail report.

```
                     ┌──────────── NI FlexLogger (TDMS log, live screens, alarms) ───────────┐
                     │   Ref_accel  ◄── NI-9234 (IEPE) ◄── reference accelerometer ──┐       │
 Python sweep ───────┤   DUT_* / Sweep_cmd_hz / Step_pass  ◄── Automation API        │ shaker│
 (vibmon_host.ni)    └──────────────────────────────────────────────────────────────┘   ▲   │
   │  NI-DAQmx: USB-6001 ao0 ── amplifier ─────────────────────────────────────────────┘   │
   └─ UART ◄── NUCLEO-F446RE + ADXL345 (device under test, mounted next to the reference) ──┘
```

## Hardware

| Item | Example |
|---|---|
| CompactDAQ chassis + NI-9234 sound and vibration module | cDAQ-9171 + NI-9234 |
| IEPE reference accelerometer (with cal sheet) | 100 mV/g general-purpose |
| Analog output for the drive | NI USB-6001 (or any DAQmx AO) |
| Shaker | small modal shaker, or a speaker driver + audio amp for bench work |
| Device under test | NUCLEO-F446RE + ADXL345, rigidly mounted beside the reference |

## Software (Windows, or the Parallels VM on macOS)

* NI-DAQmx driver, NI FlexLogger (Lite is enough for logging; the Automation API needs FlexLogger with
  automation enabled), Python 3.10+
* `pip install -r host/requirements-ni.txt`

## FlexLogger project

Create `ni/vibmon_qual.flxproj` in FlexLogger:

1. Add the NI-9234 channel as an IEPE accelerometer named `Ref_accel` (25.6 kS/s, your sensor's mV/g).
2. Add writable **user-defined variable** channels: `DUT_peak_hz`, `DUT_peak_mg`, `DUT_rms_mg`, `DUT_alarm`,
   `Sweep_cmd_hz`, `Step_pass`. The sweep writes into these so device results share the reference's timeline.
3. Add a screen with `Ref_accel` (time and FFT), `DUT_peak_hz` vs `Sweep_cmd_hz`, and an alarm on `Step_pass = 0`.

## Run

```bat
cd host
python -m vibmon_host.ni.sweep --profile ..\ni\profiles\sine_sweep.json --port COM5 ^
    --ref cDAQ1Mod1/ai0 --ref-sensitivity 100 --drive Dev1/ao0 --volts-per-g 2.0 ^
    --flexlogger ..\ni\vibmon_qual.flxproj --out results
```

The script launches FlexLogger, opens the project, names the log file, stamps test properties
(DUT, firmware, profile), starts the test, adds a note per step, writes device results into the
variable channels, then stops the test. Output: the TDMS log from FlexLogger plus
`results/sweep.csv` and `results/report.md`. The exit code is non-zero on any failure, so it can run
from a CI job or a test sequencer.

No hardware? `--simulate` runs the same sweep with the C simulator as the device and a synthetic
reference; this is what CI runs.

## Profile and limits (`profiles/sine_sweep.json`)

* 15 steps, 20–380 Hz (the device samples at 800 Hz, so 400 Hz is its Nyquist limit), 250 mg up to 200 Hz,
  200 mg above, 3 s dwell, 1 s settle.
* Pass: device peak frequency within ±1.5 Hz and amplitude within ±10 % of the reference (median of the
  windows in each dwell), no dropped samples, CPU load under 50 %.
* Resonances: steps where the reference response is 1.5× both neighbours are flagged in the report.

Calibrate the drive once: run a single step, read the reference amplitude, and set `--volts-per-g`.
