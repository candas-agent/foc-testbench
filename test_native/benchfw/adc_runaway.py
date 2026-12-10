#!/usr/bin/env python3
"""
Does the drive run away when the ADC window ends past the compare edge (high duty, high speed)? Model only.
Velocity loop with foc_current, simulator-only limits lifted (MLU14, XS0: the bench cuts at 15 rad/s and 4 V, where
the duty stays <= ~0.61), targets 10 -> 45 rad/s (or reversed with <case>_rev), sampling point 0.98, GD32 window
(sampling_sim.py). Per 3 s: true speed, true |i|, measured iq, voltages, largest |ib| read. Cases: ideal ADC, window
with sample-and-hold tau 0 / 0.3 / 1 us, overcurrent cut off (XI0), flipped rail sign (adc_rail < 0).
  python3 adc_runaway.py [case ...]      traces in $TMPDIR
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

B = os.path.join(os.path.dirname(os.path.abspath(__file__)), "simfw")
D = tempfile.gettempdir()
WIN = ["adc_tsamp=1.25e-6", "adc_tconv=0.31e-6"]
def run(name, extra, pre=(), sp=0.98, targets=(10, 20, 30, 38, 42, 45), hold=3):
    tr = os.path.join(D, f"adc_runaway_{name}.csv")
    steps = []
    for v in targets: steps += [f"M{v}", f"@{hold}"]
    sc = [f"set adc_sp={sp}", "ME0", "XH0", "XS0", "MT2", "MC1", "MLU14", *pre, "M0", "ME1", f"trace {tr} 1", *steps, "trace off", "?", "ME0", "quit"]
    out = subprocess.run([B, "stamp=1", "echo=0", *extra], input="\n".join(sc) + "\n", capture_output=True, text=True).stdout
    d = np.genfromtxt(tr, delimiter=",", names=True)
    msgs = [l.strip() for l in out.splitlines() if any(k in l.lower() for k in ("overcurrent", "disabled", "cut", "fault"))][:3]
    itrue = np.hypot(d["true_id"], d["true_iq"])
    print(f"== {name}: {' '.join(extra)} {' '.join(pre)}")
    for t0 in np.arange(0, d["t"].max() - d["t"].min(), 3.0):
        m = (d["t"] - d["t"].min() >= t0) & (d["t"] - d["t"].min() < t0 + 3)
        if not m.any(): continue
        print(f"  {t0:4.0f}-{t0+3:2.0f} s: en {d['enabled'][m].min():.0f} w true {d['true_w'][m].mean():6.2f} (max {d['true_w'][m].max():6.2f}) "
              f"|i| true mean {itrue[m].mean():5.2f} max {itrue[m].max():6.2f} A, iq meas {d['iq'][m].mean():6.2f}, uq {d['uq'][m].mean():6.2f}, ud {d['ud'][m].mean():6.2f}, "
              f"|ib| meas max {np.abs(d['ib'][m]).max():6.1f}")
    print("  ", msgs)
cases = {
 "ideal": ([], []),
 "win_tau0": (WIN, []),
 "win_tau0.3": (WIN + ["adc_tau=0.3e-6"], []),
 "win_tau1": (WIN + ["adc_tau=1e-6"], []),
 "win_tau0_nocut": (WIN, ["XI0"]),
 "flip_tau0": (WIN + ["adc_rail=-82.5"], []),
 "flip_tau1": (WIN + ["adc_rail=-82.5", "adc_tau=1e-6"], []),
 "flip_tau0_nocut": (WIN + ["adc_rail=-82.5"], ["XI0"]),
}
sel = sys.argv[1:] or list(cases)
for k in sel:
    if k.endswith("_rev"):
        b = k[:-4]; run(k, *cases[b], targets=(-10, -20, -30, -38, -42, -45))
    else: run(k, *cases[k])
