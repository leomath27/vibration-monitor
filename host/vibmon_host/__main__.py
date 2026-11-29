"""Live monitor.

    python -m vibmon_host --port /dev/tty.usbmodem1103          # NUCLEO board
    ../build/sim | python -m vibmon_host --stdin                 # simulator
    python -m vibmon_host --port COM5 --csv run.csv --plot       # log + live chart
"""
from __future__ import annotations

import argparse
import csv
import sys
import time

from .protocol import Decoder, Error, Result, Status


def open_source(args):
    if args.stdin:
        return lambda: sys.stdin.buffer.read1(256)
    import serial  # pyserial
    ser = serial.Serial(args.port, args.baud, timeout=0.1)
    return lambda: ser.read(256)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Vibration monitor host tool")
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--port", help="serial port of the NUCLEO virtual COM port")
    src.add_argument("--stdin", action="store_true", help="read frames from stdin (simulator)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--csv", help="append every result to this CSV file")
    ap.add_argument("--plot", action="store_true", help="live plot of RMS and peak frequency")
    ap.add_argument("--seconds", type=float, default=0, help="stop after this long (0 = forever)")
    args = ap.parse_args(argv)

    read = open_source(args)
    dec = Decoder()
    writer = None
    if args.csv:
        f = open(args.csv, "a", newline="")
        writer = csv.writer(f)
        writer.writerow(["time", "seq", "rms_mg", "peak_hz", "peak_mg", "alarm", "dsp_us"])

    plot = None
    if args.plot:
        import matplotlib.pyplot as plt
        plt.ion()
        fig, (ax1, ax2) = plt.subplots(2, 1, sharex=True)
        ax1.set_ylabel("RMS (mg)"); ax2.set_ylabel("Peak (Hz)"); ax2.set_xlabel("window")
        xs, rms, hz = [], [], []
        (l1,) = ax1.plot([], []); (l2,) = ax2.plot([], [])
        plot = (plt, ax1, ax2, l1, l2, xs, rms, hz)

    start = time.time()
    while not args.seconds or time.time() - start < args.seconds:
        chunk = read()
        if args.stdin and not chunk:
            break
        for msg in dec.feed(chunk):
            if isinstance(msg, Result):
                flag = "  ALARM" if msg.alarm else ""
                print(f"#{msg.seq:<5} rms {msg.rms_mg:7.1f} mg   peak {msg.peak_hz:6.1f} Hz "
                      f"({msg.peak_mg:6.1f} mg)   dsp {msg.dsp_us} us{flag}")
                if writer:
                    writer.writerow([f"{time.time():.3f}", msg.seq, f"{msg.rms_mg:.2f}",
                                     f"{msg.peak_hz:.2f}", f"{msg.peak_mg:.2f}", int(msg.alarm), msg.dsp_us])
                if plot:
                    plt, ax1, ax2, l1, l2, xs, rms, hz = plot
                    xs.append(msg.seq); rms.append(msg.rms_mg); hz.append(msg.peak_hz)
                    l1.set_data(xs[-300:], rms[-300:]); l2.set_data(xs[-300:], hz[-300:])
                    for ax in (ax1, ax2):
                        ax.relim(); ax.autoscale_view()
                    plt.pause(0.001)
            elif isinstance(msg, Status):
                print(f"[status] up {msg.uptime_ms / 1000:.0f} s  cpu {msg.cpu_load:.1f} %  "
                      f"samples {msg.samples}  dropped {msg.dropped}  stack free {msg.stack_free} words")
            elif isinstance(msg, Error):
                print(f"[DEVICE ERROR] {msg.text}", file=sys.stderr)
    print(f"frames ok {dec.frames_ok}, crc errors {dec.crc_errors}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
