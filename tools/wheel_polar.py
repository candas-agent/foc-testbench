#!/usr/bin/env python3
"""
Disturbances folded on one wheel turn and on one electrical turn, with their order spectrum (synchronous average
over many turns).

No sensor gives the absolute wheel angle: the position is the hall sector count since boot (dbg.hall_count),
90 sectors per turn (15 pole pairs x 6), 4 deg of wheel each. The origin is wherever the wheel was at power-up, so
only files recorded without a reboot (no reflash) in between share the same origin: put them in the same group.
The sample / interval with hall_count c is in physical sector (-c mod 90) in both directions (checked against the
hall state on the 16/12 traces), so both directions are drawn on the same angle.

One row per group, three plots:
  1. one wheel turn: speed / target per 4 deg sector (from the hall edge times), stalls (sector > 3x its nominal
     time, as stall_map.py) on outer rings, and iq / its mean on a 1/3 deg grid (traces only);
  2. one electrical turn (24 deg of wheel): speed / target per hall sector and iq / mean on a 5 deg el. grid;
  3. order spectrum vs wheel angle (amplitude of each order, % of the mean): speed up to order 45 (90 sectors),
     iq up to order 540 (traces). Marked: wheel orders 1-3 (mechanics: eccentricity, tight spot), multiples of the
     pole pairs 15 (electrical: halls, offsets, dead time), multiples of the slot count 27 and the cogging order
     270 = LCM(27 slots, 30 poles) (slot count from the sim notes, to be checked on the motor).

Inputs:
  - lowspeed_campaign.py --edges logs (columns config,target,pas,t,sign,hall,hall_count): speed and stalls only;
  - trace_run.py traces (with their _edges.csv next to them): speed from the board-time edges, iq per angle. The fine
    wheel angle is the unwrapped electrical angle / 15, anchored on the hall sectors.

  python tools/wheel_polar.py --out wheel_polar.png \
      --group "+-0.5 rad/s (16/12)" data/2026-12-16/ls05_noxa_T2_edges.csv data/2026-12-16/ls05_noxa_T5_edges.csv \
      --group "+-2 rad/s (16/12)" data/2026-12-16/trace_6427fix_p2 data/2026-12-16/trace_6427fix_m2
"""
import argparse
import csv
import math
import os
import sys
from collections import defaultdict

import numpy as np

POLE_PAIRS = 15
SLOTS = 27                     # to be checked on the motor
TURN = 6 * POLE_PAIRS          # hall sectors per wheel turn
SECTOR = 2 * math.pi / TURN    # rad of wheel per sector
STALL = 3.0                    # sector time / nominal above which a sector counts as a stall
NFINE = 1080                   # wheel grid for iq (1/3 deg): orders up to 540
NEL = 72                       # electrical grid for iq (5 deg el.)


def read_trace_header(path):
    with open(path) as f:
        toks = f.readline().split()
    return float(toks[toks.index("speed") + 1]) if "speed" in toks else None


def load(path):
    """Return a list of runs: dict(target, label, intervals=[(sector, time_ratio)], th=wheel angles, iq=values)."""
    name = os.path.basename(path)
    with open(path) as f:
        head = f.readline()
    if head.startswith("config,"):                    # lowspeed_campaign edge log
        passes = defaultdict(list)
        for r in csv.DictReader(open(path)):
            passes[(float(r["target"]), int(r["pas"]))].append((float(r["t"]), int(r["sign"]), int(r["hall_count"])))
        runs = []
        for (tgt, pas), e in passes.items():
            want = 1 if tgt > 0 else -1
            fwd = [(t, hc) for t, sg, hc in e if sg == want]
            nominal = SECTOR / abs(tgt)
            iv = [((-hc1) % TURN, (t2 - t1) / nominal) for (t1, hc1), (t2, _) in zip(fwd, fwd[1:])]
            runs.append(dict(target=tgt, label=f"{name} pass {pas}", intervals=iv, th=None, iq=None))
        return runs
    # trace_run trace (+ its _edges.csv), or an _edges.csv alone
    if path.endswith("_edges.csv"):
        edges_path, trace_path = path, path[:-len("_edges.csv")]
        if not os.path.exists(trace_path):
            trace_path = None
    else:
        trace_path, edges_path = path, path + "_edges.csv"
    target = read_trace_header(trace_path) if trace_path else None
    th = iq = None
    if trace_path:
        ea, hcs, iqs = [], [], []
        hdr = None
        last_hc, moves = None, 0
        with open(trace_path) as f:
            for line in f:
                if line.startswith("#"):
                    continue
                if hdr is None:
                    hdr = line.strip().split(",")
                    ti, qi, hi, ei = hdr.index("t"), hdr.index("iq"), hdr.index("hall_count"), hdr.index("electrical_angle")
                    continue
                v = line.split(",")
                hc = int(float(v[hi]))
                if hc != last_hc:
                    last_hc = hc
                    moves += 1
                if float(v[ti]) < 1.0 or moves < 3:   # start-up transient (and a slow break-away)
                    continue
                ea.append(float(v[ei]))
                hcs.append(hc)
                iqs.append(float(v[qi]))
        if ea:
            cum = np.unwrap(np.array(ea)) / POLE_PAIRS                 # wheel angle, arbitrary origin
            sec = ((-np.array(hcs)) % TURN + 0.5) * SECTOR             # centre of the hall sector of each sample
            d = np.angle(np.mean(np.exp(1j * (sec - cum))))            # anchor on the hall sectors
            th = np.mod(cum + d, 2 * np.pi)
            iq = np.abs(np.array(iqs))
    iv = []
    if os.path.exists(edges_path):
        e = [(int(r["t_us"]), int(r["count"])) for r in csv.DictReader(open(edges_path))]
        if target is None:
            target = 1.0 if e[-1][1] < e[0][1] else -1.0   # count goes down when turning forward
            print(f"{name}: no trace header, target speed unknown, ratios relative to 1 rad/s", file=sys.stderr)
        want = -1 if target > 0 else 1                     # count step when turning in the wanted direction
        nominal = SECTOR / abs(target)
        for (t1, c1), (t2, c2) in zip(e[1:], e[2:]):        # skip the first (start-up) interval
            if c2 - c1 == want:
                iv.append(((-c1) % TURN, (t2 - t1) * 1e-6 / nominal))
    return [dict(target=target, label=name, intervals=iv, th=th, iq=iq)]


def binned(th, y, n, period=2 * np.pi):
    """Synchronous average of y on n bins of [0, period); empty bins filled by circular interpolation."""
    k = np.floor(np.mod(th, period) / period * n).astype(int) % n
    s = np.bincount(k, y, n)
    c = np.bincount(k, None, n)
    out = np.where(c > 0, s / np.maximum(c, 1), np.nan)
    if np.isnan(out).any() and (~np.isnan(out)).sum() > 2:
        x = np.arange(n)
        ok = ~np.isnan(out)
        out = np.interp(x, x[ok], out[ok], period=n)
    return out


def per_dir(runs, sign):
    times = defaultdict(list)
    stalls = []
    ths, iqs = [], []
    for r in runs:
        if (r["target"] > 0) != (sign > 0):
            continue
        for s, x in r["intervals"]:
            times[s].append(x)
            if x > STALL:
                stalls.append((s, x, r["label"]))
        if r["th"] is not None:
            ths.append(r["th"])
            iqs.append(r["iq"])
    speed = np.full(TURN, np.nan)
    visits = np.zeros(TURN, int)
    for s in range(TURN):
        if times[s]:
            speed[s] = 1.0 / np.mean(times[s])        # mean speed over the sector = nominal time / mean time
            visits[s] = len(times[s])
    res = dict(speed=speed, visits=visits, stalls=stalls, iq_w=None, iq_e=None)
    if ths:
        th = np.concatenate(ths)
        iq = np.concatenate(iqs)
        res["iq_mean"] = iq.mean()
        res["iq_w"] = binned(th, iq, NFINE) / iq.mean()
        res["iq_e"] = binned(th * POLE_PAIRS, iq, NEL) / iq.mean()
    return res


def spectrum(y):
    """Amplitude (peak, % of the mean) of each order of a full-turn profile."""
    c = np.fft.rfft(y - y.mean()) / len(y) * 2
    return 100 * np.abs(c) / abs(y.mean())


def lowpass(y, n=4):
    c = np.fft.rfft(y)
    c[n + 1:] = 0
    return np.fft.irfft(c, len(y))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--group", nargs="+", action="append", required=True, metavar=("TITLE", "FILE"),
                    help="title then files recorded without a reboot in between (same position origin)")
    ap.add_argument("--out", default="wheel_polar.png")
    ap.add_argument("--lang", choices=("fr", "en"), default="fr")
    a = ap.parse_args()
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    T = (lambda f, e: f if a.lang == "fr" else e)
    groups = [(g[0], [r for p in g[1:] for r in load(p)]) for g in a.group]

    n = len(groups)
    fig = plt.figure(figsize=(18, 5.2 * n + 0.6))
    gs = fig.add_gridspec(n, 3, width_ratios=[1, 1, 1.5], hspace=0.6, wspace=0.28, top=1 - 1.2 / (5.2 * n + 0.6), bottom=0.03)
    COL = {1: "#2a6fdb", -1: "#e07b00"}
    RING = 2.15
    theta = (np.arange(TURN) + 0.5) * SECTOR
    thf = (np.arange(NFINE) + 0.5) / NFINE * 2 * np.pi
    the = (np.arange(NEL) + 0.5) / NEL * 2 * np.pi
    close = (lambda x, y: (np.append(x, x[0]), np.append(y, y[0])))
    for gi, (title, runs) in enumerate(groups):
        axw = fig.add_subplot(gs[gi, 0], projection="polar")
        axe = fig.add_subplot(gs[gi, 1], projection="polar")
        axs = fig.add_subplot(gs[gi, 2])
        print(f"\n== {title}")
        rmax = 1.3
        prof = {}
        any_stall = False
        elines = []
        for sign in (1, -1):
            r = per_dir(runs, sign)
            if not r["visits"].any():
                continue
            name = T("avant", "forward") if sign > 0 else T("arrière", "backward")
            sp, stalls = r["speed"], r["stalls"]
            turns = r["visits"].sum() / TURN
            prof[sign] = sp
            rmax = min(2.0, max(rmax, np.nanmax(sp) * 1.05))
            # 1. wheel turn
            axw.plot(*close(theta, sp), color=COL[sign], lw=1.5,
                     label=f"{T('vitesse', 'speed')} {name} ({turns:.0f} {T('tours', 'turns')}, {len(stalls)} {T('calages', 'stalls')})")
            seen = defaultdict(int)
            for s, x, lab in stalls:
                ring = (1.0 if sign > 0 else 0.86) + 0.05 * seen[s]
                seen[s] += 1
                axw.plot((s + 0.5) * SECTOR, ring * RING, "o", ms=5, mfc="red" if sign > 0 else "none", mec="red",
                         alpha=0.8, clip_on=False)
                any_stall = True
            if r["iq_w"] is not None:
                axw.plot(*close(thf, r["iq_w"]), color=COL[sign], lw=0.7, alpha=0.9, ls=":",
                         label=f"iq / {T('moyenne', 'mean')} {name} ({r['iq_mean']:.2f} A)")
            # 2. electrical turn: speed per hall sector (steps) and iq on the fine grid
            tm = np.array([np.nanmean(1.0 / sp[k::6]) for k in range(6)])
            nst = [int(sum(1 for s, _, _ in stalls if s % 6 == k)) for k in range(6)]
            ang = np.linspace(0, 2 * np.pi, 361)
            ys = 1.0 / tm[np.minimum((ang / (np.pi / 3)).astype(int), 5)]
            axe.plot(ang, ys, color=COL[sign], lw=1.6,
                     label=f"{T('vitesse', 'speed')} {name}, {T('calages S0..S5', 'stalls S0..S5')} {nst}")
            elines.append(ys)
            if r["iq_e"] is not None:
                axe.plot(*close(the, r["iq_e"]), color=COL[sign], lw=0.9, ls=":", label=f"iq / {T('moyenne', 'mean')} {name}")
                elines.append(r["iq_e"])
            # 3. order spectrum
            ss = spectrum(sp) if not np.isnan(sp).any() else None
            if ss is not None:
                k = np.arange(len(ss))
                axs.vlines(k[1:] * (1.03 if sign > 0 else 0.97), 0, ss[1:], color=COL[sign], lw=1.8,
                           label=f"{T('vitesse', 'speed')} {name}")
            si = spectrum(r["iq_w"]) if r["iq_w"] is not None else None
            if si is not None:
                k = np.arange(len(si))
                axs.plot(k[1:], si[1:], color=COL[sign], lw=0.7, alpha=0.8, label=f"iq {name}")
            # text output
            print(f"{name}: {turns:.1f} turns, stalls {len(stalls)} at sectors {sorted(s for s, _, _ in stalls)}")
            print("  electrical fold, hall sector S0..S5: mean time x nominal " + " ".join(f"{x:.2f}" for x in tm)
                  + f"; stalls {nst}")
            if r["iq_e"] is not None:
                print(f"  iq electrical fold: min {r['iq_e'].min():.3f} at {the[r['iq_e'].argmin()] * 180 / np.pi:.0f} deg el, "
                      f"max {r['iq_e'].max():.3f} at {the[r['iq_e'].argmax()] * 180 / np.pi:.0f} deg el (x mean)")
            for lab, spc in (("speed", ss), ("iq", si)):
                if spc is None:
                    continue
                top = np.argsort(spc[1:])[::-1][:6] + 1
                print(f"  {lab} orders (% of mean): " + ", ".join(f"h{k} {spc[k]:.1f}" for k in (1, 2, 3, 15, 27, 30, 45) if k < len(spc))
                      + (f", h270 {spc[270]:.2f}" if len(spc) > 270 else "")
                      + "; largest " + ", ".join(f"h{k} {spc[k]:.1f}" for k in top))
        if 1 in prof and -1 in prof and not np.isnan(prof[1]).any() and not np.isnan(prof[-1]).any():
            print(f"  forward vs backward, slow part (orders 1-4) at the same angle: r "
                  f"{np.corrcoef(lowpass(prof[1]), lowpass(prof[-1]))[0, 1]:+.2f}; whole profile r "
                  f"{np.corrcoef(prof[1], prof[-1])[0, 1]:+.2f}")
        # cosmetics
        circ = np.linspace(0, 2 * np.pi, 200)
        for ax in (axw, axe):
            ax.plot(circ, np.ones(200), "k--", lw=0.7)
            ax.tick_params(axis="y", labelsize=7)
        axw.set_ylim(0, RING * 1.25 if any_stall else rmax)
        axw.set_yticks([0.5, 1.0, 1.5, 2.0] if any_stall else [0.8, 1.0, 1.2])
        axw.set_xticks(np.radians(np.arange(0, 360, 24)))
        axw.set_xticklabels([f"{d}°" if d % 72 == 0 else "" for d in range(0, 360, 24)], fontsize=8)
        axw.set_title(title + "\n" + T("un tour de roue (secteurs de 4°)", "one wheel turn (4° sectors)"), fontsize=10)
        axw.legend(loc="upper center", bbox_to_anchor=(0.5, -0.07), fontsize=7.5, frameon=False)
        lo = min(np.min(y) for y in elines)
        hi = max(np.max(y) for y in elines)
        axe.set_ylim(max(0, lo - 0.6 * (hi - lo)), hi + 0.05 * (hi - lo))
        axe.set_xticks(np.arange(6) * np.pi / 3 + np.pi / 6)
        axe.set_xticklabels([f"S{k}" for k in range(6)], fontsize=8)
        axe.set_title(T("un tour électrique (24° de roue), par secteur hall", "one electrical turn (24° of wheel), per hall sector"), fontsize=10)
        axe.legend(loc="upper center", bbox_to_anchor=(0.5, -0.07), fontsize=7.5, frameon=False)
        axs.set_xscale("log")
        axs.set_xlim(0.8, 600)
        axs.set_ylim(bottom=0)
        ymax = axs.get_ylim()[1]
        marks = [(1, "green", T("ordres 1-3 (mécanique)", "orders 1-3 (mechanics)")), (2, "green", None), (3, "green", None)]
        marks += [(POLE_PAIRS * m, "purple", T("× 15 paires de pôles", "× 15 pole pairs") if m == 1 else None) for m in range(1, 37)]
        marks += [(SLOTS * m, "brown", T("× 27 encoches (à vérifier)", "× 27 slots (to check)") if m == 1 else None) for m in range(1, 21)]
        marks += [(270, "red", T("270 crantage", "270 cogging"))]
        for k, c, lab in marks:
            if k <= 600:
                axs.axvline(k, color=c, lw=1.0 if c in ("red", "green") else 0.6, ls="--",
                            alpha=0.6 if c in ("red", "green") else 0.3, label=lab, zorder=0)
        axs.set_ylim(0, ymax)
        axs.set_xlabel(T("ordre (fois par tour de roue)", "order (times per wheel turn)"), fontsize=9)
        axs.set_ylabel(T("amplitude, % de la moyenne", "amplitude, % of the mean"), fontsize=9)
        axs.set_title(T("spectre d'ordres (vitesse : barres, jusqu'à 45 ; iq : trait, jusqu'à 540)",
                        "order spectrum (speed: bars, up to 45; iq: line, up to 540)"), fontsize=10)
        axs.legend(fontsize=7, ncol=2, loc="upper right")
        axs.tick_params(labelsize=8)

    fig.suptitle(T("Perturbations par position de roue, F103 6427, moyenne synchrone sur tous les tours. 0° = position de la roue "
                   "à la mise sous tension (propre à chaque ligne). Calages : point plein = avant, cercle = arrière",
                   "Disturbances per wheel position, F103 6427, synchronous average over all turns. 0° = wheel position at "
                   "power-up (own to each row). Stalls: filled dot = forward, circle = backward"), fontsize=11, y=1 - 0.15 / (5.2 * n + 0.6))
    fig.savefig(a.out, dpi=110, bbox_inches="tight")
    print(f"\n{a.out}")


if __name__ == "__main__":
    main()
