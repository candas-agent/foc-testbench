#!/usr/bin/env python3
"""
Angle between the hall edges (lib/testbench/src/hall_angle.h, SV10..12) on the model of the F103 6427 board (no board): what a perfect
angle or velocity would bring, mechanical observer, flux observer corrected by the halls, against what exists.

  OBJTAG=ang EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL" ./build.sh <Arduino-FOC 5cfdabf> <drivers 1f67e02> f103
  ./hall_angle.py [--test run|start|reverse] [--cases a;b] [--speeds 0.5,1,2] [--pi 0.2/0.3,0.4/1] [--seeds 2] [--all CMD ...] [key=value model...]

run: 2 s to settle after the start, 4 s measured, load step, 1.5 s. Mean over both directions and the seeds: sd of the true speed
(worst run), sd of the true iq, angle error [deg el.] rms and 95 %, speed drop at the load step (worst), share of the time under
10 % of the target before / after the load step, runs stopped by a protection.
Cases "class": HallFusionSensor of the drivers library (ST6, SF<index>,<value>), to build with the drivers branch that holds it
(candas-agent/Arduino-FOC-drivers claude/project-thread-v0i15w, 2f37b96).
start: from rest at 6 rotor angles, time to reach 80 % of the target and largest speed. reverse: w to -w, the same.
"""
import argparse
import os
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
COLS = (0, 1, 11, 12, 17, 18, 19)  # t, enabled, velocity, sensor_angle, true_iq, true_w, true_angle
CASES = {"SmoothingSensor": ["ST0", "MVF0.01"], "SV2": ["SV2", "MVF0.01"], "SV5": ["SV5", "MVF0.01"], "filter 30": ["SV7", "SQ30,1", "MVF0"],
         "filter 50": ["SV7", "SQ50,1", "MVF0"],
         "true angle": ["SV10", "SM1,0", "MVF0.01"], "true velocity": ["SV10", "SM0,0", "MVF0"], "true both": ["SV10", "MVF0"],
         "mechanical": ["SV11", "MVF0"], "flux": ["SV12", "SM20,0", "SM12,90", "MVF0"], "flux + torque": ["SV12", "MVF0"],
         "class": ["ST6", "MVF0"], "class + torque": ["ST6", "SF0,0.0057", "MVF0"]}  # HallFusionSensor of the drivers library


def sim(o, cmds, tail, w, pi, seed, params):
    fd, tr = tempfile.mkstemp(suffix=".csv")
    os.close(fd)
    sc = ["ME0", "XH0", "XS0", "XT0", "ST2", "MT2", "MC1", "MLC3", "MLU12", "D0.367", "DT0.277", *cmds, *o.all, f"MVP{pi[0]}", f"MVI{pi[1]}", f"M{w}"]
    sc = [y for x in sc for y in x.split("/")] if any("/" in x for x in cmds) else sc  # "SA/@6": several commands in one
    sc += [x.replace("TRACE", f"trace {tr} 2") for x in tail] + ["trace off", "ME0", "quit"]
    subprocess.run([o.fw, "stamp=0", "echo=0", f"seed={seed}", *params, *o.params], input="\n".join(sc) + "\n", capture_output=True, text=True, check=True)
    r = np.loadtxt(tr, delimiter=",", skiprows=1, usecols=COLS)
    os.remove(tr)
    return r


def run(o, cmds, w, pi, seed):
    r = sim(o, cmds, ["ME1", "@2", "TRACE", "@4", f"set tl={o.load * np.sign(w):g}", "@1.5"], w, pi, seed, [])
    b = r[:, 0] - r[0, 0] < 4
    v, a = r[:, 5] * np.sign(w), abs(w)
    e = np.degrees(np.angle(np.exp(1j * (r[b, 3] - r[b, 6]))))
    return v[b].std(), r[b, 4].std(), np.sqrt(np.mean(e ** 2)), np.percentile(abs(e), 95), (a - v[~b]).max(), np.mean(v[b] < .1 * a), np.mean(v[~b] < .1 * a), r[:, 1].min() < 1, v[b].mean() / a


def move(o, cmds, w, pi, seed):
    if o.test == "start":
        r = sim(o, cmds, ["ME1", "TRACE", "@3"], w, pi, seed, [f"th0={20 + 60 * seed + 10 * seed}"])
    else:
        r = sim(o, cmds, ["ME1", "@2", "TRACE", f"M{-w}", "@3"], w, pi, seed, [])
        w = -w
    t, v = r[:, 0] - r[0, 0], r[:, 5] * np.sign(w)
    ok = np.nonzero(v > .8 * abs(w))[0]
    return t[ok[0]] if len(ok) else 3.0, v.max() / abs(w), -v.min() if o.test == "start" else 0, v[t > 2].std(), r[:, 1].min() < 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--test", default="run", choices=["run", "start", "reverse"])
    p.add_argument("--fw", default=os.path.join(HERE, "simfw_f103_ang"))
    p.add_argument("--cases", help="names separated by ;  a name may be followed by commands: 'flux|SM12,80'")
    p.add_argument("--speeds", default="0.5,1,2")
    p.add_argument("--pi", default="0.4/1")
    p.add_argument("--seeds", type=int, default=2)
    p.add_argument("--first", type=int, default=1, help="first seed (1: used for the tuning)")
    p.add_argument("--load", type=float, default=0.3, help="load step [Nm]")
    p.add_argument("--all", nargs="*", default=[], help="commands added to every case")
    p.add_argument("params", nargs="*")
    o = p.parse_intermixed_args()
    names = o.cases.split(";") if o.cases else list(CASES)
    cmds = {n: CASES[n.split("|")[0]] + n.split("|")[1:] for n in names}
    speeds, pis = [float(x) for x in o.speeds.split(",")], [x.split("/") for x in o.pi.split(",")]
    jobs = [(c, d * w, tuple(g), s) for w in speeds for g in pis for c in names for d in (1, -1) for s in range(o.first, o.first + o.seeds)]
    f = run if o.test == "run" else move
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        res = dict(zip(jobs, ex.map(lambda j: f(o, cmds[j[0]], *j[1:]), jobs)))
    print("rad/s PI       case                 " + ("speed sd (worst) | iq sd | angle rms / 95 % | drop | stopped, after the step | cut | mean" if o.test == "run"
          else "time to 80 % mean (worst) | peak / target | back [rad/s] | sd at the end | cut"))
    for w in speeds:
        for g in pis:
            for c in names:
                x = np.array([res[(c, d * w, tuple(g), s)] for d in (1, -1) for s in range(o.first, o.first + o.seeds)], float)
                m, k = x.mean(0), x.max(0)
                if o.test == "run":
                    t = f"{m[0]:.3f} ({k[0]:.3f}) | {m[1]:.3f} | {m[2]:4.1f} / {m[3]:4.1f} | {k[4]:.2f} | {100 * m[5]:3.0f} % {100 * m[6]:3.0f} % | {int(x[:, 7].sum())}/{len(x)} | {m[8]:.2f}"
                else:
                    t = f"{m[0]:.3f} ({k[0]:.3f}) | {k[1]:.2f} | {k[2]:.2f} | {m[3]:.3f} | {int(x[:, 4].sum())}/{len(x)}"
                print(f"{w:4g}  {'/'.join(g):7s}  {c:20s} {t}")


if __name__ == "__main__":
    main()
