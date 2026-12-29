#!/usr/bin/env python3
"""
Torque ripple left in the audible band on the F103 6427 model, before and after each improvement (model only).

  OBJTAG=classic EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL" ./build.sh <Arduino-FOC 5cfdabf> <drivers 1f67e02> f103
  OBJTAG=formula EXTRA_DEFS=(same)                                  ./build.sh <Arduino-FOC 195329a> <drivers 1f67e02> f103
  ./audible_ripple.py [--speeds 0 2 5 10 20] [--cases base fast ...] [--seeds 2] [--json out.json] [--set key=value ...]

Each run: speed control on the halls (0: torque mode, target 0, wheel at rest), 3 s to settle, then the true torque of
the model every 7.8 us (1/8 PWM period) for 4 s. Printed per case, mean over the seeds:
  band   torque ripple between 100 Hz and 10 kHz [mNm rms] (the PWM line at 16 kHz is apart: `pwm`, 12-20 kHz)
  A      the same spectrum with the A weighting of the ear, 20 Hz - 10 kHz, in dB against the first case
The model stops at the torque: how the wheel and its support turn it into sound is not in it, so A assumes the same
transmission at every frequency. Cogging and the harmonics of the magnets are not modelled (h5 / h7 are 0).
"""
import argparse
import json
import os
import subprocess
import tempfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.signal import welch

HERE = os.path.dirname(os.path.abspath(__file__))
REC_US = 7.8125
CLASSIC = "D0.367;DT0.277"      # charac_run values for the board (#7)
FORMULA = "D0.43;DT0.13"        # fitted on circuit=1 (#7)
FAST = {"loop_us": 62.5, "loop_comp_us": 0}   # the calculation fits in the period (integer firmware)
FASTCMD = "MCD15"               # move() 1000 times a second, as the integer firmware


def gains(a, b=0.0):
    """relative error left on A / B after the calibrated constants"""
    return {"gaina": (1 + a) * 0.0108 / 0.008 - 1, "gainb": (1 + b) * 0.0114 / 0.008 - 1}


E4 = gains(0.04)                 # A reads 4 % too high against B (#99: 1 to 6 %, not settled)
MOS = gains(0.55)                # one MOSFET replaced by a 13 mOhm one (#139)
HALL0 = {k: 0 for k in ("hoff", "hea", "heb", "hec", "hda", "hdb", "hdc", "hjit")}   # halls exactly placed, no jitter
DT0 = {"tsw": -0.625e-6, "tasym": 0, "qboot": 0, "coss": 0}   # no loss in the dead time
N0 = 0.085                       # board noise, uncalibrated read amps (0.063 A real)
AVG = {"noise": N0 / 2.5}        # 10 conversions averaged: noise divided by 2 to 3 (#106)
# name: (binary, commands, model keys)
CASES = {
    "base": ("classic", "", E4),
    "classic": ("classic", CLASSIC, E4),
    "formula": ("formula", FORMULA, E4),
    "gains": ("classic", "", gains(0)),
    "avg": ("classic", "", {**E4, **AVG}),
    "fast": ("classic", FASTCMD, {**E4, **FAST}),
    "fast_classic": ("classic", FASTCMD + ";" + CLASSIC, {**E4, **FAST}),
    "fast_formula": ("formula", FASTCMD + ";" + FORMULA, {**E4, **FAST}),
    "fast_avg": ("classic", FASTCMD, {**E4, **FAST, **AVG}),
    "all3": ("formula", FASTCMD + ";" + FORMULA, {**gains(0), **FAST}),
    "all4": ("formula", FASTCMD + ";" + FORMULA, {**gains(0), **FAST, **AVG}),
    # what each error source weighs, taken alone out of the base
    "base_nonoise": ("classic", "", {**E4, "noise": 0}),
    "base_nojit": ("classic", "", {**E4, "hjit": 0}),
    "fast_nonoise": ("classic", FASTCMD, {**E4, **FAST, "noise": 0}),
    "base_nohall": ("classic", "", {**E4, **HALL0}),
    "base_nodt": ("classic", "", {**E4, **DT0}),
    "base_perfect": ("classic", "", {**gains(0), "noise": 0, "offa": 0, "offb": 0, **HALL0, **DT0}),
    "all3_nohall": ("formula", FASTCMD + ";" + FORMULA, {**gains(0), **FAST, **HALL0}),
    "fast_move16k": ("classic", "", {**E4, **FAST}),
    # longer filter on the measured currents (tuneCurrentController sets 0.32 ms for 100 Hz)
    "base_lpf1": ("classic", "XL0.001", E4),
    "base_lpf2": ("classic", "XL0.002", E4),
    "fast_lpf0": ("classic", FASTCMD + ";XL0", {**E4, **FAST}),
    "fast_lpf1": ("classic", FASTCMD + ";XL0.001", {**E4, **FAST}),
    "all3_lpf1": ("formula", FASTCMD + ";XL0.001;" + FORMULA, {**gains(0), **FAST}),
    # one MOSFET replaced
    "mos": ("classic", "", MOS),
    "mos_gains": ("classic", "", gains(0)),
}


def aweight(f):
    f2 = np.maximum(f, 1e-3) ** 2
    r = 12194**2 * f2**2 / ((f2 + 20.6**2) * np.sqrt((f2 + 107.7**2) * (f2 + 737.9**2)) * (f2 + 12194**2))
    return r * 10 ** (2.0 / 20)


def run(job):
    case, speed, seed, extra, keep = job
    tag, cmds, keys = CASES[case]
    d = tempfile.mkdtemp(prefix="aud_")
    raw = os.path.join(d, "r.bin")
    ctl = ["MC0", "M0"] if speed == 0 else ["MC1", "M0"]
    L = ["ME0", "VO", "XF0", "XT0", "XS0", "MLU12", "MLV40", "MLC2.5", "XI0", "MT2", *ctl, "ST0", "DM0", "D0", "MVP0.2", "MVI0.3", "MVF0.01"]
    L += [c for c in cmds.split(";") if c] + [f"M{speed:g}", "@0.2", "ME1", "@3", f"rec {raw} {REC_US}", "@4", "rec off", "?", "quit"]
    open(os.path.join(d, "s.txt"), "w").write("\n".join(L) + "\n")
    kv = {"circuit": 1, "seed": 1345 + 1000 * seed, **keys, **extra}
    p = subprocess.run([os.path.join(HERE, "simfw_f103_" + tag), "script=" + os.path.join(d, "s.txt")] + [f"{k}={v}" for k, v in kv.items()],
                       capture_output=True, text=True)
    st = [x for x in p.stdout.splitlines() if "# enabled" in x]
    x = np.fromfile(raw, np.float32).reshape(-1, 4) if os.path.exists(raw) else np.zeros((0, 4))
    if not st or "enabled 1 fault 0" not in st[-1] or len(x) < 1000:
        return {"case": case, "speed": speed, "seed": seed, "bad": (st or [p.stdout[-300:] + p.stderr[-300:]])[-1]}
    fs = 1e6 / REC_US
    f, P = welch(x[:, 0].astype(float), fs, nperseg=1 << 16, detrend="constant")
    _, Pd = welch(x[:, 1].astype(float), fs, nperseg=1 << 16, detrend="constant")
    df = f[1] - f[0]
    W = aweight(f) ** 2
    rms = lambda S, a, b: float(np.sqrt(S[(f >= a) & (f < b)].sum() * df))
    r = {"case": case, "speed": speed, "seed": seed, "w": float(x[:, 3].mean()), "wsd": float(x[:, 3].std()), "iq": float(x[:, 2].mean()),
         "low": 1e3 * rms(P, 0, 100), "band": 1e3 * rms(P, 100, 1e4), "b1": 1e3 * rms(P, 100, 500), "b2": 1e3 * rms(P, 500, 3000),
         "b3": 1e3 * rms(P, 3000, 1e4), "pwm": 1e3 * rms(P, 12e3, 20e3), "A": 1e3 * rms(P * W, 20, 1e4), "Ad": 1e3 * rms(Pd * W, 20, 1e4)}
    if keep:
        r["f"] = f[f < 2.1e4].tolist(); r["P"] = P[f < 2.1e4].tolist()
    subprocess.run(["rm", "-rf", d])
    return r


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--speeds", type=float, nargs="+", default=[0, 2, 5, 10, 20])
    ap.add_argument("--cases", nargs="+", default=["base", "classic", "formula", "gains", "avg", "fast", "fast_classic", "fast_formula", "fast_avg", "all3", "all4"])
    ap.add_argument("--seeds", type=int, default=2)
    ap.add_argument("--json")
    ap.add_argument("--set", nargs="*", default=[], help="model keys for every case (circuit=0: the reference power stage)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    a = ap.parse_args()
    extra = {k: float(v) for k, v in (s.split("=") for s in a.set)}
    jobs = [(c, v, s, extra, bool(a.json)) for v in a.speeds for c in a.cases for s in range(a.seeds)]
    with ProcessPoolExecutor(a.jobs) as ex:
        R = list(ex.map(run, jobs))
    if a.json:
        json.dump(R, open(a.json, "w"))
    for v in a.speeds:
        print(f"\n{v:g} rad/s   torque [mNm rms]\n{'case':14s} {'band':>6s} {'+-':>5s} | {'.1-.5k':>6s} {'.5-3k':>6s} {'3-10k':>6s} {'<100Hz':>7s} {'pwm':>6s} | {'A dB':>6s} {'Aid dB':>6s} | {'w sd':>6s} {'iq':>6s}")
        ref = None
        for c in a.cases:
            r = [x for x in R if x["case"] == c and x["speed"] == v]
            bad = [x for x in r if "bad" in x]
            if bad:
                print(f"{c:14s} FAILED {bad[0]['bad'][:150]}"); continue
            m = {k: np.mean([x[k] for x in r]) for k in ("band", "b1", "b2", "b3", "low", "pwm", "A", "Ad", "wsd", "iq", "w")}
            ref = ref or m
            print(f"{c:14s} {m['band']:6.2f} {np.std([x['band'] for x in r]):5.2f} | {m['b1']:6.2f} {m['b2']:6.2f} {m['b3']:6.2f} {m['low']:7.2f} {m['pwm']:6.2f} | "
                  f"{20 * np.log10(m['A'] / ref['A']):6.1f} {20 * np.log10(m['Ad'] / ref['Ad']):6.1f} | {m['wsd']:6.3f} {m['iq']:6.3f}  w {m['w']:.2f}")
