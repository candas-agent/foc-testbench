#!/usr/bin/env python3
"""
Hall edge positions against the true electrical angle, from bemf_coast.py free coasts (no board, reads files only).

During a free coast the phases float: the line voltages are the back-EMF, whose zero crossings give the true
electrical angle without the halls. bemf_coast.py saves, for each coast, the scope capture (<n>.csv) and the hall
edges with the board time (<n>_edges.csv). The two clocks are not synchronised; their offset is found here: a time
offset gives an angle error proportional to the speed, which falls during the coast, while a hall placement error
is a fixed angle. Fitting both over the coast (46 -> 7 Hz el. from 20 rad/s) separates them.

  1. angle theta(t) from the zero crossings of the three line voltages (bemf_coast.angle_speed), made absolute and
     direction independent with the phase of the AB back-EMF: e_AB = K w cos(theta) (w signed);
  2. each hall edge k (6 per electrical turn, count mod 6) at board time t_j: theta(t_j + dt) = p_k, least squares
     on dt (grid + refine) and the 6 positions p_k; the residual sd is the edge jitter;
  3. the 6 positions [deg el.] sorted from the A rising edge zone, their errors vs a 60 deg grid (common offset
     removed), the spacings and the 1x / 2x / 3x harmonics of the spacings (the 2x line of #77).
Forward and backward coasts are reported apart (hall hysteresis / delay show as a difference).

  python tools/hall_bemf.py C:/Dev/data/2026-12-16/bemf_coast_1{0..6}.csv [--cal-vdiv 5] [--fmin 7]
"""
import argparse
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bemf_coast import angle_speed, apply_cal, coast_start, hermite, line_voltages, load_csv, smooth  # noqa: E402


def scope_angle(t, chs, chans="A,B,C", fmin=7.0, guard=0.005, smooth_s=1e-4):
    """crossing times tk, absolute electrical angle thk [rad] (e_AB = K w cos(theta)), signed speed wk, direction"""
    t0 = coast_start(t, chs)
    sel = t >= (t0 + guard if t0 is not None else t[0])
    t, chs = t[sel], [c[sel] for c in chs]
    dt = float(np.median(np.diff(t)))
    n = max(1, int(round(smooth_s / dt)) | 1)
    lines = {k: smooth(v, n) for k, v in line_voltages(chs, "ground", chans).items()}
    # a DC offset on a line voltage (scope zero, probe) moves its zero crossings by offset / amplitude: an angle error
    # that grows as the coast slows down (0.1 V is ~3 deg at 7 Hz el. on the 6427). Fit each line on the angle (1st,
    # 5th, 7th harmonics + constant), remove the constant, find the crossings again.
    offs = {k: 0.0 for k in lines}
    for _ in range(4):
        tk, thk, wk = angle_speed(t, [v - offs[k] for k, v in lines.items()], fmin)
        m = (t >= tk[0]) & (t <= tk[-1])
        th, w = hermite(tk, thk, wk, t[m])
        for k, v in lines.items():
            X = np.c_[w * np.cos(th), w * np.sin(th), w * np.cos(5 * th), w * np.sin(5 * th), w * np.cos(7 * th),
                      w * np.sin(7 * th), np.ones(m.sum())]
            c, *_ = np.linalg.lstsq(X, v[m], rcond=None)
            offs[k] = float(c[-1])
    lines = {k: v - offs[k] for k, v in lines.items()}
    # direction: the crossings always count up; the line order tells the sign. Fit AB with both signs, keep the best
    best = None
    for s in (1, -1):
        X = np.c_[s * w * np.cos(s * th), s * w * np.sin(s * th), np.ones(m.sum())]
        c, res, *_ = np.linalg.lstsq(X, lines["AB"][m], rcond=None)
        # the other lines must follow AB by -120 / +120 deg in the same convention
        r = 0.0
        for name, sh in (("BC", -2 * math.pi / 3), ("AC", -math.pi / 3)):
            if name in lines:
                Y = np.c_[s * w * np.cos(s * th + sh), s * w * np.sin(s * th + sh), np.ones(m.sum())]
                Y = Y @ np.array([c[0], c[1], 0]) + 0
                r += float(np.mean((lines[name][m] - lines[name][m].mean() - (Y - Y.mean())) ** 2))
        if best is None or r < best[0]:
            best = (r, s, c)
    _, s, c = best
    phi = math.atan2(-c[1], c[0])   # a cos x + b sin x = K cos(x + phi)
    return tk, s * thk + phi, s * wk, s, offs


def fit_edges(tk, thk, wk, te, ce, dts):
    """dt (board time + dt = scope time) and the 6 edge angles: least squares over a grid of dt then refined"""
    k6 = (ce.astype(int) % 6)

    def cost(dt):
        x = te + dt
        m = (x >= tk[0]) & (x <= tk[-1])
        if m.sum() < 12:
            return None
        th = hermite(tk, thk, wk, x[m])[0]   # cubic between crossings: the coast decelerates
        p, r = np.zeros(6), []
        for k in range(6):
            sel = k6[m] == k
            if not sel.any():
                return None
            a = th[sel]
            ref = a[0]
            d = (a - ref + math.pi) % (2 * math.pi) - math.pi
            p[k] = ref + d.mean()
            r.append(d - d.mean())
        r = np.concatenate(r)
        return float(np.mean(r ** 2)), p, int(m.sum()), float(r.std())

    grid = [(cost(d), d) for d in dts]
    grid = [(c, d) for c, d in grid if c is not None]
    c0, d0 = min(grid, key=lambda x: x[0][0])
    step = dts[1] - dts[0]
    for _ in range(40):
        step /= 3
        for d in (d0 - step, d0 + step):
            c = cost(d)
            if c is not None and c[0] < c0[0]:
                c0, d0 = c, d
    return d0, c0[1], c0[2], c0[3], k6


def analyse(path, a):
    t, chs = load_csv(path)
    if a.cal_vdiv:
        chs, _ = apply_cal(chs, a.cal_vdiv)
    tk, thk, wk, sgn, offs = scope_angle(t, chs, a.chans, a.fmin)
    e = np.genfromtxt(path[:-4] + "_edges.csv", delimiter=",", names=True)
    te, ce = np.asarray(e["t_s"], float), np.asarray(e["hall_count"], float)
    # coarse offset range: the edges cover the drive end + the coast; the scope window ends at the forced trigger
    span = np.arange(tk[0] - te[-1] - 0.05, tk[-1] - te[0] + 0.05, 2e-4)
    dt, p, n, jit, k6 = fit_edges(tk, thk, wk, te, ce, span)
    pos = np.degrees(p) % 360
    # speed check: mean error of each edge in the fast / slow half of the coast (a per-hall delay or a wrong scope
    # angle moves with the speed; a placement error does not)
    x = te + dt
    m = (x >= tk[0]) & (x <= tk[-1])
    th, w = hermite(tk, thk, wk, x[m])
    f = np.abs(w) / 2 / math.pi
    fs = float(np.median(f))
    split = np.full((2, 6), np.nan)
    for b, sel_f in enumerate((f >= fs, f < fs)):
        for k in range(6):
            sel = sel_f & (k6[m] == k)
            if sel.any():
                split[b, k] = math.degrees(((th[sel] - p[k] + math.pi) % (2 * math.pi) - math.pi).mean())
    order = np.argsort(pos)
    return dict(offs=offs, split=split[:, order], f_split=fs, file=os.path.basename(path), dir=sgn, dt=dt, n=n, jitter_deg=math.degrees(jit), pos=pos,
                f0=abs(wk[0]) / 2 / math.pi, f1=abs(wk[-1]) / 2 / math.pi)


def pattern(pos):
    """6 edge angles [deg] -> sorted angles, errors vs the best 60 deg grid, spacings, spacing harmonics 1..3"""
    s = np.sort(pos % 360)
    grid = np.arange(6) * 60.0
    off = math.degrees(np.angle(np.mean(np.exp(1j * np.radians(s - grid)))))
    err = (s - grid - off + 180) % 360 - 180
    sp = np.diff(np.r_[s, s[0] + 360])
    h = np.abs(np.fft.fft(sp - 60))[1:4] / 3
    h[2] /= 2
    return s, off, err, sp, h


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("csv", nargs="+", help="bemf_coast.py captures (<n>.csv with <n>_edges.csv)")
    p.add_argument("--chans", default="A,B,C")
    p.add_argument("--cal-vdiv", type=float, help="V/div of the captures, to apply rigol_cal.json (offsets only matter)")
    p.add_argument("--fmin", type=float, default=7.0, help="lowest electrical frequency used [Hz]")
    a = p.parse_args()
    runs = []
    for path in [c for c in a.csv if not c.endswith("_edges.csv")]:
        try:
            r = analyse(path, a)
        except (ValueError, OSError) as e:
            print(f"{os.path.basename(path)}: {e}")
            continue
        s, off, err, sp, h = pattern(r["pos"])
        r.update(sorted=s, off=off, err=err, sp=sp, h=h)
        runs.append(r)
        print(f"{r['file']:20s} {'fwd' if r['dir'] > 0 else 'bwd'} {r['f0']:.0f}->{r['f1']:.0f} Hz, {r['n']} edges, "
              f"clock offset {r['dt'] * 1e3:+.2f} ms, jitter {r['jitter_deg']:.2f} deg | edges "
              + " ".join(f"{x:6.1f}" for x in s) + " | spacing " + " ".join(f"{x:5.1f}" for x in sp)
              + f" | h1 {h[0]:.2f} h2 {h[1]:.2f} h3 {h[2]:.2f}")
        print(f"{'':20s}     line offsets " + " ".join(f"{k} {v:+.3f} V" for k, v in r["offs"].items())
              + f"; error above / below {r['f_split']:.0f} Hz: " + " ".join(f"{x:+5.2f}" for x in r["split"][0])
              + " / " + " ".join(f"{x:+5.2f}" for x in r["split"][1]))
    for d, name in ((1, "forward"), (-1, "backward")):
        R = [r for r in runs if r["dir"] == d]
        if not R:
            continue
        S = np.array([r["sorted"] for r in R])
        sp = np.array([r["sp"] for r in R])
        H = np.array([r["h"] for r in R])
        print(f"{name} ({len(R)} coasts): edges " + " ".join(f"{x:6.1f}" for x in S.mean(0)) + " (sd "
              + " ".join(f"{x:.2f}" for x in S.std(0)) + ") | spacing " + " ".join(f"{x:5.1f}" for x in sp.mean(0))
              + f" | h1 {H[:, 0].mean():.2f} h2 {H[:, 1].mean():.2f} h3 {H[:, 2].mean():.2f}")


if __name__ == "__main__":
    main()
