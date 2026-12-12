#!/usr/bin/env python3
"""Current sense noise of the simulated GD32 board against the bench (docs/test-log.md 2026-11-18, GD32F130):
open loop voltage mode 1.8 V, 0.5 rad/s, without / with the calibrated compensation (D0.605 DE1). Residual rms of
the measured phase current around its fundamental, computed as tools/ol_run.py does (least squares on the open loop
angle, second half). Bench: 0.24 A without, 0.20 A with the compensation.

    ./noise_check.py [simfw binary] [key=value ...]     e.g. ./noise_check.py ./simfw noise=0.25
"""
import os, subprocess, sys, tempfile
import numpy as np

BENCH = {0: 0.24, 0.605: 0.20}


def residual(binary, extra, comp, secs=12):
    with tempfile.TemporaryDirectory() as d:
        f = os.path.join(d, "ol.csv")
        cmds = f"D{comp}\nDE{1 if comp else 0}\nDB1.8\nMC3\nMT0\nM0.5\ntrace {f} 1\nME1\n@{secs}\ntrace off\nME0\n"
        subprocess.run([binary] + extra, input=cmds, capture_output=True, text=True, check=True)
        x = np.loadtxt(f, delimiter=",", skiprows=1)
    x = x[x[:, 1] > 0]                      # motor enabled
    x = x[x[:, 0] > (x[0, 0] + x[-1, 0]) / 2]  # second half
    ang = x[:, 10]
    X = np.column_stack([np.cos(ang), np.sin(ang), np.ones_like(ang)])
    out = []
    for col in (3, 4):  # ia, ib as measured by the firmware
        c, *_ = np.linalg.lstsq(X, x[:, col], rcond=None)
        out.append((np.hypot(c[0], c[1]), np.sqrt(np.mean((x[:, col] - X @ c) ** 2))))
    return out


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    binary = sys.argv[1] if len(sys.argv) > 1 and not "=" in sys.argv[1] else os.path.join(here, "simfw")
    extra = [a for a in sys.argv[1:] if "=" in a]
    for comp, bench in BENCH.items():
        (fa, ra), (fb, rb) = residual(binary, extra, comp)
        print(f"MT0 1.8 V 0.5 rad/s, comp {comp} V: fundamental {fa:.2f} / {fb:.2f} A, residual rms ia {ra:.3f} "
              f"ib {rb:.3f} A (bench {bench:.2f} A)")
