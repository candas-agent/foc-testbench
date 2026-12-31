#!/usr/bin/env python3
"""
HallMotorCharacteriser (experimental class of the Arduino-FOC fork, branch claude/project-thread-5y0bt2,
Candas1/simplefoc-work#139) on the simulated board of Arduino-FOC-sim: the real library, driver, low-side current sense and hall
sensor. One line per case: values found and gap to the simulated motor.

  python3 test_native/motorid/library/run.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim] [--filter board]
"""
import argparse
import csv
import math
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
WIRES = dict(pin_en=8, pin_hall_a=2, pin_hall_b=3, pin_hall_c=4, pin_cs_a=14, pin_cs_b=16, cs_gain=.1, pwm=16000, loop_us=62.5, tsim=13,
             setup_max=30, mon_ls_err=0)
HUB = dict(WIRES, pp=15, R=.155, L=.4e-3, kv=17.17, J=5.8e-3, tc=.17, B=3e-3, vbus=26)
# F103 6427 board and its wheel, as test_native/motorid/bench.cpp (this simulator has no slow edges near 0 A: coss = 0)
BOARD = dict(HUB, R=.19, Ld=.358e-3, Lq=.43e-3, rds=.008, J=.0057, tc=.177, B=.00289, cog=.004, ncog=1, hea=.5, heb=-.4, hec=-.4, hjit=1,
             td=.625e-6, tsw=.2e-6, cs_noise=.063)
GIMBAL = dict(WIRES, pp=11, R=5.0, L=2e-3, kv=100, J=1e-4, tc=.002, B=1e-5, vbus=12)


# 17HS4401, stepper motor (data sheet: 1.7 A, 1.5 ohm, 2.8 mH at 1 kHz, 0.40 N.m with both coils at 1.7 A, 54 g.cm2, detent torque 0.022 N.m at most); friction estimated.
# kv: definition of SimpleFOC for a stepper motor. Alone (bare shaft), then with a load
def nema(kt=.166, **more):
    return dict(dict(stepper=1, pp=50, vbus=24, R=1.5, Ld=2.8e-3, Lq=2.8e-3, kt=kt, kv=60 / (2 * math.pi * math.sqrt(2) * kt), det=.022, J=5.4e-6, tc=.004, B=1e-5, td=.5e-6, cog=0, ncog=0), **more)


LOOP, SMALL = dict(STEP_IN_LOOP=1), dict(POLE_PAIRS=11, SUPPLY=12, CURRENT="0.3f")  # one step per loop(), locked to the PWM; else run()
CASES = [("hub, perfect board", LOOP, HUB), ("board", LOOP, BOARD)] + \
    [("board, no cogging, start %d" % a, LOOP, dict(BOARD, cog=0, th0=a)) for a in (3, 8, 14, 19)] + [
    ("board, 3 sensors", dict(LOOP, THREE_SENSORS=1), dict(BOARD, pin_cs_b=15, pin_cs_c=16)),
    ("board, halls A B swapped", LOOP, dict(BOARD, hall_swap0=1)),
    ("board, motor A B swapped", LOOP, dict(BOARD, wire_a=1, wire_b=0)),
    ("board, motor wires turned", LOOP, dict(BOARD, wire_a=1, wire_b=2, wire_c=0)),
    ("board, 45 us calculation", LOOP, dict(BOARD, calc_us=45)),
    ("board, noise x2", LOOP, dict(BOARD, cs_noise=.126)),
    ("board, sensor A +5 %", LOOP, dict(BOARD, cs_gain_err=.05)),
    ("board, R x2 L x0.6", LOOP, dict(BOARD, R=.38, Ld=.215e-3, Lq=.258e-3)),
    ("board, 2 A", dict(LOOP, CURRENT=2), BOARD)] + \
    [("board, run() 1 step / %d PWM" % n, dict(PERIODS=n), dict(BOARD, tsim=.05)) for n in (1, 2, 4, 8)] + [
    ("board, run(), real ADC times", {}, dict(BOARD, tsim=.05, ls_tsamp=.14e-6, ls_tconv=1.31e-6, ls_settle=.3e-6)),
    ("gimbal", dict(LOOP, **SMALL), GIMBAL), ("gimbal, light", dict(LOOP, **SMALL), dict(GIMBAL, J=2e-5)),
    ("gimbal, loaded", dict(LOOP, **SMALL), dict(GIMBAL, J=5e-4, tc=.005, B=1e-3)),
    ("wheel held (refused)", LOOP, dict(BOARD, ts=50, tc=50)), ("driver off (refused)", LOOP, dict(BOARD, pin_en=99)),
    ("current A not wired (refused)", LOOP, dict(BOARD, pin_cs_a=99)),
    ("current B not wired (refused)", LOOP, dict(BOARD, pin_cs_b=99)), ("sensor A inverted (refused)", LOOP, dict(BOARD, cs_inv_a=1)),
    ("sensors A B swapped (refused)", LOOP, dict(BOARD, pin_cs_a=16, pin_cs_b=14))]
STATUS = {3: "overcurrent", 4: "current not reached", 5: "no response", 6: "halls wrong or wheel held", 7: "wheel did not turn enough", 8: "current sensors wrong"}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--lib", required=True)
    p.add_argument("--sim", default=os.path.join(HERE, "../../../ext/arduino-foc-sim"))
    p.add_argument("--filter", default="")
    a = p.parse_args()
    sys.path.insert(0, os.path.join(a.sim, "suite"))
    import build
    tmp = tempfile.mkdtemp()
    objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
    if failed:
        sys.exit(str(failed))
    cases = [c for c in CASES if a.filter in c[0]]
    exe = {}
    for _, defines, _ in cases:
        key = "_".join("%s%s" % x for x in sorted(defines.items())) or "run"
        if key not in exe:
            exe[key] = os.path.join(tmp, key)
            err = build.build_example(os.path.abspath(a.lib), os.path.join(HERE, "hall_characteriser.ino"), objs, exe[key], defines=defines)
            if err:
                sys.exit(err)

    def peak(d):
        with open(d + "/trace.csv") as f:
            return max((abs(float(q[i])) for q in csv.DictReader(f) if q["en"] == "1" for i in ("ia", "ib", "ic")), default=0)

    def run(case):
        name, defines, c = case
        d = tempfile.mkdtemp(dir=tmp)
        with open(d + "/c.cfg", "w") as f:
            f.writelines("%s=%r\n" % x for x in c.items())
        subprocess.run([exe["_".join("%s%s" % x for x in sorted(defines.items())) or "run"], d + "/c.cfg", d], capture_output=True)
        with open(d + "/serial.log") as f:
            line = next((ln.split() for ln in f if ln.startswith("status")), None)
        if not line:
            return "%-32s no result" % name
        if line[1] != "2":
            return "%-32s refused: %s, peak %.2f A" % (name, STATUS.get(int(line[1]), line[1]), peak(d))
        r, l, kv = (float(line[line.index(k) + 1]) for k in ("R", "L_mH", "KV"))
        dead = [float(x) for x in line[line.index("dead_us") + 1:][:4]]
        halls = [float(x) for x in line[line.index("halls") + 1:][:3]]
        gap = lambda x, t: 100 * (x / t - 1)
        return ("%-32s R %.4f (%+5.1f %%)  L %.3f mH (%+5.1f %%)  KV %6.2f (%+5.1f %%)  dead time %.2f us (A %.2f B %.2f C %.2f)  "
                "Halls %+.1f %+.1f %+.1f deg  peak %.2f A" %
                (name, r, gap(r, c["R"] + c.get("rds", .005)), l, gap(l, 1e3 * c.get("Lq", c.get("L"))), kv, gap(kv, c["kv"]), *dead, *halls, peak(d)))

    with ThreadPoolExecutor(os.cpu_count()) as ex:
        for text in ex.map(run, cases):
            print(text, flush=True)


if __name__ == "__main__":
    main()
