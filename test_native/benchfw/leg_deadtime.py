#!/usr/bin/env python3
"""
Per leg dead time and edge shift on the F103 6427 model, against the board's running hall edge pattern and velocity
2x line (Candas1/simplefoc-work#99, from #77). Model only, no board.

Runs the trace_run.py protocol of the 16-17/12 board runs (PI 0.2/0.3/0.01, D 0.409, MLC 1.1, ST0, +-2 rad/s, 22 s,
stats after 2 s) on two builds, 3 seeds x 2 directions each:
  --fw       F103 6427 calibrated build:  OBJTAG=cal EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL" ./build.sh <lib> <drv> f103
  --fw-swab  same with the motor phases A / B swapped at the board (env dt_f103_6427_cal_swapab):
             OBJTAG=swab EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL -DBENCH_SWAP_HALL_AB -DSIM_SWAP_PHASE_AB" ...
and for each per leg value (board channel A / B / C, plant keys dta..dtc, dsa..dsc) prints the change of
  - the hall edge errors per firmware sector (tools/edge_spacing.py method: edge time against a line on the 13 edges
    around it), 1st and 2nd harmonic over the 6 sectors [electrical deg],
  - the velocity 2nd harmonic over the electrical angle [rad/s] (mean velocity per angle bin),
then fits the leg values (differences only: a common part is the usual dead time) to the board minus model gaps.

  ./leg_deadtime.py --fw ./simfw_f103_cal --fw-swab ./simfw_f103_swab [--runs /tmp/legdt] [--jobs 4]
"""
import argparse
import csv
import math
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor

import numpy as np

# board (test-log 2026-12-17 10:20 xj_*_0 and 10:50 swab_*): edge errors per firmware sector s0..s5 [deg el.]
BOARD_EE = {"cal": {2: [[.2, -.2, 1.6, .5, -1.6, -.6]], -2: [[-.4, .4, 2.4, .6, -1.8, -1.1]]},
            "swab": {2: [[-.7, 1.1, 2.8, 2.3, -1.8, -3.8], [-1, 1.4, 3.4, 2.6, -2, -4.3]],
                     -2: [[-1, 2.1, 3.5, 2, -2.3, -4.3], [-1.3, 2.2, 4, 2.3, -2.4, -4.8]]}}
# board minus model, velocity 2nd harmonic over the electrical angle (test-log 2026-12-17 08:30)
BOARD_V2 = {2: 0.0145 * np.exp(1j * math.radians(85)), -2: 0.0168 * np.exp(1j * math.radians(115))}
SECT = [-1, 0, 4, 5, 2, 1, 3, -1]  # HallSensor ELECTRIC_SECTORS: count = rotations * 6 + sector, as dbg.hall_count
STEPS = [("dta", 3e-7), ("dtb", 3e-7), ("dtc", 3e-7), ("dsa", 1e-7), ("dsb", 1e-7), ("dsc", 1e-7)]
SEEDS = (1007, 2007, 3007)
SCRIPT = """ME0
VO
XF0
MLC1.1
MT2
MC1
M0
ST0
DM0
D0.409
MVP0.2
MVI0.3
MVF0.01
M{speed}
@0.5
trace {trace} 0.5
ME1
@22
ME0
@0.2
quit
"""


def load(path, skip=2.0):
    with open(path) as f:
        r = list(csv.DictReader(f))
    t0 = next(float(x["t"]) for x in r if x["enabled"] == "1")
    r = [x for x in r if x["enabled"] == "1" and float(x["t"]) - t0 > skip]
    return {k: np.array([float(x[k]) for x in r]) for k in ("t", "velocity", "id", "iq", "angle", "hall")}


def angle_harm(x, ph, nb=60):
    """complex harmonics 1..6 of the mean of x per electrical angle bin"""
    b = ((ph % (2 * math.pi)) / (2 * math.pi) * nb).astype(int) % nb
    m = np.array([x[b == i].mean() for i in range(nb)])
    return np.fft.rfft(m)[1:7] / nb * 2


def edge_errors(d):
    """edge errors per firmware sector [deg el.], as tools/edge_spacing.py (edge times from the 0.5 ms trace)"""
    t, h = d["t"], d["hall"].astype(int)
    i = np.nonzero(np.diff(h))[0]
    te = (t[i] + t[i + 1]) / 2
    cur, c = SECT[h[i[0]]], []
    for x in (SECT[v] for v in h[i + 1]):
        cur += (x - cur % 6 + 3) % 6 - 3
        c.append(cur)
    c = np.array(c)
    dc = np.diff(c)
    sgn = int(np.sign(np.median(dc)))
    lab = np.where(dc > 0, c[1:] % 6, c[:-1] % 6)
    res = {k: [] for k in range(6)}
    for k in range(6, len(te) - 6):
        w = slice(k - 6, k + 7)
        if not np.all(np.diff(c[w]) == sgn):
            continue
        fit = np.polyfit(np.arange(-6, 7), te[w], 1)
        res[int(lab[k - 1])].append(sgn * (te[k] - np.polyval(fit, 0)) / fit[0] * 60)
    return np.array([np.mean(res[k]) for k in range(6)])


def ee_harm(ee, k):
    ee = np.asarray(ee, float)
    return (np.fft.fft(ee - ee.mean()) / 3)[k]


def run_one(a, build, name, kv, speed, seed):
    tag = f"{build}_{name}_{'p' if speed > 0 else 'm'}{abs(speed)}_s{seed}"
    trace = os.path.join(a.runs, tag + ".csv")
    if not os.path.exists(trace):
        sp = os.path.join(a.runs, tag + ".txt")
        with open(sp, "w") as f:
            f.write(SCRIPT.format(speed=speed, trace=trace))
        with open(os.path.join(a.runs, tag + ".log"), "w") as log:
            subprocess.run([a.fw if build == "cal" else a.fw_swab, f"script={sp}", f"seed={seed}"] + kv,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
    d = load(trace)
    return dict(ee=edge_errors(d), v=angle_harm(d["velocity"], d["angle"]), id=angle_harm(d["id"], d["angle"]),
                iq=angle_harm(d["iq"], d["angle"]))


def case(a, build, name, kv=()):
    jobs = [(s, sd) for s in (2, -2) for sd in SEEDS]
    with ThreadPoolExecutor(a.jobs) as ex:
        res = list(ex.map(lambda j: run_one(a, build, name, list(kv), *j), jobs))
    out = {}
    for s in (2, -2):
        rs = [r for (sp, _), r in zip(jobs, res) if sp == s]
        out[s] = {k: np.mean([r[k] for r in rs], 0) for k in ("ee", "v", "id", "iq")}
    return out


def fmt(c):
    return f"{abs(c):.3f}@{math.degrees(np.angle(c)):+4.0f}"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--fw", required=True)
    p.add_argument("--fw-swab", required=True)
    p.add_argument("--runs", default="/tmp/legdt", help="traces (kept: a second call only refits)")
    p.add_argument("--jobs", type=int, default=4)
    a = p.parse_args()
    os.makedirs(a.runs, exist_ok=True)
    ref = {b: case(a, b, "ref") for b in ("cal", "swab")}
    print("model without per leg values vs board: edge errors h1 / h2 [deg el.], velocity h2 [rad/s], id / iq h6 [A]")
    for b in ("cal", "swab"):
        for s in (2, -2):
            z, be = ref[b][s], np.mean(BOARD_EE[b][s], 0)
            print(f"  {b:4s} {s:+d}: model EE h1 {fmt(ee_harm(z['ee'], 1))} h2 {fmt(ee_harm(z['ee'], 2))} | board EE h1 "
                  f"{fmt(ee_harm(be, 1))} h2 {fmt(ee_harm(be, 2))} | model vel h2 {fmt(z['v'][1])} | id h6 "
                  f"{abs(z['id'][5]):.4f} iq h6 {abs(z['iq'][5]):.4f}")
    print("\nchange per leg value (model): EE h1, EE h2, velocity h2, id h6")
    resp = {}
    for b in ("cal", "swab"):
        for n, v in STEPS:
            r = case(a, b, f"{n}{v * 1e6:g}", [f"{n}={v}"])
            for s in (2, -2):
                z = ref[b][s]
                resp[b, n, s] = np.array([ee_harm(r[s]["ee"], 1) - ee_harm(z["ee"], 1),
                                          ee_harm(r[s]["ee"], 2) - ee_harm(z["ee"], 2), r[s]["v"][1] - z["v"][1]]) / v
                print(f"  {b:4s} {n}={v * 1e6:g} us {s:+d}: dEE h1 {fmt(resp[b, n, s][0] * v)} dEE h2 "
                      f"{fmt(resp[b, n, s][1] * v)} dvel h2 {fmt(resp[b, n, s][2] * v)} | id h6 {abs(r[s]['id'][5]):.4f}")
    # fit of the leg differences (sum of dt = 0, sum of ds = 0) to the board - model gaps, velocity h2 x 100
    rows, tgt, lab = [], [], []
    for b in ("cal", "swab"):
        for s in (2, -2):
            be = np.mean(BOARD_EE[b][s], 0)
            for k in (1, 2):
                rows.append([resp[b, n, s][k - 1] for n, _ in STEPS])
                tgt.append(ee_harm(be, k) - ee_harm(ref[b][s]["ee"], k)); lab.append(f"{b} {s:+d} EE h{k}")
            if b == "cal":
                rows.append([100 * resp[b, n, s][2] for n, _ in STEPS])
                tgt.append(100 * BOARD_V2[s]); lab.append(f"{b} {s:+d} vel h2 x100")
    A, y = np.array(rows), np.array(tgt)
    basis = np.array([[1, 0, 0, 0], [0, 1, 0, 0], [-1, -1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1], [0, 0, -1, -1]], float)
    Ar = A @ basis
    x = np.linalg.lstsq(np.vstack([Ar.real, Ar.imag]), np.r_[y.real, y.imag], rcond=None)[0]
    full = basis @ x
    pred = A @ full
    print("\nfit of the leg differences [us]: " + " ".join(f"{n} {v * 1e6:+.3f}" for (n, _), v in zip(STEPS, full))
          + f"; residual {np.linalg.norm(y - pred):.2f} of {np.linalg.norm(y):.2f}")
    for l_, t, q in zip(lab, y, pred):
        print(f"  {l_:18s} board - model {fmt(t)}  fit {fmt(q)}")


if __name__ == "__main__":
    main()
