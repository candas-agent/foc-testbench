#!/usr/bin/env python3
"""The motor measured, then turned slowly with and without the dead-time compensation set by the measurement (trial, Candas1/simplefoc-work#7).
Encoder, foc_current, 250 us per step, two simulated F103 power stages. True current ripple = harmonics 2 to 8 of the electrical turn, d and q.
  python3 test_native/motorid/library/deadtime/deadtime_after.py --lib <Arduino-FOC with _deadTimeLoss()> [--sim ../arduino-foc-sim] [--speeds 1,2,5]"""
import argparse
import math
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(HERE, "../../../../ext/arduino-foc-sim"))
p.add_argument("--speeds", default="1,2,5")
p.add_argument("--starts", type=int, default=2)
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
STAGE = {"plain": {}, "circuit": dict(R=.172, tsw=.34e-6, tasym=.305e-6, coss=2.8e-9, qboot=.09e-6, vf=.33)}
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
err = failed or build.build_example(os.path.abspath(a.lib), os.path.join(HERE, "deadtime_after.ino"), objs, tmp + "/x", defines=dict(PERIODS=4, LINKED=1))
if err:
    sys.exit(str(err)[:3000])


def one(job):
    stage, speed, comp, start = job
    d = tempfile.mkdtemp(dir=tmp)
    c = {k: v for k, v in base.BOARD.items() if not k.startswith("pin_hall")}
    c.update(loop_us=250, tsim=35, th0=1 + 2.3 * start, seed=5 + start, pin_enc_a=2, pin_enc_b=3, ppr=2048)
    c.update(STAGE[stage])
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % q for q in c.items())
    subprocess.run([tmp + "/x", d + "/c.cfg", d], capture_output=True, env=dict(os.environ, COMP=str(comp), TARGET=str(speed)))
    with open(d + "/serial.log") as f:
        line = next((ln.split()[1:] for ln in f if ln.startswith("result")), None)
    if not line or line[0] != "0":
        return None
    t = np.genfromtxt(d + "/trace.csv", delimiter=",", names=True)
    t = t[t["t"] > float(line[-1]) + 4]
    turned = np.abs(np.cumsum(t["w"]) * 1e-3 * 15)
    n = int(turned[-1] / (2 * math.pi))
    if n < 3:
        return None
    grid = np.linspace(0, n * 2 * math.pi, n * 256, endpoint=False)

    def ripple(y):
        spec = np.fft.rfft(np.interp(grid, np.maximum.accumulate(turned), y)) / len(grid)
        return math.sqrt(sum(2 * abs(spec[h * n]) ** 2 for h in range(2, 9)))
    return 1e3 * math.hypot(ripple(t["iq"]), ripple(t["id"])), 1e3 * np.std(t["w"]), float(line[3]), float(line[4])


jobs = [(s, v, c, k) for s in STAGE for v in map(float, a.speeds.split(",")) for c in (0, 1) for k in range(a.starts)]
with ThreadPoolExecutor(os.cpu_count()) as ex:
    out = dict(zip(jobs, ex.map(one, jobs)))
for s in STAGE:
    for v in map(float, a.speeds.split(",")):
        for c in (0, 1):
            got = [out[s, v, c, k] for k in range(a.starts) if out[s, v, c, k]]
            if not got:
                print("%-8s %5.1f rad/s  no result" % (s, v))
                continue
            m = np.mean(got, axis=0)
            print("%-8s %5.1f rad/s  %-13s current ripple %5.1f mA  speed %5.1f mrad/s   measured U %.3f V, a %.3f A  (%d of %d)" % (s, v, "compensated" if c else "without", *m, len(got), a.starts))
