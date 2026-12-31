#!/usr/bin/env python3
"""MotorCharacteriser (trial, Candas1/simplefoc-work#139) with a fault of the board, the wiring or the motor, on the simulated F103 board and its wheel:
what it answers, the highest real current, and the values that are wrong although the measurement says it is right.
  python3 test_native/motorid/library/one_object_faults.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim] [--kinds 0,1,4] [--filter dead]"""
import argparse
import csv
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run as base  # noqa: E402
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(base.HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--starts", type=int, default=4)
p.add_argument("--kinds", default="0,1,4")
p.add_argument("--periods", type=int, default=2)
p.add_argument("--filter", default="")
p.add_argument("--stepper", choices=("bridges", "hybrid"), help="a NEMA17 stepper motor instead of the wheel, on two H-bridges or on a three phase driver")
a = p.parse_args()
sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
import build  # noqa: E402
KIND = {0: ("Halls", {}), 1: ("encoder", dict(pin_enc_a=2, pin_enc_b=3, ppr=2048)), 4: ("no sensor", {})}
WHY = "ok,not ready,overcurrent,no current,bad fit,not followed,halves differ,too slow,sense wrong,rotor turns,sensor differs".split(",")
HELD, TURN = 1.7, float(os.environ.get('TURN', 4.2))      # seconds after the start: in the voltage levels; while turning
B, KNOWN = base.BOARD, dict(GIVEN_R=.198, GIVEN_KV=17.17)      # R and KV given by the program: the measurement can then doubt the supply voltage and the current sensors
PP, LIMIT, SPEED, MOTOR_ENV = 15, 5, 7, dict(PP=15)
if a.stepper:
    B = dict(base.BOARD, **base.nema(), cs_gain=.5, cs_vref=3.3, cs_mid=1.65, cs_noise=.004, L=2.8e-3)
    PP, LIMIT, SPEED, KNOWN = 50, 1.7, 20, dict(GIVEN_R=1.5, GIVEN_KV=B["kv"])
    MOTOR_ENV = dict(PP=PP, SUPPLY=24, LIMIT=LIMIT, MVA=500, ALIGN=2, SPIN_FLUX=.0033)
    TURN = float(os.environ.get("TURN", 4.3))
# name, environment of the sketch, settings of the model, lines at a time
CASES = [("healthy", {}, {}, []), ("healthy, no check by initFOC", dict(SKIP=1), {}, []), ("current sensors inverted, no check by initFOC", dict(SKIP=1, GAIN_A=-1, GAIN_B=-1), {}, [])]
for when, t in (("from power up", -1), ("from power up, no check by initFOC", -1), ("while held", HELD), ("while turning", TURN)):
    s = dict(FROM=t, **(dict(SKIP=1) if "no check" in when else {}))
    CASES += [("current sensor A dead, " + when, dict(s, DEAD=1), {}, []), ("current sensor B dead, " + when, dict(s, DEAD=2), {}, []), ("both current sensors dead, " + when, dict(s, DEAD=3), {}, []),
              ("phase A open, " + when, dict(s, OPEN=1), {}, []), ("phase B open, " + when, dict(s, OPEN=2), {}, []), ("phase C open, " + when, dict(s, OPEN=3), {}, [])]
CASES += [("sensor A reads 20 % low", dict(GAIN_A=.8), {}, []), ("sensor A reads 5 % low", dict(GAIN_A=.95), {}, []), ("both sensors read 20 % low", dict(GAIN_A=.8, GAIN_B=.8), {}, []),
          ("sensor A shifts by 0.3 A while turning", dict(OFFSET_A=.3, FROM=TURN), {}, []), ("bad contact, B +0.1 ohm", dict(CONTACT_B=.1), {}, []),
          ("supply 22 V, told 26", {}, dict(vbus=22), []), ("supply 36 V, told 26", {}, dict(vbus=36), []), ("supply falls to 18 V while turning", {}, {}, [(TURN, "!vbus=18")]),
          ("14 pole pairs told, 15 real", dict(PP=14), {}, []), ("rotor already turning, 2 rad/s", dict(SPIN=2), {}, []), ("rotor already turning, 10 rad/s", dict(SPIN=10), {}, []), ("rotor already turning, 20 rad/s", dict(SPIN=20), {}, []), ("heavy rotor already turning, 5 rad/s", dict(SPIN=5), dict(J=.0171), []), ("heavy rotor already turning, 10 rad/s", dict(SPIN=10), dict(J=.0171), []), ("16 pole pairs told, 15 real", dict(PP=16), {}, []), ("7 pole pairs told, 15 real", dict(PP=7), {}, []), ("motor wires A and B swapped", {}, dict(wire_a=1, wire_b=0), []), ("wheel held", {}, dict(tc=50, ts=50), []),
          ("wheel stopped while turning", {}, {}, [(TURN, "!load=30")]), ("extra load 0.3 N.m while turning", {}, {}, [(TURN, "!load=0.3")]),
          ("angle sensor frozen from power up", dict(FREEZE=1), {}, []), ("angle sensor frozen while turning", dict(FREEZE=1, FROM=TURN), {}, []), ("angle sensor frozen while held", dict(FREEZE=1, FROM=HELD), {}, []),
          ("Hall A cut", {}, {}, [(0, "!hall_open=a")]), ("Hall A cut while turning", {}, {}, [(TURN, "!hall_open=a")]), ("Halls A and B swapped", {}, dict(hall_swap0=1), []), ("encoder mounted the other way", {}, dict(sensor_rev=1), []),
          ("program late once by 5 ms while turning", {}, {}, [(TURN, "!loop_pause=0.005")])]
CASES += [("R and KV given, healthy", KNOWN, {}, []), ("R and KV given, 8 % off", dict(GIVEN_R=.18, GIVEN_KV=18.5), {}, []), ("KV given, supply 22 V, told 26", dict(GIVEN_KV=17.17), dict(vbus=22), []),
          ("R and KV given, supply 22 V, told 26", KNOWN, dict(vbus=22), []), ("R and KV given, supply 36 V, told 26", KNOWN, dict(vbus=36), []),
          ("R and KV given, both sensors read 20 % low", dict(KNOWN, GAIN_A=.8, GAIN_B=.8), {}, []), ("R and KV given, both sensors read 30 % high", dict(KNOWN, GAIN_A=1.3, GAIN_B=1.3), {}, []),
          ("R and KV given, 7 pole pairs told, 15 real", dict(KNOWN, PP=7), {}, [])]
if a.stepper:
    CASES = [c for c in CASES if "dead" in c[0] or c[0].startswith(("healthy", "current sensors", "phase A open", "phase B open", "sensor A", "both sensors", "angle", "encoder")) or c[0] in ("R and KV given, healthy", "wheel held")]
    if a.stepper == "hybrid":  # the simulator opens a coil, not a leg
        CASES = [(n, {q: v for q, v in e.items() if q != "OPEN"}, m, [(max(0, e["FROM"]), "!coil_open=" + "ab"[e["OPEN"] - 1])] if "OPEN" in e else ln) for n, e, m, ln in CASES]
    CASES += [("supply 20 V, told 24", {}, dict(vbus=20), []), ("supply 30 V, told 24", {}, dict(vbus=30), []), ("supply falls to 18 V while turning", {}, {}, [(TURN, "!vbus=18")]),
              ("49 pole pairs told, 50 real", dict(PP=49), {}, []), ("100 pole pairs told, 50 real", dict(PP=100), {}, []), ("25 pole pairs told, 50 real", dict(PP=25), {}, []),
              ("rotor already turning, 2 rad/s", dict(SPIN=2), {}, []), ("rotor already turning, 10 rad/s", dict(SPIN=10), {}, []), ("heavy rotor already turning, 10 rad/s", dict(SPIN=10), dict(J=3e-4), []),
              ("rotor stopped while turning", {}, {}, [(TURN, "!load=3")]), ("extra load 0.01 N.m while turning", {}, {}, [(TURN, "!load=0.01")]),
              ("program late once by 5 ms while turning", {}, {}, [(TURN, "!loop_pause=0.005")]), ("coil B +0.3 ohm", dict(CONTACT_B=.3), {}, []),
              ("R and KV given, supply 20 V, told 24", KNOWN, dict(vbus=20), []), ("R and KV given, both sensors read 30 % high", dict(KNOWN, GAIN_A=1.3, GAIN_B=1.3), {}, []),
              ("R and KV given, 25 pole pairs told, 50 real", dict(KNOWN, PP=25), {}, [])]
CASES = [(n, e, dict(tc=5) if a.stepper and n == "wheel held" else m, ln) for n, e, m, ln in CASES if a.filter in n]
tmp = tempfile.mkdtemp()
objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
if failed:
    sys.exit(str(failed))
TRUE = (B["R"] + (0 if a.stepper else B["rds"]), B["Lq"] * 1e3, B["Ld"] * 1e3, B["kv"], B["J"], B["tc"] + SPEED * B["B"])
NAMES, MOST = ("R", "Lq", "Ld", "KV", "J", "friction"), (.03, .08, .08, .01, .04, .1)      # wrong: over this and outside the margin


def run(job):
    k, (name, env, model, lines), start = job
    d = tempfile.mkdtemp(dir=tmp)
    cfg = dict(B, loop_us=62.5 * a.periods, tsim=60, th0=1 + 2.3 * start, seed=5 + start, rec_dt=2e-4, pin_en_a=20, pin_en_b=21, pin_en_c=22, **KIND[k][1])
    cfg.update(model)
    if a.stepper:
        for q in ("pin_en_a", "pin_en_b", "pin_en_c"):
            cfg.pop(q)
        cfg.update(dict(pin_en=20, pin_en2=21) if a.stepper == "bridges" else dict(pin_en=8))
    if k:
        for q in ("pin_hall_a", "pin_hall_b", "pin_hall_c"):
            cfg.pop(q)
    with open(d + "/c.cfg", "w") as f:
        f.writelines("%s=%r\n" % x for x in cfg.items())
        f.writelines("@%s %s\n" % x for x in lines)
    r = subprocess.run(["%s/k%d" % (tmp, k), d + "/c.cfg", d], capture_output=True, text=True, env=dict(os.environ, **{q: str(v) for q, v in dict(MOTOR_ENV, **env).items()}))
    with open(d + "/serial.log") as f:
        text = f.read().splitlines()
    x = next((list(map(float, ln.split()[1:])) for ln in text if ln.startswith("result")), None)
    if any(t >= x[11] for t, _ in lines) or float(env.get("FROM", -1)) >= x[11] if x and x[0] == 0 else False:
        return "FAULT TOO LATE", [0, 0], 0, None
    doubt = "".join(", CHECK " + ("supply" if "supply" in ln else "current") + ln.split("=")[1].rstrip() for ln in text if "CHAR: CHECK" in ln)
    peak, spun = [0, 0], []
    over, before = 0, None                # charge that heats: time over 1.3 times the limit
    end = x[14] if x else 0
    with open(d + "/trace.csv") as f:
        for q in csv.DictReader(f):
            i, t = max(abs(float(q[c])) for c in ("ia", "ib", "ic")), float(q["t"])
            m = t > end
            if end - .425 < t < end - .025:  # mean speed just before the driver is switched off
                spun.append(float(q["w"]))
            peak[m] = max(peak[m], i)
            over += (t - before) if before is not None and m and i > 1.3 * LIMIT else 0
            before = t
    subprocess.run(["rm", "-rf", d])
    if not x:
        return "none " + r.stderr[-80:], peak, over, None
    spun = sum(spun) / max(1, len(spun))
    if "SPIN" in env and abs(spun) < env["SPIN"] / 2:
        return "NEVER TURNED (%.1f rad/s)" % spun, peak, over, None
    wrong = {}
    if x[0] == 0:
        got = (*x[1:6], x[6] + SPEED * x[7])
        true = [*TRUE[:4], cfg["J"], TRUE[5]]
        for n, v, tr, mg, most in zip(NAMES, got, true, (*x[15:20], x[20] + SPEED * x[21]), MOST):
            if abs(v - tr) > max(mg if n != "friction" else 0, most * tr):
                wrong[n] = 100 * (v / tr - 1)
    return WHY[int(x[0])] + doubt, peak, over, wrong


kinds = list(map(int, a.kinds.split(",")))
for k in kinds:
    e = build.build_example(os.path.abspath(a.lib), os.path.join(base.HERE, "one_object.ino"), objs, "%s/k%d" % (tmp, k), defines=dict(MOTOR_KIND={None: 0, "bridges": 1, "hybrid": 2}[a.stepper], SENSOR_KIND=k, PERIODS=a.periods, FAULTS=1))
    if e:
        sys.exit(e[:3000])
jobs = [(k, c, s) for c in CASES for k in kinds for s in range(a.starts) if not ((k == 0 and a.stepper) or ("Hall" in c[0] and k) or ("encoder" in c[0] and k != 1) or ("angle sensor" in c[0] and k == 4))]
with ThreadPoolExecutor(os.cpu_count()) as ex:
    out = list(ex.map(run, jobs))
for c in CASES:
    for k in kinds:
        part = [o for j, o in zip(jobs, out) if j[0] == k and j[1] is c]
        if not part:
            continue
        said = {}
        for o in part:
            said[o[0]] = said.get(o[0], 0) + 1
        bad = {n: max((o[3][n] for o in part if o[3] and n in o[3]), key=abs) for n in NAMES if any(o[3] and n in o[3] for o in part)}
        print("%-56s %-9s %-34s peak %5.1f A in initFOC, %5.1f A after, over %.1f A for %4.0f ms%s" % (c[0], KIND[k][0], ", ".join("%s %d" % x for x in said.items()), max(o[1][0] for o in part), max(o[1][1] for o in part), 1.3 * LIMIT,
              1e3 * max(o[2] for o in part), "   WRONG%s: " % ("" if any("CHECK" in q for q in said) else " WITHOUT A WORD") + " ".join("%s %+.0f %%" % x for x in bad.items()) if bad else ""), flush=True)
