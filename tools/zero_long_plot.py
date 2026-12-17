#!/usr/bin/env python3
"""
Analysis of tools/zero_long.py (Candas1/simplefoc-work#84): trace of the current sense zero over minutes, to tell
discrete level jumps (burst / "popcorn" noise: the histogram of the block means has two or more separate peaks, the
trace steps between flat levels) from a continuous wander (one wide peak, the trace drifts).

Per phase, in mA of the board (count x LSB x gain, relative to the mean of the whole trace):
  - trace of the --block ms means (default 100 ms: white noise alone gives sd ~ reading sd / sqrt(100));
  - histogram of the --hist ms means (default 1000 ms), with the spread expected from white noise alone;
  - Allan deviation of the block means vs averaging time (gaps between the 2 s captures, ~5 %, are ignored):
    white noise falls as 1/sqrt(tau); a floor or a rise shows the slow noise; a burst noise gives a bump near its
    mean dwell time.
Printed: reading sd, correlation of the phases, sd of the block means against white noise, Allan deviation at 0.1 / 1 / 2 / 10 / 60 s, number
of 1 s steps larger than --jump mA (one 1 s mean to the next, across the capture gaps too).

  python tools/zero_long_plot.py data/2026-12-17/zero_long_esc1_usb.csv [--plot out.png] [--block 100] [--hist 1000]
"""
import argparse
import csv

import numpy as np


def load(path):
    caps = []
    with open(path) as f:
        cur = None
        for r in csv.DictReader(f):
            if cur is None or r["step"] != cur["step"]:
                cur = {"step": r["step"], "lsb": float(r["lsb_v"]), "ga": float(r["gain_a"]), "gb": float(r["gain_b"]),
                       "dt_us": float(r["dt_us"]), "t0_us": int(r["t0_us"]), "a": [], "b": []}
                caps.append(cur)
            cur["a"].append(int(r["a"]))
            cur["b"].append(int(r["b"]))
    # MCU time of each capture start, unwrapped (micros() wraps every 71.6 min)
    t, prev = 0.0, None
    for c in caps:
        if prev is not None:
            t += ((c["t0_us"] - prev) & 0xFFFFFFFF) / 1e6
        prev = c["t0_us"]
        c["t0"] = t
        c["a"], c["b"] = np.array(c["a"], float), np.array(c["b"], float)
    return caps


def blocks(caps, ph, ms):
    """means of ms-long blocks within each capture: (time [s], value [mA]); the incomplete last block is dropped"""
    ts, vs = [], []
    for c in caps:
        x = c[ph] * c["lsb"] * c["g" + ph] * 1000.0
        per = c["dt_us"] / (len(x) - 1) / 1000.0  # ms per reading
        n = max(1, int(round(ms / per)))
        m = len(x) // n
        if m == 0:
            continue
        vs.append(x[:m * n].reshape(m, n).mean(axis=1))
        ts.append(c["t0"] + (np.arange(m) * n + n / 2) * per / 1000.0)
    return np.concatenate(ts), np.concatenate(vs)


def adev(y, m):
    """non-overlapping Allan deviation of a series y at m samples per average"""
    k = len(y) // m
    if k < 3:
        return np.nan
    a = y[:k * m].reshape(k, m).mean(axis=1)
    return np.sqrt(0.5 * np.mean(np.diff(a) ** 2))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv")
    p.add_argument("--plot")
    p.add_argument("--block", type=float, default=100.0, help="[ms] trace blocks")
    p.add_argument("--hist", type=float, default=1000.0, help="[ms] histogram blocks")
    p.add_argument("--jump", type=float, default=10.0, help="[mA] 1 s steps counted")
    a = p.parse_args()
    caps = load(a.csv)
    dur = caps[-1]["t0"] + caps[-1]["dt_us"] / 1e6
    print(f"{len(caps)} captures, {sum(len(c['a']) for c in caps)} readings over {dur:.0f} s")
    res, mean_of = {}, {}
    for ph in "ab":
        x = np.concatenate([c[ph] * c["lsb"] * c["g" + ph] * 1000.0 for c in caps])
        mean = x.mean()
        rsd = np.mean([np.std(c[ph] * c["lsb"] * c["g" + ph] * 1000.0) for c in caps])
        tb, vb = blocks(caps, ph, a.block)
        th, vh = blocks(caps, ph, a.hist)
        t1, v1 = blocks(caps, ph, 1000.0)
        vb, vh, v1 = vb - mean, vh - mean, v1 - mean
        nb = a.block / 1000 * 1000  # readings per block (1 ms each)
        nh = a.hist / 1000 * 1000
        taus = [0.1, 1, 2, 10, 60]
        ad = {tau: adev(vb, int(round(tau * 1000 / a.block))) for tau in taus}
        jumps = int(np.sum(np.abs(np.diff(v1)) > a.jump))
        cm = np.array([(c[ph] * c["lsb"] * c["g" + ph] * 1000.0).mean() for c in caps]) - mean
        print(f"{ph}: mean {mean:+.1f} mA, reading sd {rsd:.1f} mA; {a.block:g} ms means sd {vb.std():.1f} "
              f"(white {rsd / np.sqrt(nb):.1f}); {a.hist:g} ms means sd {vh.std():.1f} (white {rsd / np.sqrt(nh):.1f}), "
              f"range {vh.min():+.1f}..{vh.max():+.1f}; 2 s capture means sd {cm.std():.1f} "
              f"(white {rsd / np.sqrt(2000):.1f}); 1 s steps > {a.jump:g} mA: {jumps} / {len(v1) - 1}")
        print("   Allan dev [mA]: " + ", ".join(f"{t:g} s {ad[t]:.2f}" for t in taus)
              + f"  (white at 1 s: {rsd / np.sqrt(1000):.2f})")
        res[ph] = (tb, vb, vh, rsd, nh)
        mean_of[ph] = mean
    for ms in (a.block, 1000.0):
        r = np.corrcoef(blocks(caps, "a", ms)[1], blocks(caps, "b", ms)[1])[0, 1]
        print(f"correlation a / b of the {ms:g} ms means: {r:+.2f} (near 0: independent per phase, not a shared reference)")
    if a.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig = plt.figure(figsize=(13, 8))
        gs = fig.add_gridspec(2, 3, width_ratios=[3, 1, 1])
        for row, ph in enumerate("ab"):
            tb, vb, vh, rsd, nh = res[ph]
            ax = fig.add_subplot(gs[row, 0])
            ax.plot(tb, vb, ".", ms=1.5, color="C0", label=f"{a.block:g} ms means")
            t1, v1 = blocks(caps, ph, 1000.0)
            ax.plot(t1, v1 - mean_of[ph], "-", lw=0.8, color="C3", label="1 s means")
            ax.set_ylabel(f"phase {ph} zero [mA]")
            ax.set_xlabel("t [s]")
            ax.grid(alpha=0.3)
            ax.legend(loc="upper right", fontsize=8)
            ax = fig.add_subplot(gs[row, 1])
            ax.hist(vh, bins=40, orientation="horizontal", color="C0")
            ax.set_title(f"{a.hist:g} ms means (white sd {rsd / np.sqrt(nh):.1f})", fontsize=9)
            ax.grid(alpha=0.3)
            ax = fig.add_subplot(gs[row, 2])
            ms = np.unique(np.round(np.logspace(0, np.log10(len(vb) / 4), 25)).astype(int))
            tau = ms * a.block / 1000
            ax.loglog(tau, [adev(vb, m) for m in ms], "o-", ms=3, label="measured")
            ax.loglog(tau, rsd / np.sqrt(tau * 1000), "--", color="gray", label="white noise")
            ax.set_xlabel("tau [s]")
            ax.set_title("Allan deviation [mA]", fontsize=9)
            ax.grid(alpha=0.3, which="both")
            ax.legend(fontsize=8)
        fig.suptitle(a.csv)
        fig.tight_layout()
        fig.savefig(a.plot, dpi=110)
        print("saved", a.plot)


if __name__ == "__main__":
    main()
