#!/usr/bin/env python3
"""
Sampling point sweep on the model (no board): the same test as tools/sampling_sweep.py (open loop, voltage mode,
0.5 rad/s, fundamental and residual of ia / ib against the open loop angle), with the ADC window of the model
(ext/arduino-foc-sim/sim/model/plant.h: adc_sp, adc_tsamp, adc_tconv, adc_tau, adc_ring). Each point is a fresh simfw run.
  python3 sampling_sim.py --points 0.50 0.55 0.56 0.60 0.98 --voltage 1.2 [--set adc_tsamp=0.47e-6 ...]
Also prints the mean of the fit (an offset of the reading) and the offset XO finds with the same window.
"""
import argparse
import os
import subprocess
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
# GD32 sweep of 2026-11-22 (docs/test-log.md): first valid sampling point ia / ib 0.555 / 0.565 at 1.2 V, 0.565 /
# 0.575 at 1.5 V. The bench firmware centres the PWM at driver.voltage_limit / 2 (0.95 x 26 V): peak duty
# 0.475 + 0.866 U / 26 = 0.515 / 0.525, so the windows end 1.25 / 1.56 us after the trigger (the log assumed a
# centre at 0.5: 0.47 / 0.78 us). Effective values: sampling time, gate and amplifier delays together.
GD32 = ["adc_tsamp=1.25e-6", "adc_tconv=0.31e-6"]


def run(binary, sp, a, extra):
    with tempfile.TemporaryDirectory() as d:
        tr = os.path.join(d, "t.csv")
        script = "\n".join([
            # sampling point written after the start-up (offsets calibrated at the default), as on the bench
            f"set adc_sp={sp}", "ME0", "XH0", "MC3", "MT0", "DE0", "D0", f"DB{a.voltage}", f"M{a.speed}", "ME1",
            f"@{a.duration / 2}", f"trace {tr} 0.5", f"@{a.duration / 2}", "trace off", "?", "ME0", "@0.2",
            # offsets measured by XO with the same window (motor at 0 V, low sides on 50 %)
            "DB0", "MC4", "MT0", "M0", "ME1", "@0.2", "XO", "@1.5", "ME0", "quit"]) + "\n"
        args = [binary, "stamp=0", "echo=0"] + extra
        out = subprocess.run(args, input=script, capture_output=True, text=True, timeout=300).stdout
        data = np.genfromtxt(tr, delimiter=",", names=True)
    r = {"sp": sp, "fault": int(data["fault"].max())}
    if len(data) > 20:
        X = np.column_stack([np.cos(data["angle"]), np.sin(data["angle"]), np.ones(len(data))])
        for n in ("ia", "ib"):
            y = data[n]
            c, *_ = np.linalg.lstsq(X, y, rcond=None)
            r[n] = (float(np.hypot(c[0], c[1])), float(np.sqrt(np.mean((y - X @ c) ** 2))), float(c[2]))
        r["peak"] = float(np.max(np.abs(np.c_[data["ia"], data["ib"]])))
    r["xo"] = [l.strip() for l in out.splitlines() if "offset" in l.lower()][-1:]
    return r


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bin", default=os.path.join(HERE, "simfw"))
    p.add_argument("--points", type=float, nargs="+", default=[0.40, 0.50, 0.54, 0.55, 0.555, 0.56, 0.565, 0.57,
                                                                  0.60, 0.80, 0.98, 0.995])
    p.add_argument("--voltage", type=float, default=1.2)
    p.add_argument("--speed", type=float, default=0.5)
    p.add_argument("--duration", type=float, default=4.0)
    p.add_argument("--ideal", action="store_true", help="no ADC window (old model): only adc_sp")
    p.add_argument("--set", nargs="*", default=[], help="model parameters key=value (after the GD32 window)")
    a = p.parse_args()
    extra = ([] if a.ideal else GD32) + a.set
    print(f"# {os.path.basename(a.bin)} {' '.join(extra)}, {a.voltage} V {a.speed} rad/s")
    for sp in a.points:
        r = run(a.bin, sp, a, extra)
        if "ia" not in r:
            print(f"sp {sp:.3f}: no data (fault {r['fault']})"); continue
        ia, ib = r["ia"], r["ib"]
        print(f"sp {sp:.3f}: ia {ia[0]:.3f} A (res {ia[1]:.3f}, mean {ia[2]*1000:+.0f} mA), "
              f"ib {ib[0]:.3f} A (res {ib[1]:.3f}, mean {ib[2]*1000:+.0f} mA), peak {r['peak']:.1f} A, "
              f"fault {r['fault']}  {' '.join(r['xo'])}", flush=True)


if __name__ == "__main__":
    main()
