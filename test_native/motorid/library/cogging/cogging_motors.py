#!/usr/bin/env python3
"""Cogging measured by the board (CoggingMeter.h), then compensated, on other motors than the 5065, and while holding positions (trial,
Candas1/simplefoc-work#139). Cogging sizes are assumptions (about 5-10 % of the torque), the waves are those of the slots and poles.
  python3 cogging_motors.py --lib <Arduino-FOC with motor.inertia> [--sim ../arduino-foc-sim] [--motors gimbal,wheel] [--waves 48,96] [--hold .1] [--speeds 1,4]"""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np


def option(name, usual):
    if name not in sys.argv:
        return usual
    i = sys.argv.index(name)
    v = sys.argv[i + 1]
    del sys.argv[i:i + 2]
    return v


names, waves, hold = option("--motors", "5065,gimbal,drone,robot,wheel").split(","), option("--waves", "48,96").split(","), option("--hold", "")
measure = option("--measure", "8")
import cogging_board as b  # noqa: E402
c = b.c


# model, current limit [A]
MOTORS = {
    "5065": (dict(pp=7, vbus=12, R=.031, Ld=25e-6, Lq=25e-6, rds=.002, kv=294, J=8.2e-5, tc=.0162, B=2e-5, cs_noise=.05), 5, ((.014, 14, 1), (.0096, 28, 2.1), (.0034, 12, .4))),
    "gimbal": (dict(pp=7, vbus=12, R=5.6, Ld=2.2e-3, Lq=2.6e-3, rds=.05, kv=100, J=3e-5, tc=.002, B=1e-5, cs_noise=.005), 1, ((.003, 84, 1), (.0015, 14, 2.1), (.001, 12, .4))),
    "drone": (dict(pp=7, vbus=12, R=.06, Ld=20e-6, Lq=22e-6, rds=.003, kv=920, J=8e-6, tc=.002, B=1e-6, cs_noise=.05), 5, ((.003, 84, 1), (.0015, 14, 2.1), (.0008, 12, .4))),
    "robot": (dict(pp=21, vbus=24, R=.19, Ld=57e-6, Lq=60e-6, rds=.004, kv=100, J=5e-5, tc=.01, B=2e-5, cs_noise=.05), 5, ((.012, 36, 1), (.008, 42, 2.1), (.003, 252, .4))),
    "wheel": (dict(pp=15, vbus=26, R=.155, Ld=.358e-3, Lq=.43e-3, rds=.012, kv=17.17, J=5.5e-3, tc=.17, B=3e-3, cs_noise=.085), 5, ((.05, 30, 1), (.03, 27, 2.1), (.03, 270, .4))),
}


def hold_one(job):
    k, start = job
    d = tempfile.mkdtemp(dir=c.tmp)
    p = dict(c.MOTOR, **c.KIND[k][1], th0=1 + 1.7 * start, seed=5 + start, tsim=45)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % q for q in p.items())
    subprocess.run(["%s/b%d" % (c.tmp, k), d + "/c.cfg", d], capture_output=True, env=dict(os.environ, HOLD=hold, J=str(c.J)))
    x = np.array([list(map(float, ln.split()[1:])) for ln in open(d + "/serial.log") if ln.startswith("hold")])
    subprocess.run(["rm", "-rf", d])
    return x


base = dict(c.MOTOR)
objs, failed = c.build.build_library(os.path.abspath(c.a.lib), c.tmp, 4)
kinds = list(map(int, c.a.kinds.split(",")))
for w in waves:
    for k in kinds:
        failed = failed or c.build.build_example(os.path.abspath(c.a.lib), os.path.join(c.HERE, "cogging_board.ino"), objs, "%s/b%d" % (c.tmp, k), defines=dict(SENSOR_KIND=k, COGGING_WAVES=w))
    if failed:
        sys.exit(str(failed)[:3000])
    for name in names:
        m, amps, cog = MOTORS[name]
        c.MOTOR.clear()
        c.MOTOR.update(base, **m, **{a: v for x, e in zip(cog, ("", "2", "3")) for a, v in zip(("cog" + e, "ncog" + e, "cogph" + e), x)})
        c.J = m["J"]
        os.environ.update(PP=str(m["pp"]), KV=str(m["kv"]), SUPPLY=str(m["vbus"]), R=str(m["R"]), L=str(m["Lq"]), LIMIT=str(amps), MEASURE=measure,
                          ALIGN=str(min(m["vbus"] * .4, .4 * amps * m["R"] + m["vbus"] * .02)), CBW=os.environ.get("CBW", "200"))
        with ThreadPoolExecutor(os.cpu_count()) as ex:
            if hold:
                for k in kinds:
                    x = np.concatenate([q for q in ex.map(hold_one, [(k, s) for s in range(c.a.starts)]) if len(q)] or [np.zeros((0, 5))])
                    for on in (0, 1):
                        y = x[x[:, 0] == on][:, 1:]
                        if len(y):
                            print("%-7s %-12s waves %s  hold, compensation %-3s: %3d positions, 60 ms after the step off by up to %6.1f mrad (median %.1f), at rest %.2f mrad, |iq| %.3f A, speed %.3f rad/s" % (
                                name, c.KIND[k][0], w, ("off", "on")[on], len(y), y[:, 0].max(), np.median(y[:, 0]), np.median(y[:, 1]), y[:, 2].mean(), y[:, 3].mean()), flush=True)
                continue
            jobs = [("board", k, v, s, 0.) for k in kinds for v in map(float, c.a.speeds.split(",")) for s in range(c.a.starts)]
            res = list(zip(jobs, ex.map(b.one, jobs)))
        for k in kinds:
            for v in map(float, c.a.speeds.split(",")):
                r = [q for j, q in res if j[1] == k and j[2] == v]
                ok = [q for q in r if q]
                if not ok:
                    print(name, c.KIND[k][0], "no result")
                    continue
                print("%-7s %-12s waves %s %4g rad/s: speed ripple %5.1f -> %5.1f %%  waves off by %3.0f %%  found %s  (%d of %d)" % (
                    name, c.KIND[k][0], w, v, *[100 * np.median([q[3][i] for q in ok]) for i in (0, 1)], 100 * np.median([q[2] for q in ok]),
                    " ".join("%d (%.1f)" % (x[0], 1e3 * np.hypot(x[1], x[2])) for x in ok[0][1]), len(ok), len(r)), flush=True)
