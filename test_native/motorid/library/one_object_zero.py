"""MotorCharacteriser (trial, Candas1/simplefoc-work#139): electrical zero of the sensor, found by initFOC of SimpleFOC and corrected by the measurement.
Error against the angle of the simulator, averaged on one turn of the wheel, in electrical degrees; for several frictions and alignment voltages.
  python3 test_native/motorid/library/one_object_zero.py --lib ../Arduino-FOC --sim ../arduino-foc-sim"""
import argparse
import bisect
import cmath
import csv
import math
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ""))
import run as base  # noqa: E402

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(base.HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--starts", type=int, default=4)
p.add_argument("--kinds", default="0,1,2,3")
p.add_argument("--periods", type=int, default=2)
p.add_argument("--late", type=int, default=0, help="magnetic SPI: readings of delay added")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
KIND = {0: ("HallSensor", {}), 1: ("Encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("Magnetic SPI, 1 deg off", dict(mag_ecc=.0175)),
        3: ("Magnetic I2C, 1 deg off", dict(mag_ecc=.0175, i2c_chip=1))}
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))


def run(job):
    k, (tc, align), start = job
    d = tempfile.mkdtemp(dir=tmp)
    cfg = dict(base.BOARD, loop_us=62.5 * a.periods, tsim=25, th0=1 + 2.3 * start, seed=5 + start, **KIND[k][1])
    cfg["tc"] *= tc
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            cfg.pop(q)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in cfg.items())
    subprocess.run(["%s/k%d" % (tmp, k), d + "/c.cfg", d], capture_output=True, env=dict(os.environ, ALIGN=str(align)))
    with open(d + "/serial.log") as f:
        log = [ln.split() for ln in f]
    res = next((x[1:] for x in log if x and x[0] == "result"), None)
    if not res or float(res[0]):
        return None
    with open(d + "/trace.csv") as f:
        rows = [(float(q["t"]), float(q["angle"])) for q in csv.DictReader(f)]
    t = [r[0] for r in rows]
    total, first, pp = 0, None, 15
    for x in log:
        if len(x) == 3 and x[0] == "angle":
            now = float(x[1])
            m = min(max(1, bisect.bisect(t, now)), len(t) - 1)
            true = rows[m - 1][1] + (rows[m][1] - rows[m - 1][1]) * (now - t[m - 1]) / (t[m] - t[m - 1])
            first = true if first is None else first
            if abs(true - first) < 2 * math.pi:
                total += cmath.exp(1j * (float(x[2]) - pp * true))
    left, shift = math.degrees(cmath.phase(total)), float(res[13])
    found = left + (shift if abs(shift) > 2.0 else 0)       # the measurement corrects the zero over 2 degrees
    lag = next(float(x[1]) for x in log if len(x) == 2 and x[0] == "lag")
    return found, left, lag, abs(true - first) / 2 / math.pi


for k in map(int, a.kinds.split(",")):
    e = build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/k%d" % (tmp, k), defines=dict(SENSOR_KIND=k, PERIODS=a.periods, CHECK_ZERO=1, LATE=a.late))
    if e:
        sys.exit(e[:3000])
cases = [(k, v) for k in map(int, a.kinds.split(",")) for v in ((1, 1), (.3, 1), (2, 1))]
with ThreadPoolExecutor(os.cpu_count()) as ex:
    out = list(ex.map(run, [(*c, s) for c in cases for s in range(a.starts)]))
for m, (k, (tc, align)) in enumerate(cases):
    part = [x for x in out[m * a.starts:(m + 1) * a.starts]]
    ok = [x for x in part if x]
    print("%-24s friction x %.1f, aligned at %.1f V: %d of %d  SimpleFOC %s  corrected %s  lag %s us  (turned %.1f)" % (
        KIND[k][0], tc, align, len(ok), len(part), " ".join("%+.1f" % x[0] for x in ok), " ".join("%+.1f" % x[1] for x in ok), " ".join("%.0f" % x[2] for x in ok), min((x[3] for x in ok), default=0)), flush=True)
