#!/usr/bin/env python3
"""MotorCharacteriser (trial, Candas1/simplefoc-work#139) on random motors of the simulator, with each sensor or none: errors, and how often the
true value is inside the margin given.   python3 one_object_random.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim] [--motors 0,60] [--kinds 1,4] [--periods 4]"""
import argparse
import math
import os
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(base.HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--motors", default="0,60")
p.add_argument("--kinds", default="1,4")
p.add_argument("--periods", type=int, default=4)
p.add_argument("--check", action="store_true", help="leave the check of the current sensors to initFOC (refused under about 0.09 ohm)")
p.add_argument("--show", action="store_true", help="one line per motor")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))
NAMES = ("R", "Lq", "Ld", "KV", "J", "dry", "viscous")
KIND = {0: ("Halls", {}), 1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("magnetic SPI, 1 deg off", dict(mag_ecc=.0175)), 3: ("magnetic I2C, 1 deg off", dict(mag_ecc=.0175, i2c_chip=1)), 4: ("no sensor", {})}


def motor(n):
    r = random.Random(1000 + n)
    lg = lambda x, y: x * (y / x) ** r.random()  # noqa: E731
    c = dict(base.BOARD, pp=r.choice((4, 7, 7, 11, 15, 20)), vbus=round(12 + 24 * r.random(), 1), R=lg(.03, 3))
    c["Ld"] = c["R"] * lg(5e-4, 2.5e-3)
    c["Lq"] = c["Ld"] * (1 + .3 * r.random())
    c["rds"] = c["R"] * .04
    amps = min(3 + 2 * r.random(), c["vbus"] * .12 / c["R"])
    kt = lg(.015, .5)
    full = kt * amps
    c.update(kv=60 / (2 * math.pi) / math.sqrt(3) / (kt / 1.5), J=full / lg(100, 3000), tc=full * lg(.03, .3), B=full * lg(1e-5, 3e-3), cog=full * .08 * r.random(), ncog=1,
             cs_noise=amps * .015, cbus=470e-6, isink=0, rsup=.1, th0=6.28 * r.random(), seed=n + 1, loop_us=62.5 * a.periods, tsim=60)
    env = dict(PP=c["pp"], SUPPLY=c["vbus"], LIMIT=amps / .6, ALIGN=c["R"] * amps + c["vbus"] * .018)
    return c, amps, env


def run(job):
    n, k = job
    c, amps, env = motor(n)
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            c.pop(q)
    c.update(KIND[k][1], pin_en_a=20, pin_en_b=21, pin_en_c=22)
    env.update(SKIP=int(not a.check))
    d = tempfile.mkdtemp(dir=tmp)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in c.items())
    r = subprocess.run(["%s/k%d" % (tmp, k), d + "/c.cfg", d], capture_output=True, text=True, env=dict(os.environ, **{q: str(v) for q, v in env.items()}))
    with open(d + "/serial.log") as f:
        line = next((ln.split()[1:] for ln in f if ln.startswith("result")), None)
    x = [float(q) for q in line] if line else [-1.]
    true = (c["R"] + c["rds"], c["Lq"] * 1e3, c["Ld"] * 1e3, c["kv"], c["J"], c["tc"], c["B"])
    bus = max((float(q.split(",")[1]) for q in list(open(d + "/power.csv"))[1:]), default=0) / c["vbus"] if os.path.exists(d + "/power.csv") else 0
    subprocess.run(["rm", "-rf", d])
    return n, k, x, true, bus


for k in map(int, a.kinds.split(",")):
    err = build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/k%d" % (tmp, k), defines=dict(SENSOR_KIND=k, PERIODS=a.periods, FAULTS=1))
    if err:
        sys.exit(err[:3000])
first, last = map(int, a.motors.split(","))
NUM = range(first, last)
with ThreadPoolExecutor(os.cpu_count()) as ex:
    out = list(ex.map(run, [(n, k) for k in map(int, a.kinds.split(",")) for n in NUM]))
for k in map(int, a.kinds.split(",")):
    part = [q for q in out if q[1] == k]
    ok = [q for q in part if q[2][0] == 0]
    codes = {}
    for q in part:
        codes[int(q[2][0])] = codes.get(int(q[2][0]), 0) + 1
    print("%s, %.1f us: %d of %d measured, codes %s, time %.1f s median, %.1f max" % (KIND[k][0], 62.5 * a.periods, len(ok), len(part), codes, *((lambda t: (t[len(t) // 2], t[-1]))(sorted(q[2][11] for q in ok)))))
    for v, name in enumerate(NAMES):
        gap = sorted(abs(100 * (q[2][v + 1] / q[3][v] - 1)) for q in ok)
        ratio = sorted(abs(q[2][v + 1] - q[3][v]) / max(q[2][15 + v], 1e-12) for q in ok)
        size = sorted(100 * q[2][15 + v] / (q[2][v + 1] or 1) for q in ok)
        print("  %-8s error median %.2f, 90 %% %.2f, max %.1f %%   margin median %.2f %%, holds %d of %d, error / margin 95 %% %.1f" % (name, gap[len(gap) // 2], gap[int(.9 * len(gap))], gap[-1], size[len(size) // 2], sum(z < 1 for z in ratio), len(ratio), ratio[int(.95 * len(ratio))]))
    gap = sorted(abs(100 * ((q[2][6] + q[2][7] * w) / (q[3][5] + q[3][6] * w) - 1)) for q in ok for w in (.2 * motor(q[0])[0]["kv"] * motor(q[0])[0]["vbus"] * math.pi / 30,))
    print("  friction in all, at 20 %% of the speed without load: error median %.1f, 90 %% %.1f, max %.1f %%" % (gap[len(gap) // 2], gap[int(.9 * len(gap))], gap[-1]))
    rise = sorted(q[4] for q in part); print("  bus / supply: median %.2f, 90 %% %.2f, max %.2f" % (rise[len(rise) // 2], rise[int(.9 * len(rise))], rise[-1]))
    if a.show:
        for q in part:
            c, amps, _ = motor(q[0])
            print("   %3d code %d tries %d time %.1f peak | " % (q[0], q[2][0], q[2][12] if len(q[2]) > 12 else -1, q[2][11] if len(q[2]) > 11 else -1), " ".join("%s %+.1f" % (NAMES[v], 100 * (q[2][v + 1] / q[3][v] - 1)) for v in range(7)) if q[2][0] == 0 else "", "| bus x%.2f pp %d R %.3f tau %.1f ms V %.0f" % (q[4], c["pp"], c["R"], 1e3 * c["Lq"] / c["R"], c["vbus"]), flush=True)
