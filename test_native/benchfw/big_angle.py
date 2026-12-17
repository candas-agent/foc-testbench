#!/usr/bin/env python3
"""Large angles: does SimpleFOC lose float precision after many turns? Ideal plant (as ideal_check.py), the wheel is
started at a large angle with the simfw command `turns <n>` (the hall counter, and shaft_angle for the open loop
modes, as if the wheel had already turned <n> revolutions), then:
  angle foc (SmoothingSensor, then raw HallSensor ST5): hold, step +20 rad, hold, step back, hold
  angle_openloop: travel +5 rad at velocity_limit 0.5 and 3 rad/s
  velocity foc +-2 rad/s (control: velocity does not use the full angle)
Build the firmware 32 bits like the MCU (see ideal_check.py):
  ARCH="-m32 -msse2 -mfpmath=sse" OBJTAG=dev32 ./build.sh <SimpleFOC dev> <drivers dev> f103-dev
  ./big_angle.py ./simfw_f103-dev_dev32 [angles=0,1e3,...] [key=value ...]
Libraries without the #94 fix (dev): keep adc_empty=0 (default here) so that the calibration has no offset."""
import subprocess, sys, numpy as np
from ideal_check import IDEAL
PI = ["ME0", "VO", "MVP0.4", "MVI1", "MVF0.01", "MLC2", "XF0", "XT0", "XI0", "XS0"]
PP = 15

def sim(cmds, tr):
    p = subprocess.run([fw] + IDEAL + ['adc_empty=0'] + extra, input="\n".join(cmds) + "\n", capture_output=True, text=True)
    return np.genfromtxt(tr, delimiter=',', names=True), p.stdout

def start_angle(turns):
    tr = '/tmp/big_probe.csv'
    d, _ = sim(PI + [f"turns {turns}", "@0.3", f"trace {tr} 1", "@0.02", "trace off"], tr)
    return float(d['shaft_angle'][-1])

def pos(d):  # true mechanical position [rad], relative
    return np.unwrap(d['true_angle']) / PP

def angle_steps(tag, setup, turns, s0):
    tr = '/tmp/big_ang.csv'
    T = [s0, s0 + 20, s0]
    cmds = PI + [f"turns {turns}", "@0.3"] + setup + [f"M{T[0]:.9g}", "ME1", "@2", f"trace {tr} 0.5", "@3",
                                                      f"M{T[1]:.9g}", "@10", f"M{T[2]:.9g}", "@10", "trace off", "ME0"]
    d, _ = sim(cmds, tr)
    t = d['t'] - d['t'][0]; x = pos(d); w = d['true_w']; tg = d['target']
    holds = [(t > 0.5) & (t < 3), (t > 10) & (t < 13), (t > 20)]
    hx = [x[h].mean() for h in holds]
    travel = hx[1] - hx[0]; back = hx[2] - hx[0]
    want = float(tg[holds[1]][-1] - tg[holds[0]][-1])
    sd = max(x[h].std() for h in holds) * 1e3; wmax = max(abs(w[h]).max() for h in holds)
    isd = max(d['true_iq'][h].std() for h in holds)
    print(f"{tag:22} start {s0:12.4f} | travel {travel:8.4f} (cmd {want:8.4f}) back {back*1e3:7.2f} mrad | hold sd {sd:6.2f} mrad "
          f"max|w| {wmax:5.3f} iq sd {isd:5.3f} A "
          f"fault {int(d['fault'].max())}", flush=True)

def openloop(tag, turns, s0, vlim):
    tr = '/tmp/big_ol.csv'
    dist = 5.0; dur = dist / vlim + 3
    cmds = PI + [f"turns {turns}", "@0.3", ("DB1.0" if vlim < 2 else "DB2"), "MT0", f"MLV{vlim}", "MC4", f"M{s0:.9g}", "ME1", "@1",
                 f"trace {tr} 0.5", "@0.5", f"M{s0 + dist:.9g}", f"@{dur}", "trace off", "ME0"]
    d, _ = sim(cmds, tr)
    t = d['t'] - d['t'][0]; x = pos(d); w = d['true_w']
    mv = (t > 1.5) & (t < 0.5 + 0.8 * dist / vlim)
    print(f"{tag:22} start {s0:12.4f} | vlim {vlim:3.1f}: speed {np.median(abs(w[mv])):7.4f} rad/s ({(np.median(abs(w[mv]))/vlim-1)*100:+6.1f} %) "
          f"travel {x[-1]-x[t < 0.5].mean():7.4f} (cmd {dist}) fw shaft_angle end-start {d['shaft_angle'][-1]-d['shaft_angle'][0]:8.4f} "
          f"fault {int(d['fault'].max())}", flush=True)

def velocity(tag, turns, s0, v):
    tr = '/tmp/big_vel.csv'
    cmds = PI + [f"turns {turns}", "@0.3", "MT2", "MC1", f"M{v}", "ME1", "@4", f"trace {tr} 0.5", "@8", "trace off", "ME0"]
    d, _ = sim(cmds, tr)
    w = d['true_w']
    print(f"{tag:22} start {s0:12.4f} | w {w.mean():8.4f} sd {w.std():.4f} est {d['velocity'].mean():8.4f} | fault {int(d['fault'].max())}", flush=True)

if __name__ == "__main__":
    fw = sys.argv[1]
    angles = [0, 1e3, 1e4, 1e5, 1e6, 3e6, 1e7]
    extra = []
    for a in sys.argv[2:]:
        if a.startswith("angles="): angles = [float(v) for v in a[7:].split(",")]
        elif "=" in a: extra.append(a)
    for A in angles:
        for sgn in ((1, -1) if A else (1,)):
            turns = -sgn * round(A / (2 * np.pi))  # sensor_direction of the f103 build is CCW: shaft angle = -hall
            s0 = start_angle(turns)
            print(f"--- {sgn*A:g} rad ({turns} turns)", flush=True)
            angle_steps("angle foc smooth", ["MT2", "MLV3", "MC2"], turns, s0)
            angle_steps("angle foc rawhall", ["ST5", "MT2", "MLV3", "MC2"], turns, s0)
            for vl in (0.5, 3):
                openloop("angle openloop", turns, s0, vl)
            for v in (2, -2):
                velocity(f"velocity foc {v}", turns, s0, v)
