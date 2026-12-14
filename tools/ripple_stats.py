#!/usr/bin/env python3
"""Running ripple of a trace_run.py capture (board or virtual bench), Candas1/simplefoc-work#68.

Splits the iq and velocity ripple into a part locked to the electrical angle (mean per 36 angle bins) and the rest,
gives the velocity spectrum in bands, and the hall edge interval per sector (from the *_edges.csv file):
a fixed pattern per electrical turn (offsets, gains, hall edges) versus noise.

  python tools/ripple_stats.py data/2026-12-13/trace_6427_2.csv [other.csv ...] [--skip 2]
"""
import argparse
import csv
import math
import os

import numpy as np


def load(path, skip):
    with open(path) as f:
        rows = [l for l in f if not l.startswith("#")]
    r = [x for x in csv.DictReader(rows) if float(x["t"]) > skip and x["enabled"] == "1"]
    return {k: np.array([float(x[k]) for x in r]) for k in r[0]}


def locked(x, ph, nb=36):
    b = ((ph % (2 * math.pi)) / (2 * math.pi) * nb).astype(int) % nb
    m = np.array([x[b == i].mean() if (b == i).any() else 0.0 for i in range(nb)])
    return x.std(), (x - m[b]).std(), m.max() - m.min()


def bands(t, x, fs=300.0, edges=(0, 0.5, 2, 5, 10, 30, 150)):
    tu = np.arange(t[0], t[-1], 1 / fs)
    s = np.interp(tu, t, x)
    p = np.abs(np.fft.rfft(s - s.mean())) ** 2
    f = np.fft.rfftfreq(len(s), 1 / fs)
    tot = p.sum()
    out = [p[(f >= lo) & (f < hi)].sum() / tot for lo, hi in zip(edges[:-1], edges[1:])]
    return out, f[np.argmax(p[1:]) + 1]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("csv", nargs="+")
    a.add_argument("--skip", type=float, default=2.0, help="seconds dropped at the start")
    o = a.parse_args()
    for p in o.csv:
        d = load(p, o.skip)
        t, ea = d["t"], d["electrical_angle"]
        print(f"== {p}: n {len(t)} ({len(t) / (t[-1] - t[0]):.0f}/s), loop {d['loop_us'].mean():.0f} us")
        for k in ("iq", "id", "velocity"):
            sd, res, pp = locked(d[k], ea)
            print(f"  {k:8s} mean {d[k].mean():+.3f} sd {sd:.3f}  locked to el. angle: pk-pk {pp:.3f}, rest sd {res:.3f}")
        if np.any(d["obs_angle"] != 0):   # MXLEMMING observer on (DO1): its angle vs the sensor angle
            e = d["angle_err"]
            c, sn = np.cos(e).mean(), np.sin(e).mean()
            bias = math.atan2(sn, c)
            dev = (e - bias + math.pi) % (2 * math.pi) - math.pi
            _, res, pp = locked(dev, ea)
            print(f"  observer angle error [deg el.]: bias {math.degrees(bias):+.1f} sd {math.degrees(dev.std()):.1f} "
                  f"p95 |e-bias| {math.degrees(np.percentile(abs(dev), 95)):.1f}; locked pk-pk {math.degrees(pp):.1f}, "
                  f"rest sd {math.degrees(res):.1f}")
        bf, fpk = bands(t, d["velocity"])
        print("  velocity spectrum 0-0.5/0.5-2/2-5/5-10/10-30/30-150 Hz: "
              + " ".join(f"{x * 100:.0f}" for x in bf) + f" %, peak {fpk:.2f} Hz")
        ep = p[:-4] + "_edges.csv"
        if os.path.exists(ep):
            with open(ep) as f:
                ts = np.array([float(x["t_us"]) for x in csv.DictReader(f)]) * 1e-6
            iv = np.diff(ts[ts - ts[0] > o.skip])
            k = np.arange(len(iv)) % 6
            per = [(iv[k == s].mean() * 1e3, iv[k == s].std() / iv[k == s].mean()) for s in range(6)]
            print(f"  edges: interval cv {iv.std() / iv.mean() * 100:.0f} %, per sector [ms] "
                  + " ".join(f"{m:.1f}" for m, _ in per) + "  cv within sector "
                  + " ".join(f"{c * 100:.0f}" for _, c in per) + " %")


if __name__ == "__main__":
    main()
