#!/usr/bin/env python3
"""
Sweeps of the per leg dead time on the F103 6427 model (Candas1/simplefoc-work#99), same protocol and metrics as
leg_deadtime.py, without its linear assumption: each case is run, then scored against the board (hall edge error h1
and h2 [deg el.] with the wires as built and swapped, velocity 2x line x 100 [rad/s] with the wires as built).
"cal" = the wires-as-built part of the score only.

  ./leg_deadtime_sweep.py single|grid|common --fw ./simfw_f103_cal --fw-swab ./simfw_f103_swab [--runs /tmp/legdt]
  single: one leg at -0.3 .. +0.6 us; grid: the 3 legs 0 .. 0.5 us by 0.1 (lowest leg 0: a common part is the
  ordinary dead time); common: the dead time of all legs together (tsw), -0.3 .. +0.6 us.
"""
import argparse
import itertools
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import leg_deadtime as L  # noqa: E402

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("mode", choices=["single", "grid", "common"])
p.add_argument("--fw", required=True)
p.add_argument("--fw-swab", required=True)
p.add_argument("--runs", default="/tmp/legdt")
p.add_argument("--jobs", type=int, default=4)
p.add_argument("--tsw", type=float, default=0.25e-6, help="tsw of the board profile (F103 6427: 0.25 us)")
a = p.parse_args()
os.makedirs(a.runs, exist_ok=True)
ref = {b: L.case(a, b, "ref") for b in ("cal", "swab")}
VB = {s: ref["cal"][s]["v"][1] + L.BOARD_V2[s] for s in (2, -2)}  # board velocity h2 estimate
def score_cal(r):
    e = []
    for s in (2, -2):
        be = np.mean(L.BOARD_EE["cal"][s], 0)
        e += [L.ee_harm(r["cal"][s]["ee"], k) - L.ee_harm(be, k) for k in (1, 2)]
        e.append(100 * (r["cal"][s]["v"][1] - VB[s]))
    return float(np.linalg.norm(e))
def score(r):
    """distance to the board: EE h1/h2 (deg) both builds, vel h2 x100 (cal)"""
    e = []
    for b in ("cal", "swab"):
        for s in (2, -2):
            be = np.mean(L.BOARD_EE[b][s], 0)
            e += [L.ee_harm(r[b][s]["ee"], k) - L.ee_harm(be, k) for k in (1, 2)]
            if b == "cal": e.append(100 * (r[b][s]["v"][1] - VB[s]))
    return float(np.linalg.norm(e)), e
def run(name, kv):
    return {b: L.case(a, b, name, kv) for b in ("cal", "swab")}
def line(name, r):
    sc, _ = score(r)
    sc_c = score_cal(r)
    s = f"{name:22s} score {sc:5.2f} cal {sc_c:4.2f} | v2 {L.fmt(r['cal'][2]['v'][1])} / {L.fmt(r['cal'][-2]['v'][1])} |"
    for b in ("cal", "swab"):
        for sp in (2, -2):
            z = r[b][sp]
            s += f" {b[:2]}{sp:+d} h1 {abs(L.ee_harm(z['ee'],1)):.2f} h2 {abs(L.ee_harm(z['ee'],2)):.2f}" + (f" v2 {abs(z['v'][1]):.4f}" if b == "cal" else "") + f" id6 {abs(z['id'][5]):.4f} |"
    print(s, flush=True); return sc_c
mode = a.mode
print(f"board target: cal h1 1.07/1.73 h2 .89/.78 v2 {abs(VB[2]):.4f}/{abs(VB[-2]):.4f}; swab h1 3.46/4.08 h2 .81/.53")
line("ref", ref)
if mode == "single":
    for leg in "abc":
        for v in (-0.3, -0.15, 0.15, 0.3, 0.6):
            line(f"dt{leg}={v:+.2f}us", run(f"dt{leg}{v:+g}", [f"dt{leg}={v*1e-6}"]))
elif mode == "common":
    for v in (-0.3, -0.15, 0.15, 0.3, 0.6):
        line(f"tsw+{v:+.2f}us", run(f"tsw{v:+g}", [f"tsw={a.tsw + v * 1e-6}"]))
elif mode == "grid":
    best = []
    vals = [0, 0.1, 0.2, 0.3, 0.4, 0.5]
    for da, db, dc in itertools.product(vals, vals, vals):
        if min(da, db, dc) != 0: continue  # common part = ordinary dead time: lowest leg at 0
        if da == db == dc == 0: continue
        sc = line(f"dt {da:+.1f} {db:+.1f} {dc:+.1f}", run(f"g{da:+g}_{db:+g}_{dc:+g}", [f"dta={da*1e-6}", f"dtb={db*1e-6}", f"dtc={dc*1e-6}"]))
        best.append((sc, da, db, dc))
    best.sort(); print("best:", best[:5])
