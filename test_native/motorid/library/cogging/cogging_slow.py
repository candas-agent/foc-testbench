#!/usr/bin/env python3
"""Cogging torque found by the board while the motor turns slowly (trial, Candas1/simplefoc-work#139): how much of a turn is needed, and does a
sparse fit (SINDy) find the right waves alone? Model of the 5065 of the Phoque2: 14, 28 and 12 waves per turn as measured on it, 7 pole pairs.
Error = torque left once the found waves are taken out, at the angle that the sensor gives, rms, in % of the cogging.
  python3 cogging_slow.py --lib <Arduino-FOC with tuneVelocityController()> [--sim ../arduino-foc-sim] [--speeds 2,4,8] [--starts 4] [--cases board,...]"""
import argparse
import collections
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
p.add_argument("--sim", default=os.path.join(HERE, "../../../../ext/arduino-foc-sim"), help="needs the keys cog2, cog3, cogph")
p.add_argument("--speeds", default="2,4,8", help="mechanical rad/s")
p.add_argument("--starts", type=int, default=4)
p.add_argument("--cases", default="board")
p.add_argument("--kinds", default="1,2", help="1 encoder 8192 counts, 2 magnetic, 1 deg off")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
PP, KV, J = 7, 294, 8.2e-5
KIND = {1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("magnetic SPI", dict(mag_ecc=.0175))}
MOTOR = dict({k: v for k, v in base.BOARD.items() if not k.startswith("pin_hall")}, pp=PP, vbus=12, R=.031, Ld=25e-6, Lq=25e-6, rds=.002, kv=KV, J=J,
             tc=.0162, B=2e-5, cog=.014, ncog=14, cogph=1, cog2=.0096, ncog2=28, cogph2=2.1, cog3=.0034, ncog3=12, cogph3=.4, cs_noise=.05, loop_us=125, td=.3e-6)
# (motor, what the program believes)
CASES = {"board": ({}, {}), "no12": (dict(cog3=0), {}), "weak": (dict(cog=.0028, cog2=.0019, cog3=.0007), {}), "gain": (dict(cs_gain_err=.04), {}),
         "noise": (dict(cs_noise=.15), {}), "inertia": ({}, dict(J=J * 1.1)), "none": (dict(cog=0, cog2=0, cog3=0), {})}
tmp = tempfile.mkdtemp()


def turn(job):
    """Runs the sketch: time, angle of the sensor, mean iq, real angle, each ms."""
    case, k, speed, start = job
    d = tempfile.mkdtemp(dir=tmp)
    c = dict(MOTOR, **KIND[k][1], th0=1 + 1.7 * start, seed=5 + start, tsim=8 + 2 * (.3 + 1.2 * 6.2832 / speed))
    c.update(CASES[case][0])
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % q for q in c.items())
    subprocess.run(["%s/k%d" % (tmp, k), d + "/c.cfg", d], capture_output=True, env=dict(os.environ, SPEED=str(speed), LOG=d + "/log"))
    t, th, iq = np.loadtxt(d + "/log").T
    tr = np.loadtxt(d + "/trace.csv", delimiter=",", skiprows=1, usecols=(0, 2))
    subprocess.run(["rm", "-rf", d])
    return t, th, iq, np.interp(t, tr[:, 0], np.unwrap(tr[:, 1]))


def smooth(x, k):
    return np.convolve(x, k, "valid")


def bump(speed):
    """Everything is averaged over 0.08 rad with a bump; the acceleration goes on the bump (two integrations by parts), no derivative of the angle."""
    n = int(min(30, max(5, round(40 / speed))))      # [ms]
    shape = (1 - (np.arange(-n, n + 1) / n) ** 2) ** 4 * 1e-3
    return n, shape, np.diff(np.pad(shape, 1), 2) / 1e-6      # second difference: a constant speed gives exactly 0


def waves(orders, x, m):
    return sum(x[1 + 2 * i] * np.cos(k * m) + x[2 + 2 * i] * np.sin(k * m) for i, k in enumerate(orders)) if len(orders) else 0 * m


def sindy(torque, sign, th, orders, use, shape, part=.12):
    """All the waves, then again without those smaller than `part` of the largest, until none is dropped; then the same with those
    smaller than 5 times what the noise makes. Friction in column 0."""
    column = {k: (smooth(np.cos(k * th), shape)[use], smooth(np.sin(k * th), shape)[use]) for k in orders}
    keep = list(orders)
    while True:
        m = np.array([-smooth(sign, shape)[use]] + [c for k in keep for c in column[k]]).T
        x = np.linalg.lstsq(m, torque[use], rcond=None)[0]
        size = np.hypot(x[1::2], x[2::2])
        left = [k for k, s in zip(keep, size) if s > part * size.max()]
        if len(left) == len(keep):
            noise = np.sqrt(np.mean((torque[use] - m @ x) ** 2) * np.diag(np.linalg.pinv(m.T @ m)) * len(shape) / 2)   # neighbours share the same readings
            left = [k for k, s, e in zip(keep, size, np.hypot(noise[1::2], noise[2::2])) if s > 5 * e]
        if len(left) == len(keep):
            return keep, x
        keep = left


# name, electrical turns, directions, waves proposed
WAYS = [("whole turn, both ways", 7, 2, range(1, 61)), ("whole turn, one way", 7, 1, range(1, 61)),
        ("3 electrical turns, both", 3, 2, range(7, 85, 7)), ("1 electrical turn, both", 1, 2, range(7, 85, 7)), ("1 electrical turn, one way", 1, 1, range(7, 85, 7))]


def one(job):
    case, k, speed, start = job
    t, th, iq, true = turn(job)
    motor = dict(MOTOR, **CASES[case][0])
    j = CASES[case][1].get("J", J)
    n, shape, shape2 = bump(speed)
    torque = j * smooth(th, shape2) - 1.5 * 60 / (2 * np.pi * np.sqrt(3) * KV) * smooth(iq, shape)       # = cogging - friction
    half = (t[0] + t[-1]) / 2
    sign = np.where(t < half, 1., -1.)
    at, when = th[n:-n], t[n:-n]
    forward, back = (when > t[0] + .25) & (when < half - .03), when > half + .25
    grid = np.linspace(0, 2 * np.pi, 1440, endpoint=False)
    real = sum(motor[c] * np.sin(motor[o] * grid + motor[q]) for c, o, q in (("cog", "ncog", "cogph"), ("cog2", "ncog2", "cogph2"), ("cog3", "ncog3", "cogph3")))
    s = np.array([np.ones_like(true), np.cos(true), np.sin(true)]).T                                 # what the sensor says at a real angle
    e = np.linalg.lstsq(s, th - true, rcond=None)[0]
    seen = grid + e[0] + e[1] * np.cos(grid) + e[2] * np.sin(grid)
    lo, hi = max(at[forward].min(), at[back].min()), min(at[forward].max(), at[back].max())
    res = []
    for name, turns, ways, orders in WAYS:
        span = turns * 2 * np.pi / PP
        for x0 in np.linspace(lo, hi - span, 2 if turns == 7 else 6):
            use = (forward | back if ways == 2 else forward) & (at >= x0) & (at <= x0 + span)
            keep, x = sindy(torque, sign, th, orders, use, shape)
            left = np.sqrt(np.mean((waves(keep, x, seen) - real) ** 2)) / (np.sqrt(np.mean(real ** 2)) or 1)
            res.append((name, left, tuple(keep), use.sum() * 1e-3, x[0], np.hypot(x[1::2], x[2::2]).max(initial=0)))
    return res


if __name__ == "__main__":
    objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
    kinds = list(map(int, a.kinds.split(",")))
    for k in kinds:
        failed = failed or build.build_example(os.path.abspath(a.lib), os.path.join(HERE, "cogging_slow.ino"), objs, "%s/k%d" % (tmp, k), defines=dict(SENSOR_KIND=k))
    if failed:
        sys.exit(str(failed)[:3000])
    jobs = [(c, k, v, s) for c in a.cases.split(",") for k in kinds for v in map(float, a.speeds.split(",")) for s in range(a.starts)]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        out = dict(zip(jobs, ex.map(one, jobs)))
    for c, k, v in dict.fromkeys(j[:3] for j in jobs):
        print("%s, %s, %g rad/s" % (c, KIND[k][0], v))
        for name, *_ in WAYS:
            r = [x for j in jobs if j[:3] == (c, k, v) for x in out[j] if x[0] == name]
            e = [100 * x[1] for x in r]
            found = collections.Counter(x[2] for x in r).most_common(2)
            print("   %-27s %4.1f s  error %3.0f %%, worst %3.0f   dry %.1f mN.m  largest wave %.1f mN.m  waves %s" % (
                name, np.median([x[3] for x in r]), np.median(e), max(e), 1e3 * np.median([x[4] for x in r]), 1e3 * np.median([x[5] for x in r]),
                ", ".join("%s: %d/%d" % (" ".join(map(str, w)) if len(w) < 9 else "%d waves" % len(w), q, len(r)) for w, q in found)))
