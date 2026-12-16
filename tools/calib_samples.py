#!/usr/bin/env python3
"""
Raw readings of the current sense offset calibrations (Candas1/simplefoc-work#84): are the calibration-to-calibration
differences (+-7-9 mA from one start-up to the next on the F103 and the ESC1) made by a few outliers, or by all the
readings moving together (slow drift during the 2 s, or a shift of the whole capture)?

Input: the <out>_samples.csv of `recal_test.py --samples` (2000 readings per calibration, ADC counts, phases A and B).
Per capture, in mA of the board (count x LSB x gain), relative to the mean of all XZ captures of the file:
  mean      offset the calibration found
  sd        spread of the single readings (white noise alone: the mean then moves by sd / sqrt(2000))
  out       readings beyond 5 sd of the capture, and the shift of the mean without them
  first/last mean of the first / last 200 readings, slope over the capture (linear fit) [mA/s]
  ac1       lag-1 autocorrelation of the readings (0: independent readings)
Summary: spread of the capture means against the spread expected from the reading noise (sd / sqrt(n)).

  python tools/calib_samples.py data/2026-12-17/recal_test_samples.csv [--plot out.png]
"""
import argparse
import csv
import math
from collections import OrderedDict

import numpy as np


def load(path):
    caps = OrderedDict()
    with open(path) as f:
        for r in csv.DictReader(f):
            key = (r["step"], r["capture"], r["seq"])
            c = caps.setdefault(key, {"lsb": float(r["lsb_v"]), "ga": float(r["gain_a"]), "gb": float(r["gain_b"]),
                                      "dt_us": float(r["dt_us"]), "a": [], "b": []})
            c["a"].append(int(r["a"]))
            c["b"].append(int(r["b"]))
            if r.get("vref") not in (None, ""):  # ESC1 BENCH_CALIB_VREF: VDDA from VREFINT per reading [mV]
                v = int(r["vref"])
                c.setdefault("vdda", []).append(float(r["vref_cal_mv"]) * float(r["vref_cal"]) / v if v > 0 else np.nan)
    for c in caps.values():
        c["a"], c["b"] = np.array(c["a"], float), np.array(c["b"], float)
        if "vdda" in c:
            c["vdda"] = np.array(c["vdda"])
    return caps


def vdda_report(caps, conv, ref):
    """VDDA (VREFINT) against the offsets: per capture mean / sd [mV], and the correlation of the capture means and of
    the 50-reading block means with the offset readings. A ratiometric offset (amplifier mid-point from VDDA) does not
    move in counts when VDDA moves; an absolute one moves by -counts x dVDDA / VDDA."""
    keys = [k for k in caps if "vdda" in caps[k]]
    if not keys:
        return
    print("\nVDDA from VREFINT (mV) and offsets (mA, as above)")
    for k in keys:
        v = caps[k]["vdda"]
        ok = np.isfinite(v)
        line = f"{k[0]:5s} {k[1]:8s} VDDA {np.nanmean(v):7.1f} sd {np.nanstd(v):5.2f} failed {int((~ok).sum())}"
        for x in ("a", "b"):
            y = caps[k][x] * conv[k][x]
            nb = len(y) // 50
            by = y[:nb * 50].reshape(nb, 50).mean(axis=1)
            bv = np.array([np.nanmean(v[i * 50:(i + 1) * 50]) for i in range(nb)])
            r = np.corrcoef(by, bv)[0, 1] if np.nanstd(bv) > 0 else float("nan")
            line += f" | {x} blocks r {r:+.2f}"
        print(line)
    for kind in dict.fromkeys(k[1] for k in keys):
        ks = [k for k in keys if k[1] == kind]
        if len(ks) < 3:
            continue
        mv = np.array([np.nanmean(caps[k]["vdda"]) for k in ks])
        for x in ("a", "b"):
            my = np.array([caps[k][x].mean() * conv[k][x] - ref[x] for k in ks])
            r = np.corrcoef(mv, my)[0, 1]
            slope = np.polyfit(mv, my, 1)[0] if mv.std() > 0 else float("nan")
            print(f"{kind:8s} {x}: capture means VDDA sd {mv.std(ddof=1):.2f} mV, offset vs VDDA r {r:+.2f}, "
                  f"slope {slope:+.1f} mA/mV")


def stats(x, t, ref):
    """x in mA (absolute), t in s; ref: reference mean [mA]"""
    sd = x.std()
    keep = np.abs(x - x.mean()) <= 5 * sd if sd > 0 else np.ones(len(x), bool)
    slope = np.polyfit(t, x, 1)[0] if len(x) > 2 and t[-1] > t[0] else float("nan")
    xc = x - x.mean()
    ac1 = float((xc[1:] * xc[:-1]).mean() / (xc * xc).mean()) if sd > 0 else float("nan")
    return {"mean": x.mean() - ref, "sd": sd, "out": int((~keep).sum()), "mean_wo_out": x[keep].mean() - x.mean(),
            "first": x[:200].mean() - ref, "last": x[-200:].mean() - ref, "slope": slope, "ac1": ac1}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv")
    p.add_argument("--plot", help="PNG: readings (block means of 50) of every capture, A and B")
    a = p.parse_args()
    caps = load(a.csv)
    ph = {"a": "ga", "b": "gb"}
    # mA per count; the sign of the gain is irrelevant for the spread, kept for the mean (current = (v - offset) * gain)
    conv = {k: {x: c["lsb"] * c[ph[x]] * 1000 for x in ph} for k, c in caps.items()}
    ref = {}
    for x in ph:
        xz = [caps[k][x].mean() * conv[k][x] for k in caps if k[1] == "XZ"]
        ref[x] = float(np.mean(xz)) if xz else float(np.mean([caps[k][x].mean() * conv[k][x] for k in caps]))
    print("mA relative to the mean of the XZ captures; current = (reading - offset) x gain, so a calibration whose mean "
          "is +d mA here makes the measured current -d mA")
    print(f"{'step':5s} {'capture':8s} ph {'mean':>7s} {'sd':>6s} {'out':>4s} {'w/o out':>8s} {'first':>7s} {'last':>7s} "
          f"{'slope/s':>8s} {'ac1':>5s}")
    res = {x: {"start-up": [], "XZ": []} for x in ph}
    for k, c in caps.items():
        n = len(c["a"])
        t = np.arange(n) * (c["dt_us"] / 1e6 / max(n - 1, 1))
        for x in ph:
            s = stats(c[x] * conv[k][x], t, ref[x])
            res[x].setdefault(k[1], []).append(s)
            print(f"{k[0]:5s} {k[1]:8s} {x}  {s['mean']:+7.1f} {s['sd']:6.1f} {s['out']:4d} {s['mean_wo_out']:+8.2f} "
                  f"{s['first']:+7.1f} {s['last']:+7.1f} {s['slope']:+8.2f} {s['ac1']:5.2f}")
    print()
    for x in ph:
        for kind, L in res[x].items():
            if len(L) < 2:
                continue
            m = np.array([s["mean"] for s in L])
            exp = np.mean([s["sd"] for s in L]) / math.sqrt(len(caps[next(iter(caps))][x]))
            print(f"phase {x} {kind:8s}: {len(L)} captures, means sd {m.std(ddof=1):.1f} mA (noise alone {exp:.1f}), "
                  f"range {m.min():+.1f}..{m.max():+.1f}, outliers per capture {np.mean([s['out'] for s in L]):.1f}, "
                  f"first-last 200 {np.mean([s['first'] - s['last'] for s in L]):+.1f} mA")
    vdda_report(caps, conv, ref)
    if a.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(2, 1, figsize=(11, 7), sharex=True)
        for i, x in enumerate(ph):
            for k, c in caps.items():
                v = c[x] * conv[k][x] - ref[x]
                nb = len(v) // 50
                blk = v[:nb * 50].reshape(nb, 50).mean(axis=1)
                ax[i].plot(np.arange(nb) * 50 + 25, blk, lw=1.2, ls="-" if k[1] == "start-up" else "--",
                           label=f"{k[0]} {k[1]}")
            ax[i].set_ylabel(f"phase {x.upper()} [mA]")
            ax[i].grid(alpha=0.3)
        ax[1].set_xlabel("reading (1 ms apart), means of 50")
        ax[0].legend(fontsize=7, ncol=4, frameon=False)
        fig.tight_layout()
        fig.savefig(a.plot, dpi=130)
        print("saved", a.plot)


if __name__ == "__main__":
    main()
