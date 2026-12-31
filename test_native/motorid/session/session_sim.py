#!/usr/bin/env python3
"""The whole bench session of src/motorsession (Candas1/simplefoc-work#139) on the simulated B-G431B-ESC1 stage and wheel 6427 (profile
of test_native/benchfw, fitted on the board), faults included, or with --board phoque2 the Phoque2 and the 5065. One line per case: how it ended, the values, the highest current and bus voltage.
  python3 session_sim.py --lib <Arduino-FOC> --drivers <Arduino-FOC-drivers> --sim <Arduino-FOC-sim with pin_vbus> [--filter text] [--show]"""
import argparse
import csv
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
WHEEL = dict(pp=15, R=.155, L=.4e-3, Ld=.357e-3, Lq=.515e-3, ed=.162, eq=.317, fe=2170, feq=880, kv=17.17, J=.0057, tc=.177, B=.00289,
             cog=.004, ncog=1, hea=.5, heb=-.4, hec=-.4, hjit=1)
# 3 shunts, 0.8 us of dead time by the 6PWM timer, node capacitance; bus capacitor: estimate, not measured
ESC1 = dict(pin_ah=9, pin_al=5, pin_bh=6, pin_bl=7, pin_ch=10, pin_cl=11, pin_cs_a=14, pin_cs_b=15, pin_cs_c=16, pin_vbus=17, cs_gain=.02743,
            cs_vref=3.3, cs_mid=1.65, cs_noise=.04, cs_gain_err=.016, vbus=12, tsw=-.12e-6, coss=1.5e-8, rds=.011, cbus=100e-6, rsup=.1, isink=0,
            pwm=25000, loop_us=20, calc_us=25, setup_max=30, model_div=48)
HALLS = dict(pin_hall_a=2, pin_hall_b=3, pin_hall_c=4)
BASE = dict(ESC1, **WHEEL, th0=1, tsim=88)
F = lambda *lines: dict(faults=lines)
CASES = {
    "no halls": {}, "no halls, start 3.3": dict(th0=3.3), "no halls, start 5.6": dict(th0=5.6),
    "halls": HALLS, "halls, start 3.3": dict(HALLS, th0=3.3), "halls, start 5.6": dict(HALLS, th0=5.6),
    # faults: the session must stop by itself, motor off
    "stop: PC silent while turning": dict(HALLS, silent=8.5), "stop: X while turning": F((8.5, "X")), "stop: supply off while turning": F((8.5, "!battery_open=1")),
    "stop: supply 24 V": dict(vbus=24), "stop: supply 9 V": dict(vbus=9), "stop: wheel blocked": dict(ts=5, tc=5),
    "stop: current A dead": dict(cs_gain_err=-1), "stop: current B inverted": dict(cs_inv_b=1), "stop: A and B swapped": dict(pin_cs_a=15, pin_cs_b=14),
    "stop: other motor, 2 ohm": dict(R=2.0), "stop: PC silent, speed control": dict(HALLS, silent=62), "loop held up 20 ms": F((8.4, "!loop_pause=.02")),
    "Hall A open while turning": dict(HALLS, faults=((62, "!hall_open=a"),)), "Halls A and B swapped": dict(HALLS, hall_swap0=1),
    "bus 220 uF": dict(HALLS, cbus=220e-6), "bus 470 uF": dict(HALLS, cbus=470e-6), "bus 1000 uF": dict(HALLS, cbus=1e-3), "supply that absorbs": dict(HALLS, isink=1000),
}

# Phoque2 and the 5065: motor by LCR meter, back-EMF and coast, cogging, bus capacitor: docs/test-log.md, 2026-12-21 and after. Phase U not measured.
# The encoder is mounted the other way round (sensor_rev), its zero wrong by nearly 20 degrees as suspected on the board
B5065 = dict(pp=7, R=.031, L=14e-6, Ld=11e-6, Lq=16.5e-6, kv=294, J=8.2e-5, tc=.0162, B=2e-5, cog=.014, ncog=14)
PHOQUE2 = dict(pin_ah=9, pin_al=5, pin_bh=6, pin_bl=7, pin_ch=10, pin_cl=11, pin_cs_b=15, pin_cs_c=16, pin_vbus=17, cs_gain=.12, cs_vref=3.3, cs_mid=1.65,
               cs_noise=.05, vbus=12, tsw=-.03e-6, coss=2e-9, rds=.002, cbus=1.41e-3, rsup=.1, isink=0, pwm=25000, loop_us=20, calc_us=25, setup_max=30,
               model_div=48, sensor_rev=1, mag_offset=0, mag_ecc=.0175)
BASE_PHOQUE2 = dict(PHOQUE2, **B5065, th0=1, tsim=75)
E = lambda **env: dict(env=env)
CASES_PHOQUE2 = dict({"start %.1f" % x: dict(th0=x) for x in (0, .8, 1.6, 2.4, 3.2, 4)}, **{
    "no encoder": E(NO_ENCODER=1),
    "full speed: PC silent": dict(silent=12.8), "full speed: supply off": F((12.8, "!battery_open=1")), "full speed: gate driver fault": E(DRIVER_FAULT=15.8),
    "stop: PC silent while turning": dict(silent=8.5), "stop: X while turning": F((8.5, "X")), "stop: supply off while turning": F((8.5, "!battery_open=1")),
    "stop: supply 24 V": dict(vbus=24), "stop: supply 9 V": dict(vbus=9), "stop: motor blocked": dict(ts=5, tc=5),
    "stop: current V dead": dict(pin_cs_b=99), "stop: current V inverted": dict(cs_inv_b=1), "stop: V and W swapped": dict(pin_cs_b=16, pin_cs_c=15),
    "stop: other motor, wheel 6427": dict(WHEEL), "stop: gate driver fault": E(DRIVER_FAULT=13), "loop held up 20 ms": F((8.4, "!loop_pause=.02")),
    "encoder stops while turning": E(ENCODER_STOPS=45), "encoder stopped from the start": E(ENCODER_STOPS=1), "encoder direction wrong": E(DIRECTION=1),
    "bus 470 uF": dict(cbus=470e-6), "bus 220 uF": dict(cbus=220e-6), "supply that absorbs": dict(isink=1000), "noise x2": dict(cs_noise=.1),
    "friction x2": dict(tc=.0324), "cogging x2": dict(cog=.028)})
BOARDS = {"esc1": ("session.ino", BASE, CASES), "phoque2": ("phoque2.ino", BASE_PHOQUE2, CASES_PHOQUE2)}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("lib", "drivers", "sim"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--board", default="esc1", choices=BOARDS)
    p.add_argument("--filter", default="")
    p.add_argument("--set", default="", help="key=value,... added to every case")
    p.add_argument("--define", default="", help="NAME=value,... for the compiler")
    p.add_argument("--show", action="store_true", help="what the board writes")
    a = p.parse_args()
    sketch, base, cases = BOARDS[a.board]
    sys.path.insert(0, os.path.join(os.path.abspath(a.sim), "suite"))
    import build
    tmp = tempfile.mkdtemp()
    objs, failed = build.build_library(os.path.abspath(a.lib), tmp, 4)
    if failed:
        sys.exit(str(failed))
    exe = os.path.join(tmp, "session")
    err = build.build_example(os.path.abspath(a.lib), os.path.join(HERE, sketch), objs, exe, drivers=os.path.abspath(a.drivers),
                              driver_dirs=["utilities/motorcharacteriser"],
                              defines=dict(x.split("=") for x in a.define.split(",") if x))
    if err:
        sys.exit(err[:4000])
    more = {k: float(v) for k, v in (x.split("=") for x in a.set.split(",") if x)}

    def run(item):
        name, change = item
        d = tempfile.mkdtemp(dir=tmp)
        cfg = dict(base, **more)
        cfg.update({k: v for k, v in change.items() if k not in ("faults", "env")})
        lines = [(t / 5, ".") for t in range(int(cfg["tsim"] * 5))] + [(.1, "?"), (.3, "GO")]
        lines += list(change.get("faults", ())) + [(cfg["tsim"] - .5, "?")]
        if "silent" in cfg:
            lines = [x for x in lines if x[1] != "." or x[0] < cfg["silent"]]
        with open(d + "/c.cfg", "w") as f:
            f.writelines("%s=%r\n" % x for x in cfg.items())
            f.writelines("@%g %s\n" % x for x in sorted(lines, key=lambda x: x[0]))
        r = subprocess.run([exe, d + "/c.cfg", d], capture_output=True, text=True,
                           env=dict(os.environ, **{k: str(v) for k, v in change.get("env", {}).items()}))
        said = [ln.strip() for ln in open(d + "/serial.log") if ln.split(" ")[0].strip() in ("DONE", "STOP", "REASON", "FINISHED", "SESSION", "BEGIN", "READY")]
        amps = max((abs(float(q[i])) for q in csv.DictReader(open(d + "/trace.csv")) for i in ("ia", "ib", "ic")), default=0)
        fastest = max((abs(float(q["w"])) for q in csv.DictReader(open(d + "/trace.csv"))), default=0)
        power = list(csv.DictReader(open(d + "/power.csv"))) if os.path.exists(d + "/power.csv") else []
        bus = max((float(q["vbus"]) for q in power), default=0)
        still = [x for x in said if x.startswith("SESSION")][-1:]  # the motor must be off at the end
        if not still or "enabled=0" not in still[0]:
            said.append("STOP MOTOR STILL ON, or no answer")
        return name, said, amps, fastest, bus, r.stderr[-300:], d

    with ThreadPoolExecutor(os.cpu_count()) as ex:
        for name, said, amps, fastest, bus, err, d in ex.map(run, [c for c in cases.items() if a.filter in c[0]]):
            end = [x for x in said if x.startswith(("STOP", "FINISHED"))]
            print("== %s: %s; real peak %.1f A, bus %.1f V, %.0f rad/s %s" % (name, end[-1] if end else "NO END", amps, bus, fastest, err if not said else ""), flush=True)
            if a.show:
                print("\n".join("   " + x for x in said if not x.startswith("BEGIN")), d)


if __name__ == "__main__":
    main()
