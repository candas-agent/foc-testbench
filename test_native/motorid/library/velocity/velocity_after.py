#!/usr/bin/env python3
"""The motor measured, then its velocity loop with the default gains and with tuneVelocityController() (trial, Candas1/simplefoc-work#139).
Wheel and random motors (as one_object_random.py). Speed step, reversal, then a load of 30 % of the torque available.
  python3 velocity_after.py --lib <Arduino-FOC with tuneVelocityController()> [--sim ../arduino-foc-sim] [--motors 400,412] [--kinds 0,1,2]"""
import argparse
import math
import os
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get("MOTORID", os.path.dirname(HERE)))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(HERE, "../../../../ext/arduino-foc-sim"))
p.add_argument("--motors", default="400,412", help="random motors; the wheel is always there")
p.add_argument("--kinds", default="0,1,2")
p.add_argument("--part", type=float, default=.2, help="target, part of the speed without load")
p.add_argument("--wrong", default="", help="inertia used / real, e.g. .5,2: the load changed since the measurement")
p.add_argument("--show", action="store_true")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
KIND = {0: ("Halls", {}), 1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("magnetic SPI", dict(mag_ecc=.0175))}
KINDS = list(map(int, a.kinds.split(",")))
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
for k in KINDS:
    failed = failed or build.build_example(os.path.abspath(a.lib), os.path.join(HERE, "velocity_after.ino"), objs, "%s/k%d" % (tmp, k), defines=dict(SENSOR_KIND=k, PERIODS=2))
if failed:
    sys.exit(str(failed)[:3000])


def motor(n):
    if n < 0:
        c, amps = dict(base.BOARD), 3
        return c, amps, 1.5 * 60 / (2 * math.pi * math.sqrt(3) * c["kv"]), 1
    r = random.Random(1000 + n)
    lg = lambda x, y: x * (y / x) ** r.random()  # noqa: E731
    c = dict(base.BOARD, pp=r.choice((4, 7, 7, 11, 15, 20)), vbus=round(12 + 24 * r.random(), 1), R=lg(.03, 3))
    c["Ld"] = c["R"] * lg(5e-4, 2.5e-3)
    c["Lq"] = c["Ld"] * (1 + .3 * r.random())
    c["rds"] = c["R"] * .04
    amps = min(3 + 2 * r.random(), c["vbus"] * .12 / c["R"])
    kt = lg(.015, .5)
    full = kt * amps
    c.update(kv=60 / (2 * math.pi) / math.sqrt(3) / (kt / 1.5), J=full / lg(100, 3000), tc=full * lg(.03, .3), B=full * lg(1e-5, 3e-3), cog=full * .08 * r.random(), ncog=1, cs_noise=amps * .015)
    return c, amps, kt, c["R"] * amps + c["vbus"] * .018


def one(job):
    n, k, gains = job
    c, amps, kt, align = motor(n)
    if k:
        c = {q: v for q, v in c.items() if not q.startswith("pin_hall")}
    limit = amps / .6
    goal = a.part * c["kv"] * c["vbus"] * math.pi / 30
    c.update(KIND[k][1], loop_us=125, th0=1 + n % 5, seed=7 + n, tsim=28, tl=.3 * kt * limit, tload=24)
    env = dict(PP=c["pp"], SUPPLY=c["vbus"], LIMIT=limit, ALIGN=align, TARGET=goal, **gains)
    if k == 0 and gains.get("TUNE") and "BW" not in gains:
        env["BW"] = 6 * c["pp"] * goal / 2 / 40     # to hold half of the target
    d = tempfile.mkdtemp(dir=tmp)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % q for q in c.items())
    subprocess.run(["%s/k%d" % (tmp, k), d + "/c.cfg", d], capture_output=True, env=dict(os.environ, **{q: str(v) for q, v in env.items()}))
    with open(d + "/serial.log") as f:
        line = next((ln.split()[1:] for ln in f if ln.startswith("result")), None)
    if not line or line[0] != "0":
        return "refused " + (line[0] if line else "?")
    if gains.get("TUNE") and line[1] != "0":
        return "not tuned %s" % line[1]
    q = np.genfromtxt(d + "/trace.csv", delimiter=",", names=True, usecols=(0, 1))
    subprocess.run(["rm", "-rf", d])
    t, w = q["t"], q["w"] / goal
    w = w * np.sign(w[(t > 20) & (t < 21)].mean() or 1)     # +1 then -1, whatever the direction of the sensor
    first, back, steady, load = (w[(t >= x) & (t < y)] for x, y in ((18, 21), (21, 24), (23, 24), (24, 28)))

    def settle(y, end):                                       # last time out of +-10 %
        out = np.flatnonzero(abs(np.convolve(y - end, np.ones(20) / 20, "same")[:-20]) > .1)
        return (out[-1] + 1) * 1e-3 if len(out) else 0
    ripple = steady.std()
    return dict(settle=settle(first, 1), over=first.max() - 1, back=settle(back, -1), ripple=ripple, dip=1 + load[:1500].max(), load=settle(load, -1),
                ok=settle(first, 1) < 2.5 and settle(back, -1) < 2.5 and settle(load, -1) < 3 and ripple < .1, P=float(line[2]), I=float(line[3]))


if __name__ == "__main__":
    first, last = map(int, a.motors.split(","))
    CASES = [("default", {}), ("tuned", dict(TUNE=1))] + [("J x %s" % x, dict(TUNE=1, WRONG=x)) for x in a.wrong.split(",") if x]
    jobs = [(n, k, i) for k in KINDS for n in [-1] + list(range(first, last)) for i in range(len(CASES))]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        out = dict(zip(jobs, ex.map(lambda j: one((j[0], j[1], CASES[j[2]][1])), jobs)))
    keys = ("settle", "over", "back", "ripple", "dip", "load")
    for k in KINDS:
        for i, (name, _) in enumerate(CASES):
            part = {j[0]: r for j, r in out.items() if j[1] == k and j[2] == i}
            good = [r for n, r in part.items() if isinstance(r, dict) and n >= 0]
            if a.show:
                for n, r in part.items():
                    print("  ", KIND[k][0], name, n, r if isinstance(r, str) else " ".join("%s %.3g" % x for x in r.items()))
            if isinstance(part[-1], dict):
                print("%-13s %-8s wheel      %s" % (KIND[k][0], name, " ".join("%s %.3f" % (q, part[-1][q]) for q in keys + ("P", "I"))))
            print("%-13s %-8s %d random, stable %d: median %s" % (KIND[k][0], name, len(good), sum(r["ok"] for r in good), " ".join("%s %.3f" % (q, np.median([r[q] for r in good])) for q in keys) if good else ""), flush=True)
