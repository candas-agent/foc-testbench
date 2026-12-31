#!/usr/bin/env python3
"""MotorCharacteriser (trial, Candas1/simplefoc-work#139) on the four motors of the bench: hoverboard wheel 6427, 5065, and two gimbal motors never
run yet, iPower GM5208-12 (AS5048A) and Makerbase YT2804 (AS5600). Several current sensors and variants of what their data sheets do not give.
  python3 own_motors.py --lib ../Arduino-FOC --sim ../arduino-foc-sim [--motors GM5208,YT2804] [--boards fine,ESC1] [--kinds 1,2,3,4] [--periods 2] [--starts 4] [--show]"""
import argparse
import math
import os
import random
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(base.HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--motors", default="wheel,5065,GM5208,YT2804", help="beginning of the names in MOTORS, =name for one only; between ; if a name has a comma")
p.add_argument("--boards", default="fine,F103,ESC1")
p.add_argument("--kinds", default="0,1,2,3,4", help="0 Halls, 1 encoder, 2 magnetic SPI, 3 magnetic I2C, 4 no sensor, 5 AMT103 at 48 lines, 6 optical encoder of 600 lines")
p.add_argument("--periods", default="2")
p.add_argument("--starts", type=int, default=4)
p.add_argument("--amps", type=float, default=0, help="current limit instead of the one of the motor")
p.add_argument("--set", default="", help="simulator settings changed, e.g. cog=0,td=0")
p.add_argument("--six", action="store_true", help="6PWM driver and three current sensors, as the B-G431B-ESC1")
p.add_argument("--random", help="first,last: random stepper motors instead of the list, and the errors of all of them together")
p.add_argument("--hybrid", action="store_true", help="stepper motors on a three phase driver instead of two H-bridges")
p.add_argument("--show", action="store_true")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
KIND = {0: ("Halls", {}), 1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 2: ("SPI", dict(mag_ecc=.0175)), 3: ("I2C", dict(mag_ecc=.0175, i2c_chip=1)), 4: ("no sensor", {}),
        # AMT103: 48 to 2048 lines set by switches (kind 1 is its finest), 7500 rpm at most with 2048. LPD3806, 600 lines: 2000 rpm at most, 20 kHz; its own inertia and friction at most
        5: ("AMT103 48", dict(pin_enc_a=2, pin_enc_b=3, ppr=48)), 6: ("600 P/R", dict(pin_enc_a=2, pin_enc_b=3, ppr=600))}
ADDED = {6: dict(J=3.5e-6, tc=.002)}  # [kg.m2], [N.m]
WHY = ("measured", "not ready", "overcurrent", "no current", "bad fit", "not followed", "halves differ", "too slow", "sense wrong", "rotor turns", "sensor differs")
WHEEL = {k: base.BOARD[k] for k in ("pp", "vbus", "R", "Ld", "Lq", "kv", "J", "tc", "B", "cog", "ncog")}
# GM5208-12: data sheet 15.2 ohm between two wires, 12N14P, 456 to 504 rpm at 20 V, 195 g, 63 mm. YT2804: the DFRobot 2804 has the same size and sensor: 5.1 ohm and
# 2.8 mH between two wires, KV 220, 12N14P, 1 A at most. NOT in any data sheet, estimated: inductance of the GM5208, inertias, frictions, cogging
GM5208 = dict(pp=7, vbus=20, R=7.6, Ld=3.5e-3, Lq=4e-3, kv=24, J=9e-5, tc=.008, B=2e-5, cog=.004, ncog=84)
YT2804 = dict(pp=7, vbus=12, R=2.5, Ld=1.2e-3, Lq=1.4e-3, kv=220, J=5e-6, tc=.001, B=1e-6, cog=.0007, ncog=84)
MOTORS = {  # settings, current limit [A]
    "wheel": (WHEEL, 5), "5065": (dict(pp=7, vbus=12, R=.031, Ld=11e-6, Lq=16.5e-6, kv=294, J=8.2e-5, tc=.0162, B=2e-5, cog=.014, ncog=14), 20),
    # 6354 of 260 rpm/V (data sheet of the SK8: 0.027 ohm, probably between two wires, 14 poles, 630 g, 1.9 A without load); estimated: inductance, inertia, share of the frictions
    "6354": (dict(pp=7, vbus=12, R=.0135, Ld=9e-6, Lq=12e-6, kv=260, J=2.4e-4, tc=.03, B=8e-5, cog=.02, ncog=84), 20),
    "6354, R x2": (dict(pp=7, vbus=12, R=.027, Ld=14e-6, Lq=20e-6, kv=190, J=2.4e-4, tc=.03, B=8e-5, cog=.02, ncog=84), 20),
    "GM5208": (GM5208, 1), "GM5208, L x2": (dict(GM5208, Ld=7e-3, Lq=8e-3), 1), "GM5208, L /2": (dict(GM5208, Ld=1.75e-3, Lq=2e-3), 1), "GM5208, 12 V": (dict(GM5208, vbus=12), 1),
    "GM5208, 15.2 ohm": (dict(GM5208, R=15.2, Ld=7e-3, Lq=8e-3), .7), "GM5208, friction x2": (dict(GM5208, tc=.016, cog=.008), 1), "GM5208, camera": (dict(GM5208, J=5e-4), 1),
    "YT2804": (YT2804, 1), "YT2804, L /2": (dict(YT2804, Ld=.6e-3, Lq=.7e-3), 1), "YT2804, J x2": (dict(YT2804, J=1e-5), 1), "YT2804, friction x2": (dict(YT2804, tc=.002, cog=.0014), 1),
    "YT2804, 2 A": (YT2804, 2), "YT2804, J x10": (dict(YT2804, J=5e-5), 1)}
nema = base.nema
MOTORS.update({
    "NEMA17": (nema(), 1.7), "NEMA17, 12 V": (nema(vbus=12), 1.7), "NEMA17, L x1.5": (nema(Ld=4.2e-3, Lq=4.2e-3), 1.7), "NEMA17, detent 0": (nema(det=0), 1.7),
    "NEMA17, friction x3": (nema(tc=.012), 1.7), "NEMA17, load": (nema(J=5e-5, tc=.01, B=1e-4), 1.7), "NEMA17, axis": (nema(J=1.5e-4, tc=.03, B=5e-4), 1.7),
    "NEMA17, 1 A": (nema(), 1), "NEMA17, dead time x2": (nema(td=1e-6), 1.7)})


def random_stepper(n):  # hybrid stepper motors of 1.8 or 0.9 degree, small to large, alone or with a load
    r = random.Random(5000 + n)
    lg = lambda x, y: x * (y / x) ** r.random()  # noqa: E731
    R = lg(.4, 6)
    amps = math.sqrt(lg(1.5, 5) / R)                                   # rated: 1.5 to 5 W for each coil
    L, pp = R * lg(.9e-3, 2.5e-3), r.choice((50, 50, 50, 100))
    kt = pp * L * amps / lg(.4, 1.8)
    hold = math.sqrt(2) * kt * amps
    vbus = max(12, min(48, round(R * amps * lg(3, 12))))
    return dict(stepper=1, pp=pp, vbus=vbus, R=R, Ld=L, Lq=L, kt=kt, kv=60 / (2 * math.pi * math.sqrt(2) * kt), det=hold * lg(.01, .06), J=hold / lg(3e4, 1e5) * lg(1, 30),
                tc=hold * lg(.005, .05), B=hold * lg(1e-6, 2e-4), td=lg(.2e-6, 1e-6), cog=0, ncog=0, cs_gain=1.1 / amps, cs_noise=.004 * amps), amps


if a.random:
    first, last = map(int, a.random.split(","))
    MOTORS.update({"random %d" % n: random_stepper(n) for n in range(first, last)})
    a.motors = "random"
# current sensors: V/A, reference of the ADC, noise [A]. fine: 0.01 ohm x 50, usual on small boards. The steps are 1.6, 12 and 29 mA
BOARDS = {"fine": dict(cs_gain=.5, cs_vref=3.3, cs_mid=1.65, cs_noise=.004), "F103": dict(cs_gain=.1, cs_vref=5, cs_mid=2.5, cs_noise=.063),
          "ESC1": dict(cs_gain=.02743, cs_vref=3.3, cs_mid=1.65, cs_noise=.04)}
NAMES, GOAL = ("R", "Lq", "Ld", "KV", "J", "friction"), (2, 5, 5, 2, 5, 10)
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))


def wiring(name):  # MOTOR_KIND of one_object.ino
    return (2 if a.hybrid else 1) if MOTORS[name][0].get("stepper") else 0


def run(job):
    name, board, k, periods, start = job
    m, amps = MOTORS[name]
    amps = a.amps or amps
    c = dict(base.BOARD, **m)
    for q, v in ADDED.get(k, {}).items():
        c[q] += v
    c.update({q: v for q, v in BOARDS[board].items() if q not in m}, rds=.008, cbus=470e-6, isink=0, rsup=.1, th0=.3 + 1.7 * start, seed=start + 1, loop_us=62.5 * periods, tsim=60, pin_en_a=20, pin_en_b=21, pin_en_c=22, mon_ls_err=0)
    if m.get("stepper"):
        c.update(L=c["Ld"], pin_en2=21)
        for q in ("pin_en_a", "pin_en_b", "pin_en_c"):
            c.pop(q)
        c.update(dict(pin_en=8) if a.hybrid else dict(pin_en=20))
        if a.hybrid:
            c.pop("pin_en2")
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            c.pop(q)
    c.update(KIND[k][1])
    c.update({q.split("=")[0]: float(q.split("=")[1]) for q in a.set.split(",") if q})
    if a.six:
        for q in ("pin_en", "pin_en_a", "pin_en_b", "pin_en_c"):
            c.pop(q, None)
        c.update(pin_ah=9, pin_al=5, pin_bh=6, pin_bl=7, pin_ch=10, pin_cl=11, pin_cs_a=14, pin_cs_b=15, pin_cs_c=16)
    env = dict(PP=int(m["pp"]), SUPPLY=m["vbus"], LIMIT=amps, MVA=1000 * c["cs_gain"], SKIP=1, PPR=int(c.get("ppr", 0)) or 2048, DRAW=37 * start, ALIGN=min(.45 * m["vbus"], (c["R"] + c["rds"]) * amps * .6 + c["vbus"] * .018))
    d = tempfile.mkdtemp(dir=tmp)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in c.items())
    subprocess.run(["%s/m%d_k%d_%d" % (tmp, wiring(name), 1 if k > 4 else k, periods), d + "/c.cfg", d], stdout=subprocess.DEVNULL, stderr=open(d + "/err", "w"), env=dict(os.environ, **{q: str(v) for q, v in env.items()}))
    x, peak, bus = [-1.] * 30, 0, 0
    fast = 0
    with open(d + "/serial.log") as f:
        for ln in f:
            if ln.startswith("result"):
                x = list(map(float, ln.split()[1:]))
    with open(d + "/trace.csv") as f:
        head = next(f).strip().split(",")
        at = [head.index(q) for q in ("ia", "ib", "ic")]
        for ln in f:
            q = ln.split(",")
            fast = max(fast, abs(float(q[1])))
            peak = max(peak, *(abs(float(q[i])) for i in at))
    if os.path.exists(d + "/power.csv"):
        with open(d + "/power.csv") as f:
            next(f)
            bus = max((float(q.split(",")[1]) for q in f), default=0) / c["vbus"]
    if os.environ.get("KEEP"):
        subprocess.run(["mv", d, "%s/%s_%d_%d" % (os.environ["KEEP"], name.replace(" ", "").replace(",", "_"), k, start)])
    subprocess.run(["rm", "-rf", d])
    true = (c["R"] + (0 if m.get("stepper") else c["rds"]), c["Lq"] * 1e3, c["Ld"] * 1e3, c["kv"], c["J"])
    w = .2 * c["kv"] * c["vbus"] * math.pi / 30
    gaps = [100 * (x[v + 1] / true[v] - 1) for v in range(5)] + [100 * ((x[6] + x[7] * w) / (c["tc"] + c["B"] * w) - 1)]
    return x, gaps, peak / amps, bus, fast * 30 / math.pi


names = [n for n in MOTORS if any(n == q[1:] if q[0] == "=" else n.startswith(q) for q in a.motors.split(";" if ";" in a.motors else ","))]
kinds, steps = [list(map(int, q.split(","))) for q in (a.kinds, a.periods)]
for w in sorted(set(map(wiring, names))):
    for k in sorted({1 if k > 4 else k for k in kinds}):
        for n in steps:
            err = build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/m%d_k%d_%d" % (tmp, w, k, n), defines=dict(MOTOR_KIND=w, SENSOR_KIND=k, PERIODS=n, FAULTS=1, **(dict(SIX=1) if a.six else {})))
            if err:
                sys.exit(err[:3000])
# the 5065 needs more current than the fine sensor reads, the ESC1 is made for it
groups = [(n, b, k, q) for n in names for b in a.boards.split(",") for q in steps for k in kinds if not (b == "fine" and (n[:4] in ("5065", "6354", "whee")))]
with ThreadPoolExecutor(os.cpu_count()) as ex:
    out = list(ex.map(run, [g + (s,) for g in groups for s in range(a.starts)]))
good = total = 0
for i, (n, b, k, q) in enumerate(groups):
    part = out[i * a.starts:(i + 1) * a.starts]
    ok, codes = [o for o in part if o[0][0] == 0], {}
    for o in part:
        if o[0][0]:
            why = WHY[int(o[0][0])] if o[0][0] > 0 else "no end"
            codes[why] = codes.get(why, 0) + 1
    worst = [max((o[1][v] for o in ok), key=abs, default=0) for v in range(6)]
    over = [NAMES[v] for v in range(6) if abs(worst[v]) > GOAL[v]] if ok else []
    total += 1
    good += len(ok) == len(part) and not over
    if os.environ.get("RAW"):
        for o in part:
            print("RAW", n, *("%.4g" % v for v in o[0]))
    print("%-20s %-5s %-9s %5.1f us: %d of %d  %s | %.1f s, peak x%.2f, bus x%.2f, %.0f rpm %s %s" % (n, b, KIND[k][0], 62.5 * q, len(ok), len(part), " ".join("%s %+.1f" % x for x in zip(NAMES, worst)) if ok else "-",
          max(o[0][11] for o in part), max(o[2] for o in part), max(o[3] for o in part), max(o[4] for o in part), codes or "", "OVER: " + " ".join(over) if over else ""), flush=True)
    if ok and len(ok) > 2:
        spread = [sorted(abs(o[1][v]) for o in ok)[len(ok) // 2] for v in range(6)]
        print("      median " + " ".join("%s %.1f" % q for q in zip(NAMES, spread)))
    if a.show:
        for s, o in enumerate(part):
            print("      start %d %-13s tries %d  %s dead %.3f knee %.3f" % (s, WHY[int(o[0][0])], o[0][12], " ".join("%+.1f" % g for g in o[1]), o[0][8], o[0][9]))
if a.random:
    for k in kinds:
        ok = [o for g, o in zip([g for g in groups for s in range(a.starts)], out) if g[2] == k and o[0][0] == 0]
        if not ok:
            continue
        gap = [sorted(abs(o[1][v]) for o in ok) for v in range(6)]
        print("ALL %-9s %d of %d measured; median, 9 of 10, worst: %s" % (KIND[k][0], len(ok), len(names) * a.starts * len(steps), ", ".join("%s %.1f %.1f %.1f" % (NAMES[v], gap[v][len(ok) // 2], gap[v][int(.9 * len(ok))], gap[v][-1]) for v in range(6))))
shutil.rmtree(tmp)
print("%d groups of %d within the goal for every start" % (good, total))
sys.exit(good < total)
