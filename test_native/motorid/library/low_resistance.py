#!/usr/bin/env python3
"""MotorCharacteriser (trial, Candas1/simplefoc-work#139) on motors of 0.015 to 0.06 ohm and on the 5065 of the bench (Phoque2), with several
current limits. The noise of the current sensors stays the same whatever the current, as on a board.
  python3 low_resistance.py --lib ../Arduino-FOC --sim ../arduino-foc-sim [--amps 5,10,20] [--motors 0,30] [--starts 8] [--kinds 1,4] [--periods 2] [--show]"""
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
p.add_argument("--amps", default="5,10,20", help="current limits; the test uses 60 %%")
p.add_argument("--motors", default="0,30", help="random motors, first and last")
p.add_argument("--starts", type=int, default=8, help="runs of the 5065")
p.add_argument("--kinds", default="1,4", help="0 Halls, 1 encoder, 2 magnetic SPI, 4 no sensor")
p.add_argument("--periods", default="2")
p.add_argument("--set", default="", help="simulator settings changed, e.g. cog=0,td=0")
p.add_argument("--only", default="", help="random motors by number, e.g. 3,9")
p.add_argument("--show", action="store_true")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))
ints = lambda s: list(map(int, s.split(",")))  # noqa: E731
NAMES = ("R", "Lq", "Ld", "KV", "J")
WHY = ("measured", "not ready", "overcurrent", "no current", "bad fit", "not followed", "halves differ", "too slow", "sense wrong", "rotor turns", "sensor differs")
KIND = {0: ("Halls", {}), 1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("SPI", dict(mag_ecc=.0175)), 4: ("no sensor", {})}
# LCR, back-EMF and coast of the bench motor (docs/test-log.md, 2026-12-21 and after); cogging measured on the Phoque2
B5065 = dict(pp=7, vbus=12, R=.031, Ld=11e-6, Lq=16.5e-6, rds=.002, kv=294, J=8.2e-5, tc=.0162, B=2e-5, cog=.014, ncog=14)


def motor(name):
    if name[0] == "5065":
        c = dict(base.BOARD, **B5065)
        c.update(th0=.8 * name[1], seed=name[1] + 1)
    else:
        r = random.Random(5000 + name[1])
        lg = lambda x, y: x * (y / x) ** r.random()  # noqa: E731
        c = dict(base.BOARD, pp=r.choice((4, 7, 7, 11, 15, 20)), vbus=round(12 + 24 * r.random(), 1), R=lg(.015, .06))
        c["Ld"] = c["R"] * lg(3e-4, 2e-3)
        c["Lq"] = c["Ld"] * (1 + .5 * r.random())
        c["rds"] = .002
        full = lg(.015, .15) * 4  # torque at 4 A
        c.update(kv=60 / (2 * math.pi) / math.sqrt(3) / (full / 4 / 1.5), J=full / lg(100, 3000), tc=full * lg(.03, .3), B=full * lg(1e-5, 3e-3),
                 cog=full * .08 * r.random(), ncog=1, th0=6.28 * r.random(), seed=name[1] + 1)
    return dict(c, **dict(dict(cs_noise=.05, cbus=470e-6, isink=0, rsup=.1), **{q.split("=")[0]: float(q.split("=")[1]) for q in a.set.split(",") if q}))


def run(job):
    name, k, amps, periods = job
    c = motor(name)
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            c.pop(q)
    c.update(KIND[k][1], pin_en_a=20, pin_en_b=21, pin_en_c=22, loop_us=62.5 * periods, tsim=60)
    env = dict(PP=c["pp"], SUPPLY=c["vbus"], LIMIT=amps, SKIP=1, ALIGN=(c["R"] + c["rds"]) * amps * .6 + c["vbus"] * .018)
    d = tempfile.mkdtemp(dir=tmp)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in c.items())
    subprocess.run(["%s/k%d_%d" % (tmp, k, periods), d + "/c.cfg", d], capture_output=True, env=dict(os.environ, **{q: str(v) for q, v in env.items()}))
    x, peak, bus = [-1.] * 30, 0, 0
    with open(d + "/serial.log") as f:
        for ln in f:
            if ln.startswith("result"):
                x = list(map(float, ln.split()[1:]))
    with open(d + "/trace.csv") as f:
        head = next(f).strip().split(",")
        at = [head.index(q) for q in ("ia", "ib", "ic")]
        for ln in f:
            q = ln.split(",")
            peak = max(peak, *(abs(float(q[i])) for i in at))
    if os.path.exists(d + "/power.csv"):
        with open(d + "/power.csv") as f:
            next(f)
            bus = max((float(q.split(",")[1]) for q in f), default=0) / c["vbus"]
    subprocess.run(["rm", "-rf", d])
    true = (c["R"] + c["rds"], c["Lq"] * 1e3, c["Ld"] * 1e3, c["kv"], c["J"])
    w = .2 * c["kv"] * c["vbus"] * math.pi / 30
    gaps = [100 * (x[v + 1] / true[v] - 1) for v in range(5)] + [100 * ((x[6] + x[7] * w) / (c["tc"] + c["B"] * w) - 1)]
    holds = [abs(x[v + 1] - true[v]) < x[15 + v] for v in range(5)]
    return job, x, gaps, peak, bus, holds


for k in ints(a.kinds):
    for n in ints(a.periods):
        err = build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/k%d_%d" % (tmp, k, n), defines=dict(SENSOR_KIND=k, PERIODS=n, FAULTS=1))
        if err:
            sys.exit(err[:3000])
first, last = ints(a.motors)
SETS = (("5065", [("5065", s) for s in range(a.starts)]), ("random", [("random", s) for s in (ints(a.only) if a.only else range(first, last))]))
for n in ints(a.periods):
    for k in ints(a.kinds):
        for title, names in SETS:
            for amps in ints(a.amps):
                with ThreadPoolExecutor(os.cpu_count()) as ex:
                    out = list(ex.map(run, [(m, k, amps, n) for m in names]))
                if not out:
                    continue
                ok, codes = [q for q in out if q[1][0] == 0], {}
                for q in out:
                    if q[1][0]:
                        why = WHY[int(q[1][0])] if q[1][0] > 0 else "no end"
                        codes[why] = codes.get(why, 0) + 1
                err = "  ".join("%s %.1f/%.1f/%.1f" % ((v,) + (lambda g: (g[len(g) // 2], g[int(.9 * len(g))], g[-1]))(sorted(abs(q[2][i]) for q in ok))) for i, v in enumerate(NAMES + ("friction",))) if ok else ""
                margin = "/".join(str(sum(q[5][v] for q in ok)) for v in range(5))
                print("%-7s %-9s %5.1f us limit %2d A: %2d of %2d  %s  | %s | margins %s | peak x%.2f, bus x%.2f" % (
                    title, KIND[k][0], 62.5 * n, amps, len(ok), len(out), err, codes or "", margin, max(q[3] for q in out) / amps, max(q[4] for q in out)), flush=True)
                if a.show:
                    for q in out:
                        c = motor(q[0][0])
                        print("   %3d %-13s tries %d  %s | R %.3f Lq %.0f uH flux %.1f mWb pp %d V %.0f peak %.1f bus x%.2f" % (q[0][0][1], WHY[int(q[1][0])], q[1][12], " ".join("%+.1f" % g for g in q[2]) if q[1][0] == 0 else "",
                              c["R"], c["Lq"] * 1e6, 1e3 * 60 / (2 * math.pi * math.sqrt(3) * c["kv"] * c["pp"]), c["pp"], c["vbus"], q[3], q[4]), flush=True)
