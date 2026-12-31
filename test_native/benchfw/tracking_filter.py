#!/usr/bin/env python3
"""
Angle tracking filter (lib/testbench/src/tracking_filter.h, after Jarzebowicz et al., doi 10.5755/j01.eie.22.5.16341) on the model of
the F103 6427 board (no board): velocity control with each way to get the velocity, then a load step.

  OBJTAG=track EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL" ./build.sh <Arduino-FOC 5cfdabf> <drivers 1f67e02> f103
  ./tracking_filter.py halls [--speeds 0.5,1,2] [--pi 0.2/0.3,0.4/1,0.6/3] [--seeds 2] [key=value model parameters...]
  ./tracking_filter.py observer [--speeds 5,10,20] ...

halls: the halls drive the motor; SmoothingSensor, hall table (SV2 last sector, SV5 observer), filter on the 60 deg steps of the
halls (SV7, SQ<bandwidth>,<damping>). observer: the MXLEMMING observer drives the motor (DO2), or the filter behind it (DO3, DQ).
Mean over both directions and the seeds: sd of the true speed (worst run), sd of the true iq, largest speed drop after the load
step, share of the time under 10 % of the target, runs stopped by a protection (after which the other columns mean nothing).
"""
import argparse
import os
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
COLS = (0, 1, 17, 18)  # t, enabled, true_iq, true_w
HALLS = {"SmoothingSensor Tf 10 ms": ["ST0", "MVF0.01"], "SmoothingSensor Tf 40 ms": ["ST0", "MVF0.04"],
         "SV2 Tf 10 ms": ["SV2", "MVF0.01"], "SV5 Tf 10 ms": ["SV5", "MVF0.01"],
         **{f"filter {b}": ["SV7", f"SQ{b},1", "MVF0"] for b in (30, 50, 75)}}
OBSERVER = {"observer Tf 10 ms": ["DO2", "MVF0.01"], "observer Tf 20 ms": ["DO2", "MVF0.02"],
            **{f"filter {b}, damping {z}": ["DO3", f"DQ{b},{z}", "MVF0"] for b, z in ((50, .5), (100, .5), (50, 1), (100, 1), (200, 1))}}


def run(fw, what, cmds, w, pi, seed, load, params):
    fd, tr = tempfile.mkstemp(suffix=".csv")
    os.close(fd)
    gains = [f"MVP{pi[0]}", f"MVI{pi[1]}"]
    sc = ["ME0", "XH0", "XS0", "XT0", "ST2", "MT2", "MC1", "MLC3", "MLU12", "D0.367", "DT0.277", f"M{w}"]
    if what == "halls":
        sc += cmds + gains + ["ME1", "@3"]
    else:  # started on the halls, then the observer takes over
        sc += ["DO1", "SV5", "MVP0.2", "MVI0.3", "MVF0.01", "ME1", "@3"] + cmds + gains + ["@3"]
    sc += [f"trace {tr} 2", "@4", f"set tl={load * np.sign(w):g}", "@1.5", "trace off", "ME0", "quit"]
    subprocess.run([fw, "stamp=0", "echo=0", f"seed={seed}", *params], input="\n".join(sc) + "\n", capture_output=True, text=True, check=True)
    r = np.loadtxt(tr, delimiter=",", skiprows=1, usecols=COLS)
    os.remove(tr)
    before = r[:, 0] - r[0, 0] < 4
    v, a = r[:, 3] * np.sign(w), abs(w)
    return v[before].std(), r[before, 2].std(), (a - v[~before]).max(), np.mean(v[before] < 0.1 * a), r[:, 1].min() < 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["halls", "observer"])
    p.add_argument("--fw", default=os.path.join(HERE, "simfw_f103_track"))
    p.add_argument("--speeds")
    p.add_argument("--pi", default="0.2/0.3,0.4/1,0.6/3")
    p.add_argument("--seeds", type=int, default=2)
    p.add_argument("--load", type=float, default=0.3, help="load step [Nm]")
    p.add_argument("params", nargs="*")
    o = p.parse_args()
    cases = HALLS if o.what == "halls" else OBSERVER
    speeds = [float(x) for x in (o.speeds or ("0.5,1,2" if o.what == "halls" else "5,10,20")).split(",")]
    pis = [tuple(x.split("/")) for x in o.pi.split(",")]
    jobs = [(c, d * w, pi, s) for w in speeds for pi in pis for c in cases for d in (1, -1) for s in range(1, o.seeds + 1)]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        res = dict(zip(jobs, ex.map(lambda j: run(o.fw, o.what, cases[j[0]], j[1], j[2], j[3], o.load, o.params), jobs)))
    print("rad/s  PI       case                      speed sd (worst) | iq sd | drop | stopped | protection")
    for w in speeds:
        for pi in pis:
            for c in cases:
                x = np.array([res[(c, d * w, pi, s)] for d in (1, -1) for s in range(1, o.seeds + 1)], float)
                print(f"{w:5g}  {'/'.join(pi):7s}  {c:25s} {x[:, 0].mean():.3f} ({x[:, 0].max():.3f}) | {x[:, 1].mean():.3f} | "
                      f"{x[:, 2].max():.2f} | {100 * x[:, 3].mean():3.0f} % | {int(x[:, 4].sum())}/{len(x)}")


if __name__ == "__main__":
    main()
