#!/usr/bin/env python3
"""Compares two traces of loopfoc_equiv: compare.py ref.bin new.bin. Same value = same number (0 and -0 are equal, NaN = NaN)."""
import sys
import numpy as np

NAMES = "uq ud iq id ua ub uc current_sp el_angle velocity angle monitor".split()
T = np.dtype([("seed", "<i4"), ("step", "<i4"), ("v", "<f4", 12), ("t", "<u4", 2)])
a, b = (np.fromfile(f, T) for f in sys.argv[1:3])
assert len(a) == len(b) > 0, (len(a), len(b))
same = (a["v"] == b["v"]) | (np.isnan(a["v"]) & np.isnan(b["v"]))
nan = np.isnan(a["v"]).any(axis=1).sum()
print(f"{len(a)} steps, {len(set(a['seed']))} scenarios, {nan} steps with NaN in the reference")
for i, n in enumerate(NAMES):
    d = ~same[:, i]
    if d.any():
        k = np.argmax(d)
        print(f"  {n}: {d.sum()} differ, first seed {a['seed'][k]} step {a['step'][k]}: {a['v'][k, i]!r} {b['v'][k, i]!r}, "
              f"max {np.nanmax(np.abs(a['v'][d, i] - b['v'][d, i]))}")
dt = np.abs(a["t"].astype("i8") - b["t"].astype("i8"))
print("motor values:", "identical" if same.all() else "DIFFERENT", "| loop times [us]: max difference", dt.max(), "mean", dt.mean())
sys.exit(not same.all())
