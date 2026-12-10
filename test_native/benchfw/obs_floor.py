#!/usr/bin/env python3
"""
Low speed limit of the MXLEMMING observer on the model (no board). The motor runs in closed loop velocity on the halls
(soft PI MVP0.2 MVI0.3), the observer runs in parallel (DO1, passive: it does not drive the FOC); its angle is compared
with the true rotor angle at each speed. Error sources switched one at a time: current noise, inverter dead time and
its compensation, resistance known to the observer (firmware PHASE_RESISTANCE 0.1664 vs model 0.48), current offsets,
load. XV<Ud>,<i0> (virtual bench only) gives the observer the voltage really applied (commutation loss removed).
  python3 obs_floor.py [--bin simfw] [--speeds 0.5 1 2 3 5 8] [--cases ideal today ...]
Per case and speed: bias (circular mean) and spread (circular sd) of the angle error [deg el.], p95 of |error - ref|
(ref: bias of the ideal case at the highest speed, the frame offset between the observer and the model). Floor: lowest
speed from which p95 stays below --limit (30 deg el.: ~87 % of the torque).
"""
import argparse
import os
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
IDEAL_INV = ["tsw=-0.834e-6", "coss=0"]  # gd32f130: no commutation loss (DEAD_ZONE 0.834 us cancelled)
GOOD = ["tsw=-0.53e-6", "coss=0.5e-9", "noise=0.02"]
COMP = ["D0.72", "DT0.09"]                # values found by tools/charac_run.py on this model (2026-12-10)
CASES = {
    # name: (model parameters, firmware commands)
    "ideal": (IDEAL_INV + ["noise=0"], ["D0", "MR0.48"]),
    "today": ([], []),                                    # model as calibrated, firmware as built (R 0.1664, no comp)
    "R": ([], ["MR0.48"]),
    "R+comp": ([], ["MR0.48"] + COMP),
    "R+comp-noise": (["noise=0"], ["MR0.48"] + COMP),
    "R+comp+offs": (["offa=0.03", "offb=-0.02"], ["MR0.48"] + COMP),
    "R+10%+comp": ([], ["MR0.53"] + COMP),
    "R-ideal-inv": (IDEAL_INV, ["MR0.48", "D0"]),         # dead time gone entirely: noise and R only
    "R+comp-th0.2": ([], ["MR0.48", "D0.72", "DT0.2"]),
    "R+comp-th0.24": ([], ["MR0.48", "D0.72", "DT0.24"]),  # best linear ramp for the physical loss: 2.6 x i0
    # physical loss shape (knee 0.09 A): only with a library built with the experiment (DT < 0), e.g. simfw_shape
    "R+comp-shape": ([], ["MR0.48", "D0.72", "DT-0.09"]),
    "L:R+comp-shape": (["tl=0.3"], ["MR0.48", "D0.72", "DT-0.09"]),
    "L:R+comp-th0.24": (["tl=0.3"], ["MR0.48", "D0.72", "DT0.24"]),
    # MESC style (MESCpwm.c DEADTIME_COMP): PWM step by hard current sign, observer sees the uncompensated command
    "R+comp-hardsign": ([], ["MR0.48", "D0.72", "DT0.001"]),
    "L:R+comp-hardsign": (["tl=0.3"], ["MR0.48", "D0.72", "DT0.001"]),
    "R+comp-th0.3": ([], ["MR0.48", "D0.72", "DT0.3"]),
    "R+comp-th0.5": ([], ["MR0.48", "D0.72", "DT0.5"]),
    "R+half-comp": ([], ["MR0.48", "D0.36", "DT0.09"]),
    # observer fed with the voltage really applied: + library compensation - commutation loss (XV, virtual bench only)
    "R+XV": ([], ["MR0.48", "XV0.72,0.09"]),
    "R+comp+XV": ([], ["MR0.48", "D0.72", "DT0.2", "XV0.72,0.09"]),
    "today+XV": ([], ["XV0.72,0.09"]),                    # observer R still 0.1664
    "R+XV-Ud15%": ([], ["MR0.48", "XV0.61,0.09"]),
    "R+XV+Ud15%": ([], ["MR0.48", "XV0.83,0.09"]),
    "R+XV-i0x2": ([], ["MR0.48", "XV0.72,0.18"]),
    "R+XV+offs": (["offa=0.03", "offb=-0.02"], ["MR0.48", "XV0.72,0.09"]),
    "R+10%+XV": ([], ["MR0.53", "XV0.72,0.09"]),
    # VESC style (update_valpha_vbeta, foc_dt_us): observer voltage only, hard sign of the currents, no knee
    "R+XV-hardsign": ([], ["MR0.48", "XV0.72,0.001"]),
    "L:R+XV-hardsign": (["tl=0.3"], ["MR0.48", "XV0.72,0.001"]),
    # "good board" (see dt_shape.py GOOD: dead time 0.3 us, 0.5 nF, noise 0.02 A; Ud 0.135 V, i0 0.042 A)
    **{p + k: (l + GOOD, c) for p, l in (("G:", []), ("GL:", ["tl=0.3"])) for k, c in {
        "none": ["MR0.48", "D0"],
        "ramp-i0": ["MR0.48", "D0.135", "DT0.042"],
        "ramp-2.6i0": ["MR0.48", "D0.135", "DT0.11"],
        "shape": ["MR0.48", "D0.135", "DT-0.042"],          # only with simfw_shape
        "hardsign": ["MR0.48", "D0.135", "DT0.001"],
        "XV": ["MR0.48", "XV0.135,0.042"],
        "XV-hardsign": ["MR0.48", "XV0.135,0.001"],
    }.items()},
    # with a load torque of 0.3 Nm (~0.6 A, brake): the resistive term R i grows
    "L:today": (["tl=0.3"], []),
    "L:R+XV": (["tl=0.3"], ["MR0.48", "XV0.72,0.09"]),
    "L:today+XV": (["tl=0.3"], ["XV0.72,0.09"]),
    "L:R+10%+XV": (["tl=0.3"], ["MR0.53", "XV0.72,0.09"]),
    "L:R+XV+offs": (["tl=0.3", "offa=0.03", "offb=-0.02"], ["MR0.48", "XV0.72,0.09"]),
    "L:R-ideal-inv": (["tl=0.3"] + IDEAL_INV, ["MR0.48", "D0"]),
}


def run(binary, case, w, a):
    params, cmds = CASES[case]
    period = 2 * np.pi / (abs(w) * 15)                    # electrical period [s]
    settle, rec = max(3.0, 2 * period), max(4.0, 4 * period)
    with tempfile.TemporaryDirectory() as d:
        tr = os.path.join(d, "t.csv")
        sc = ["ME0", "XH0", "DO1", "MT2", "MC1", "MVP0.2", "MVI0.3", *cmds, f"M{w}", "ME1", f"@{settle}",
              f"trace {tr} 1", f"@{rec}", "trace off", "ME0", "quit"]
        subprocess.run([binary, "stamp=0", "echo=0", *params, *a.extra], input="\n".join(sc) + "\n", capture_output=True,
                       text=True, timeout=600)
        x = np.genfromtxt(tr, delimiter=",", names=True)
    e = np.angle(np.exp(1j * (x["obs_angle"] - x["true_angle"])))
    return dict(e=e, w=float(np.mean(x["true_w"])), fault=int(x["fault"].max()), en=int(x["enabled"].min()))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bin", default=os.path.join(HERE, "simfw"))
    p.add_argument("--speeds", type=float, nargs="+", default=[0.5, 1, 2, 3, 5, 8])
    p.add_argument("--cases", nargs="+", default=list(CASES))
    p.add_argument("--limit", type=float, default=30.0)
    p.add_argument("--extra", nargs="*", default=[], help="model parameters added to every case, e.g. loop_jit=0.01")
    a = p.parse_args()
    jobs = [(c, w) for c in a.cases for w in a.speeds]
    with ThreadPoolExecutor(max_workers=os.cpu_count()) as ex:
        res = dict(zip(jobs, ex.map(lambda j: run(a.bin, j[0], j[1], a), jobs)))
    ref_case = "ideal" if "ideal" in a.cases else a.cases[0]
    ref = float(np.angle(np.mean(np.exp(1j * res[(ref_case, max(a.speeds))]["e"]))))
    print(f"# {os.path.basename(a.bin)}, frame offset {np.degrees(ref):+.1f} deg el. ({ref_case} at {max(a.speeds)} rad/s)")
    print("case            " + "".join(f"{w:>17g}" for w in a.speeds) + "   floor")
    for c in a.cases:
        row, floor, ok = "", None, []
        for w in a.speeds:
            r = res[(c, w)]
            z = np.exp(1j * (r["e"] - ref))
            bias = np.degrees(np.angle(np.mean(z)))
            sd = np.degrees(np.sqrt(-2 * np.log(min(1.0, abs(np.mean(z))))))
            p95 = np.degrees(np.percentile(np.abs(np.angle(z)), 95))
            stall = abs(r["w"]) < 0.8 * abs(w)
            ok.append(p95 < a.limit and r["en"] == 1 and not stall)
            row += f"  {bias:+5.0f}/{sd:3.0f}/{p95:3.0f}" + ("!" if r["en"] == 0 else "~" if stall else " ")
        # floor: lowest speed such that this speed and all higher ones are within the limit
        for i in range(len(a.speeds)):
            if all(ok[i:]):
                floor = a.speeds[i]; break
        print(f"{c:15s}{row}   {floor if floor is not None else '-'}")
    print("cells: bias / sd / p95 of |error| [deg el.], ! = motor disabled during the run, "
          "~ = true speed < 80 % of the target (the hall drive stalls: not an observer result)")


if __name__ == "__main__":
    main()
