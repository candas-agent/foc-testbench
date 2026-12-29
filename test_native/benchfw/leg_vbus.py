#!/usr/bin/env python3
"""
Voltage lost by one leg of the F103 board against the bus voltage and the duty: ngspice leg against the switching steps of plant.cpp
(circuit=1), Candas1/simplefoc-work#139. Needs ngspice and the project folder circuit-bras-f103 (leg.py, val.pkl).
  ./leg_vbus.py <folder circuit-bras-f103>
Per line: loss [mV] at each current (MOSFET drop out), then the part that follows the current sign at 3 A.
"""
import pickle
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np

sys.path.insert(0, sys.argv[1]); sys.dont_write_bytecode = True
import leg

I = np.array([-3, -1, -.5, -.25, -.1, .1, .25, .5, 1, 3.])


def model(i, V, D, T=.965e-6, ta=.305e-6, C=2.8e-9, vf=.33, Q=.09e-6, Ts=62.5e-6):
    def ramp(v0, vc, s, t):
        tr = (vc - v0) / s; return ((v0 + vc) / 2 * tr + vc * (t - tr)) if tr < t else v0 * t + s * t * t / 2
    up, dn = T - ta, T + ta
    if i > 0:
        a = ramp(0, -vf, -i / C, up) + ramp(V, -vf, -i / C, dn)
    else:
        h = min(up, Q * D / (1 - D) / -i); a = ramp(0, V + vf, -i / C, up - h) + ramp(V, V + vf, -i / C, dn)
    return D * V - (a + (D * Ts - T + ta) * V) / Ts


def circuit(p, V, D):
    leg.VB = V
    with ThreadPoolExecutor(4) as ex:
        return -leg.curve({**p, "duty": D}, I, ex)[1] - p["rds"] * I


sets = pickle.load(open(sys.argv[1] + "/val.pkl", "rb"))[:2]
print("bus duty       " + "".join(f"{i:8g}" for i in I) + "   sign part")
for V, D in ((20, .5), (26, .5), (36, .5), (42, .5), (26, .3), (26, .7), (26, .85)):
    rows = [("model", np.array([model(i, V, D) for i in I]))] + [(f"ng{k}", circuit({**x[1]["o"], "vb0": x[1]["o"]["vsw"] - .7}, V, D)) for k, x in enumerate(sets)]
    for n, e in rows:
        print(f"{V:3d} {D:4g} {n:6s}" + "".join(f"{1e3 * v:8.0f}" for v in e) + f"{500 * (e[-1] - e[0]):8.0f}")
