#!/usr/bin/env python3
"""MotorCharacteriser (trial, Candas1/simplefoc-work#139): one object, the sensor of SimpleFOC or none, on the simulated board of
Arduino-FOC-sim (F103 board and its wheel). One line per sensor and per time between two steps, worst of a few start angles.
  python3 test_native/motorid/library/one_object.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim]"""
import argparse
import csv
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(base.HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--starts", type=int, default=4)
p.add_argument("--steps", default="1,2,4,8")
p.add_argument("--define", default="", help="NAME=value,...")
p.add_argument("--kinds", default="0,1,2,3,4")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
KIND = {0: ("HallSensor", {}), 1: ("Encoder, 8192 counts", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)),
        2: ("MagneticSensorSPI, 1 deg off", dict(mag_ecc=.0175)), 3: ("MagneticSensorI2C 400 kHz, 1 deg off", dict(mag_ecc=.0175, i2c_chip=1)), 4: ("no sensor", {})}
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))
cases = [(k, n) for k in map(int, a.kinds.split(",")) for n in map(int, a.steps.split(","))]


def make(c):
    return build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/k%d_%d" % (tmp, *c), defines=dict(dict(q.split("=") for q in a.define.split(",") if q), SENSOR_KIND=c[0], PERIODS=c[1]))


def run(job):
    (k, n), start = job
    d = tempfile.mkdtemp(dir=tmp)
    cfg = dict(base.BOARD, loop_us=62.5 * n, tsim=45, th0=1 + 2.3 * start, seed=5 + start, **KIND[k][1])
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            cfg.pop(q)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in cfg.items())
    r = subprocess.run(["%s/k%d_%d" % (tmp, k, n), d + "/c.cfg", d], capture_output=True, text=True)
    with open(d + "/serial.log") as f:
        line = next((ln.split()[1:] for ln in f if ln.startswith("result")), None)
    with open(d + "/trace.csv") as f:
        peak = max((abs(float(q[i])) for q in csv.DictReader(f) if q["en"] == "1" for i in ("ia", "ib", "ic")), default=0)
    return ([float(x) for x in line], peak) if line else (None, r.stderr[-200:])


with ThreadPoolExecutor(os.cpu_count()) as ex:
    for err in ex.map(make, cases):
        if err:
            sys.exit(err[:3000])
    b = base.BOARD
    true = (b["R"] + b["rds"], b["Lq"] * 1e3, b["Ld"] * 1e3, b["kv"], b["J"], b["tc"], b["B"])
    out = list(ex.map(run, [(c, s) for c in cases for s in range(a.starts)]))
for m, (k, n) in enumerate(cases):
    part = out[m * a.starts:(m + 1) * a.starts]
    ok = [x for x in part if x[0] and x[0][0] == 0]
    text = "%-38s %5.1f us  %d/%d" % (KIND[k][0], 62.5 * n, len(ok), len(part))
    bad = [x[0][0] if x[0] else "no result " + str(x[1]) for x in part if x not in ok]
    if bad:
        text += " codes %s" % bad
    if ok:
        worst = [max((100 * (x[0][q + 1] / true[q] - 1) for x in ok), key=abs) for q in range(7)]
        rub = max((100 * ((x[0][6] + x[0][7] * 7) / (true[5] + true[6] * 7) - 1) for x in ok), key=abs)
        text += "  R %+.1f Lq %+.1f Ld %+.1f KV %+.1f J %+.1f dry %+.1f viscous %+.0f friction at 7 rad/s %+.1f %%" % (*worst, rub)
        text += "  dead %.2f V knee %.2f A, held %.1f s, all %.1f s, tries %d, peak %.1f A, zero %s" % (ok[0][0][8], ok[0][0][9], *(max(x[0][q] for x in ok) for q in (10, 11, 12)), max(x[1] for x in ok), " ".join("%.0f" % x[0][13] for x in ok))
        inside = [sum(abs(x[0][q + 1] - true[q]) < x[0][m_] for x in ok) for q, m_ in ((0, 15), (1, 16), (2, 17), (3, 18), (4, 19), (5, 20), (6, 21))]
        text += ", inside the margin: %s of %d" % (" ".join(map(str, inside)), len(ok))
    print(text, flush=True)
