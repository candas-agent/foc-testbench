#!/usr/bin/env python3
"""
Dead-time compensation shape and current quality on the model (no board): velocity loop on the halls (soft PI),
true phase current and true iq against the true rotor angle. Per case, speed and load: distortion of ia (harmonics
2..13 / fundamental), 6th harmonic of iq (torque ripple of the dead time) and speed spread.
Shapes: none (D0), library linear ramp (D<Ud> DT<th>), physical shape (DT < 0: knee, library built with the
experiment of libs/foc-dtshape, binary simfw_shape).
  python3 dt_shape.py
"""
import os
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = {  # name: (binary, firmware commands)
    "none": ("simfw", ["D0"]),
    "ramp DT0.09": ("simfw", ["D0.72", "DT0.09"]),
    "ramp DT0.24": ("simfw", ["D0.72", "DT0.24"]),
    "physical i0 0.09": ("simfw_shape", ["D0.72", "DT-0.09"]),
    "hard sign (MESC)": ("simfw", ["D0.72", "DT0.001"]),  # MESC: fixed duty step by current sign (setpoints here)
}
# "good board": effective dead time 0.3 us (tsw -0.53 us), phase node 0.5 nF, shunt + amplifier noise 0.02 A.
# tools/charac_run.py deadtime on this profile (2026-12-10): Ud 0.135 V, i0 0.042 A.
GOOD = ["tsw=-0.53e-6", "coss=0.5e-9", "noise=0.02"]
CASES_GOOD = {
    "none": ("simfw", ["D0"]),
    "ramp DT0.042": ("simfw", ["D0.135", "DT0.042"]),
    "ramp DT0.11": ("simfw", ["D0.135", "DT0.11"]),
    "physical i0 0.042": ("simfw_shape", ["D0.135", "DT-0.042"]),
    "hard sign (MESC)": ("simfw", ["D0.135", "DT0.001"]),
}
MODEL = []


def mesc_cases(ud, i0):
    """Sign taken from the measured currents as in MESC (DM1 + XL0: unfiltered dq currents, noise included) vs the
    setpoints. XL0 also removes the current filter of the PI loop: every case of this set runs with XL0."""
    raw = ["XL0"]
    return {
        "none": ("simfw", raw + ["D0"]),
        "hard, setpoints": ("simfw", raw + [f"D{ud}", "DT0.001"]),
        "hard, measured": ("simfw", raw + [f"D{ud}", "DT0.001", "DM1"]),
        "phys, setpoints": ("simfw_shape", raw + [f"D{ud}", f"DT-{i0}"]),
        "phys, measured": ("simfw_shape", raw + [f"D{ud}", f"DT-{i0}", "DM1"]),
    }
POINTS = [(2, 0), (5, 0), (2, 0.3), (5, 0.3)]  # speed [rad/s], load [Nm]


def harm(ang, y, n=13):
    X = np.column_stack([np.ones_like(ang)] + [f(k * ang) for k in range(1, n + 1) for f in (np.cos, np.sin)])
    c, *_ = np.linalg.lstsq(X, y, rcond=None)
    return np.hypot(c[1::2], c[2::2])  # amplitudes of harmonics 1..n


def hf_rms(ang, y, n=13):
    """rms of what the harmonics 0..n do not explain: the broadband part (buzz) up to the trace Nyquist rate"""
    X = np.column_stack([np.ones_like(ang)] + [f(k * ang) for k in range(1, n + 1) for f in (np.cos, np.sin)])
    c, *_ = np.linalg.lstsq(X, y, rcond=None)
    return float(np.std(y - X @ c))


def run(case, w, tl):
    b, cmds = CASES[case]
    with tempfile.TemporaryDirectory() as d:
        tr = os.path.join(d, "t.csv")
        sc = ["ME0", "XH0", "MT2", "MC1", "MVP0.2", "MVI0.3", "MR0.48", *cmds, f"M{w}", "ME1", "@4",
              f"trace {tr} 0.23", "@3", "trace off", "ME0", "quit"]
        subprocess.run([os.path.join(HERE, b), "stamp=0", "echo=0", f"tl={tl}", *MODEL], input="\n".join(sc) + "\n",
                       capture_output=True, text=True, timeout=600)
        x = np.genfromtxt(tr, delimiter=",", names=True)
    ha = harm(x["true_angle"], x["true_ia"])
    hq = harm(x["true_angle"], x["true_iq"], 13)
    return dict(thd=np.sqrt(np.sum(ha[1:] ** 2)) / ha[0], fund=ha[0], iq6=hq[5], hf=hf_rms(x["true_angle"], x["true_iq"]), iq=np.mean(x["true_iq"]),
                wsd=np.std(x["true_w"]), w=np.mean(x["true_w"]))


def main():
    global CASES, MODEL
    import sys
    if "--board" in sys.argv and sys.argv[sys.argv.index("--board") + 1] == "good":
        CASES, MODEL = CASES_GOOD, GOOD
    if "--extra" in sys.argv:  # model parameters added to every case, e.g. --extra loop_jit=0.01
        MODEL = MODEL + [a for a in sys.argv[sys.argv.index("--extra") + 1:] if "=" in a]
    if "--mesc" in sys.argv:  # MESC-like sign source: measured currents
        CASES = mesc_cases(0.135, 0.042) if MODEL else mesc_cases(0.72, 0.09)
    jobs = [(c, w, tl) for c in CASES for (w, tl) in POINTS]
    with ThreadPoolExecutor(max_workers=os.cpu_count()) as ex:
        res = dict(zip(jobs, ex.map(lambda j: run(*j), jobs)))
    print("case               " + "".join(f"  {w:g} rad/s {tl:g} Nm".ljust(30) for w, tl in POINTS))
    for c in CASES:
        print(f"{c:18s}" + "".join(
            f"  THD {r['thd']*100:3.0f}% iq6 {r['iq6']*1000:3.0f}mA hf {r['hf']*1000:3.0f}mA".ljust(30)
            for r in (res[(c, w, tl)] for w, tl in POINTS)))
    print("iq mean [A]: " + ", ".join(f"{w:g}/{tl:g}: {res[(next(iter(CASES)), w, tl)]['iq']:.2f}" for w, tl in POINTS))


if __name__ == "__main__":
    main()
