#!/usr/bin/env python3
"""
Hall edge spacing and per-position load from a steady speed run (no board access, reads files only).

Input: the board-time hall edge log of trace_run.py (<out>_edges.csv: t_us, count) and optionally its dbg trace
(<out>.csv: iq, hall_count). At a steady speed the wheel inertia keeps the speed nearly constant over one electrical
period (6 edges), so the time between two edges, over the mean of the 6 around it, gives the angle between the two
edges: the hall edge errors as the motor really turns, without the open loop drag of hall_calib.py.

  1. edge spacing per electrical sector (count mod 6) [electrical deg, ideal 60], and the edge errors vs the 60 deg
     grid (the same pattern sign for both directions if they are placement errors);
  2. speed per mechanical position (one bin per electrical period: pp bins per turn) relative to the mean:
     a load that depends on the wheel position (tyre, bearing, unbalance) slows the wheel down there;
  3. mean iq per mechanical position (from the dbg trace), same bins.

  python tools/edge_spacing.py data/2026-12-13/trace_6427_5 [--pp 15] [--skip 2]
"""
import argparse
import os

import numpy as np


def load_edges(path, skip):
    d = np.genfromtxt(path, delimiter=",", names=True)
    t = (d["t_us"] - d["t_us"][0]) % 2 ** 32 * 1e-6
    c = d["count"].astype(int)
    keep = t > skip
    return t[keep], c[keep]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("trace", help="trace_run.py output without extension (reads <trace>_edges.csv and <trace>.csv)")
    p.add_argument("--pp", type=int, default=15)
    p.add_argument("--skip", type=float, default=2.0, help="start-up time to drop [s]")
    a = p.parse_args()
    t, c = load_edges(a.trace + "_edges.csv", a.skip)
    dc = np.diff(c)
    mono = np.all(dc == dc[0]) and abs(dc[0]) == 1
    sgn = int(np.sign(np.median(dc)))
    # keep only the runs of consecutive edges in one direction
    ok = dc == sgn
    dt = np.diff(t)
    print(f"{a.trace}: {len(t)} edges, direction {sgn:+d}, {np.sum(~ok)} back / skipped edges"
          + ("" if mono else " (dropped)"))
    # 1. edge positions: time of each edge against a straight line fitted on the 13 edges around it (constant speed),
    # converted to an angle with the local time per edge (60 electrical deg). Edge label s = the edge between hall
    # counts s - 1 and s (mod 6), error counted towards increasing counts: a placement error has the same sign in both
    # directions. A torque ripple at the electrical frequency (current sense offsets) moves the wheel too: that part
    # falls as 1 / speed^2 (inertia), so compare two speeds.
    lab = np.where(dc > 0, c[1:] % 6, c[:-1] % 6)  # label of the edge between c[k] and c[k + 1]
    res = {k: [] for k in range(6)}
    for k in range(6, len(t) - 6):
        w = slice(k - 6, k + 7)
        if not np.all(np.diff(c[w]) == sgn):
            continue
        fit = np.polyfit(np.arange(-6, 7), t[w], 1)
        res[int(lab[k - 1])].append(sgn * (t[k] - np.polyval(fit, 0)) / fit[0] * 60)
    print("1. edge errors [electrical deg, towards increasing counts], edge s = between counts s-1 and s:")
    print("   " + "  ".join(f"{k}: {np.mean(v):+5.1f} (sd {np.std(v):.1f})" for k, v in res.items()))
    n = len(dt)
    # 2. speed per mechanical position: one bin per electrical period
    w_el = []
    pos_m, spd = [], []
    for k in range(0, n - 6):
        if not ok[k:k + 6].all():
            continue
        pos_m.append((c[k] // 6) % a.pp if sgn > 0 else ((-c[k]) // 6) % a.pp)
        spd.append(2 * np.pi / a.pp / (t[k + 6] - t[k]))
    pos_m, spd = np.array(pos_m), np.array(spd)
    mean_w = spd.mean()
    prof = np.array([spd[pos_m == b].mean() / mean_w - 1 if np.any(pos_m == b) else np.nan for b in range(a.pp)])
    print(f"2. speed per mechanical position (electrical period bins, mean {mean_w:.2f} rad/s), % of the mean:")
    print("   " + " ".join(f"{100 * v:+.1f}" for v in prof)
          + f"   (pk-pk {100 * (np.nanmax(prof) - np.nanmin(prof)):.1f} %, sd of the periods {100 * spd.std() / mean_w:.1f} %)")
    # 3. iq per mechanical position from the dbg trace
    if os.path.exists(a.trace + ".csv"):
        with open(a.trace + ".csv") as fh:
            lines = [ln for ln in fh if not ln.startswith("#")]
        d = np.genfromtxt(lines, delimiter=",", names=True)
        m = d["t"] > a.skip
        hc = d["hall_count"][m].astype(int)
        iq = d["iq"][m]
        b = (hc // 6) % a.pp if sgn > 0 else ((-hc) // 6) % a.pp
        piq = np.array([iq[b == k].mean() if np.any(b == k) else np.nan for k in range(a.pp)])
        print(f"3. iq per mechanical position (same bins), mean {iq.mean():+.3f} A, sd {iq.std():.3f} A:")
        print("   " + " ".join(f"{v:+.2f}" for v in piq)
              + f"   (pk-pk {np.nanmax(piq) - np.nanmin(piq):.3f} A)")


if __name__ == "__main__":
    main()
