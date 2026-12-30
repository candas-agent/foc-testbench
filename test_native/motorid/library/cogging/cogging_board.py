#!/usr/bin/env python3
"""The board measures its cogging in one turn (CoggingMeter.h), then compensates it: waves found, and real speed ripple without -> with, simulated 5065
(trial, Candas1/simplefoc-work#139). Same motor, cases and options as cogging_slow.py.
  python3 cogging_board.py --lib <Arduino-FOC with motor.inertia> [--sim ../arduino-foc-sim] [--speeds .5,1,2,4] [--bw 0,-1] [--cases board,...]"""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

bw = [0.]
if "--bw" in sys.argv:                                    # velocity bandwidth [Hz], 0 the fastest, -1 the default gains of the library
    i = sys.argv.index("--bw")
    bw = list(map(float, sys.argv[i + 1].split(",")))
    del sys.argv[i:i + 2]
import cogging_slow as c  # noqa: E402


def one(job):
    case, k, speed, start, b = job
    d = tempfile.mkdtemp(dir=c.tmp)
    off = max(2, 1 + 4 / speed)                           # at least 4 rad: several of all the waves
    p = dict(c.MOTOR, **c.KIND[k][1], th0=1 + 1.7 * start, seed=5 + start, tsim=10 + 2 * off)
    p.update(c.CASES[case][0])
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % q for q in p.items())
    env = dict(os.environ, SPEED=str(speed), OFF=str(off), BW=str(b), J=str(c.CASES[case][1].get("J", c.J)))
    subprocess.run(["%s/b%d" % (c.tmp, k), d + "/c.cfg", d], capture_output=True, env=env)
    line = next((ln.split()[1:] for ln in open(d + "/serial.log") if ln.startswith("result")), None)
    if not line:
        return None
    t, w, angle = np.loadtxt(d + "/trace.csv", delimiter=",", skiprows=1, usecols=(0, 1, 2)).T
    subprocess.run(["rm", "-rf", d])
    line = list(map(float, line))
    t0 = line[0] / 1e3
    speeds = [w[(t > x + 1) & (t < x + off)] for x in (t0, t0 + off)]
    waves = np.array(line[2:]).reshape(-1, 3)
    grid = np.linspace(0, 2 * np.pi, 1440, endpoint=False)
    real = sum(p[a] * np.sin(p[o] * grid + p[q]) for a, o, q in (("cog", "ncog", "cogph"), ("cog2", "ncog2", "cogph2"), ("cog3", "ncog3", "cogph3")))
    e = [np.sqrt(np.mean((sum(x[1] * np.cos(x[0] * (grid + o)) + x[2] * np.sin(x[0] * (grid + o)) for x in waves) - real) ** 2)) if len(waves) else np.nan
         for o in np.linspace(0, 2 * np.pi, 3000, endpoint=False)] if k == 1 else [np.nan]     # the zero of the sensor is not that of the model
    e = min(e) if len(waves) and k == 1 else np.nan
    return line[1], waves, e / (np.sqrt(np.mean(real ** 2)) or 1), [s.std() / speed for s in speeds], [abs(s.mean() / speed) for s in speeds], t0


if __name__ == "__main__":
    a = c.a
    objs, failed = c.build.build_library(os.path.abspath(a.lib), c.tmp, 4)
    kinds = list(map(int, a.kinds.split(",")))
    for k in kinds:
        failed = failed or c.build.build_example(os.path.abspath(a.lib), os.path.join(c.HERE, "cogging_board.ino"), objs, "%s/b%d" % (c.tmp, k), defines=dict(SENSOR_KIND=k))
    if failed:
        sys.exit(str(failed)[:3000])
    jobs = [(q, k, v, s, b) for q in a.cases.split(",") for k in kinds for b in bw for v in map(float, a.speeds.split(",")) for s in range(a.starts)]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        out = dict(zip(jobs, ex.map(one, jobs)))
    for j, r in out.items():
        if r is None:
            print(j, "no result")
            continue
        print("%-8s %-12s bw %3g  %4g rad/s  start %d  speed ripple %5.1f -> %5.1f %%  mean %.2f -> %.2f  friction %.1f mN.m  waves off by %3.0f %%: %s" % (
            j[0], c.KIND[j[1]][0], j[4], j[2], j[3], *[100 * x for x in r[3]], *r[4], 1e3 * r[0], 100 * r[2], " ".join("%d (%.1f)" % (x[0], 1e3 * np.hypot(x[1], x[2])) for x in r[1])))
