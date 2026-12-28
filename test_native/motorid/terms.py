#!/usr/bin/env python3
"""Looks on the PC for more effects than the board computes: here one dead time per phase, from what the board sees
(records of ./bench <dir>). python3 terms.py <dir>/*.txt. Hall angles are those of the bench motor model."""
import os
import sys

import numpy as np

TS, VBUS, STILL, BLOCK = 62.5e-6, 26.0, 19200, 8   # period, bus, periods of the still test (not used), periods per line
CLARKE = np.array([[2 / 3, -1 / 3, -1 / 3], [0, 3 ** -.5, -3 ** -.5]])

lower = {}                                         # Hall code (A = 1, B = 2, C = 4) -> angle where its sector starts
for k in range(6):
    on = lambda start: (60 + 60 * k - start + 720) % 360 < 180
    lower[on(30) * 1 + on(270) * 2 + on(150) * 4] = np.radians(30 + 60 * k)


def axis(x, th, q):
    a, b = (x @ CLARKE.T).T
    return -a * np.sin(th) + b * np.cos(th) if q else a * np.cos(th) + b * np.sin(th)


def fit(z):
    n, k = len(z), np.arange(len(z))
    i = z[:, :2] / 512
    i = np.c_[i, -i.sum(1)]
    v = np.zeros((n, 3))
    v[1:] = z[:-1, 3:] / 32768 * VBUS                                   # compare values are used one period later
    # angle: even steps between two Hall edges; speed: straight line between the middles of the intervals
    sector = np.unwrap([lower[int(h)] for h in z[:, 2]])
    e = np.flatnonzero(np.abs(np.diff(sector)) > .5) + 1
    angle = np.where(np.diff(sector)[e - 1] > 0, sector[e], sector[e - 1])
    th, dt = np.interp(k, e - .5, angle), np.diff(e)
    slope = np.diff(angle) / dt
    w = np.interp(k, (e[1:] + e[:-1]) / 2, slope) / TS
    seg = np.clip(np.searchsorted(e, k, "right") - 1, 0, len(dt) - 1)
    im = np.vstack([(i[1:] + i[:-1]) / 2, i[-1:]])                      # mean current of the period
    use = (k >= e[0]) & (k < e[-1]) & (dt[seg] < 400) & (np.abs(slope[seg]) > 0) & (np.abs(im).min(1) > .2)
    mid = th + .5 * w * TS
    g = np.arange(0, n - BLOCK, BLOCK)
    mean = lambda x: np.add.reduceat(x, g)[:-1] / BLOCK
    ok = np.minimum.reduceat(use.astype(int), g)[:-1] > 0
    iq = axis(i, th, True)
    dead = [mean(axis(np.sign(im) * np.eye(3)[p], mid, True)) * VBUS / TS for p in range(3)]
    A = np.stack([mean(axis(im, mid, True)), (iq[g[1:]] - iq[g[:-1]]) / (BLOCK * TS), mean(w),
                  mean(w * axis(im, mid, False))] + dead, 1)[ok]
    y = mean(axis(v, mid, True))[ok]
    x = np.linalg.lstsq(A, y, rcond=None)[0]
    left = y - A @ x
    return x[4:] * 1e6, np.sqrt(left.var() * np.diag(np.linalg.inv(A.T @ A)))[4:].max() * 1e6, left.std()


for f in sys.argv[1:]:
    z = np.loadtxt(f, ndmin=2)
    if len(z) < STILL + 24000 or len(set(z[STILL:, 2])) < 6:           # test stopped, or wheel that did not turn
        continue
    d, sd, left = fit(z[STILL:])
    print("%-28s dead time A %.2f  B %.2f  C %.2f us (+-%.2f)  left %.0f mV" % (os.path.basename(f)[:-4], *d, sd, left * 1e3))
