#!/usr/bin/env python3
"""Refit a charac_run.py openloop run offline from its raw reads (<out>_ol.npz, saved since 2026-12-17), with the fit
variants used to look for the KV bias of Candas1/simplefoc-work#93:
  default      as charac_run (L by grid, D by the torque spread)
  --L <H>      L fixed (e.g. the DE-5000 value), D still by the torque spread
  --D <s>      read delay fixed
No board access: reads the file only.
  python tools/ol_refit.py data/<run>_ol.npz [--L 0.358e-3] [--D 300e-6] [--kv-ref 17.17]"""
import argparse, json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import charac_run as cr


def load(path):
    z = np.load(path)
    dt = json.loads(str(z["dt"])) or None
    pts, j = [], 0
    while f"I{j}" in z:
        keys = [k for k in cr.OL_RAW if f"{k}{j}" in z]
        rows = [dict(zip(keys, vals)) for vals in zip(*(z[f"{k}{j}"] for k in keys))]
        pts.append((float(z[f"I{j}"]), float(z[f"w{j}"]), rows))
        j += 1
    return dt, pts


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("npz"); p.add_argument("--pp", type=int, default=15)
    p.add_argument("--L", type=float); p.add_argument("--D", type=float)
    p.add_argument("--R", type=float, help="R in place of the deadtime fit (with the MOSFET)")
    p.add_argument("--dt-json", help="deadtime results if the npz has none (runs of 17/12 before the fix)")
    p.add_argument("--kv-ref", type=float, default=17.17)
    a = p.parse_args()
    dt, raw = load(a.npz)
    if a.dt_json:
        with open(a.dt_json) as f: dt = json.load(f)["deadtime"]
    if a.R is not None: dt["R"] = a.R
    pts = [cr.ol_point(rows, a, dt, I, w) for I, w, rows in raw]
    res = cr.ol_fit(pts, a, L_fixed=a.L, D_fixed=a.D)
    print(f"KV {res['kv']:.3f} ({(res['kv'] / a.kv_ref - 1) * 100:+.2f} % on {a.kv_ref}), L {res['L'] * 1e3:.3f} mH, "
          f"D {res['delay_us']:.0f} us, tc {res['tc']:.4f}, B {res['B']:.5f}, resid {res['emf_rel_resid'] * 100:.2f} %")


if __name__ == "__main__":
    main()
