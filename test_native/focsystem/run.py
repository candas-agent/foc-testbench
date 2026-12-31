#!/usr/bin/env python3
"""Start-up mistakes of a SimpleFOC program, with the plain library and with FocSystem on top (Candas1/simplefoc-work#147).
Simulation only. Prints one block per mistake: what the motor really does, what the program printed.
  python3 test_native/focsystem/run.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim] [--out DIR] [--only trap,trap] [--boards] [--setups a,b]
--boards: also on the simulated STM32F103 and STM32G431 with the low-side current sense (the library's own STM32 code; slower), and on the
simulated B-G431B-ESC1 with the object of this board (src/focsystem/Esc1Board.h).
Exit code 1: a right program does not run the same, to the bit, with and without the object, or an expected answer changed."""
import argparse
import csv
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "../../src/focsystem")
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(HERE, "../../../arduino-foc-sim"))
p.add_argument("--out", default="/tmp/focsystem")
p.add_argument("--only", default="")
p.add_argument("--boards", action="store_true")
p.add_argument("--setups", default="", help="only these: gimbal,hub,stepper,hybrid,f103,g431,esc1")
a = p.parse_args()
sys.path.insert(0, os.path.join(a.sim, "suite"))
import build  # noqa: E402

with open(os.path.join(HERE, "focsystem.ino")) as f:
    TRAPS = re.findall(r"\w+", re.sub(r"//.*", "", re.search(r"enum Trap \{(.*?)\};", f.read(), re.S)[1]))

GIMBAL = dict(pp=11, R=5.0, L=2e-3, kv=100, J=1e-4, tc=0.002, B=1e-5, vbus=12, align_v=3, voltage_limit=6, current_limit=2,
              vel_p=0.05, vel_i=0.5, cur_p=3, cur_i=300, speed=30, cs_gain=0.5, pin_en_a=8, pin_en_b=7, pin_en_c=12, pin_cs_a=14, pin_cs_b=16)
HUB = dict(GIMBAL, pp=15, R=0.155, L=0.4e-3, kv=17.17, J=5.8e-3, tc=0.17, B=3e-3, vbus=26, align_v=0.8, voltage_limit=4, current_limit=3,
           vel_p=0.4, vel_i=2, cur_p=0.4, cur_i=100, speed=10, cs_gain=0.1, pin_hall_a=2, pin_hall_b=3, pin_hall_c=4)
STEPPER = dict(GIMBAL, stepper=1, pp=50, R=1.4, L=3e-3, kt=0.209, det=0.02, J=8.2e-6, tc=0.003, vbus=12, align_v=2, vel_p=0.02, vel_i=0.5, speed=5)
STEPPER = {k: v for k, v in STEPPER.items() if not k.startswith("pin_en")}
BOARD = dict(cs_mid=1.65, cs_vref=3.3, cs_gain=0.33)
# name: arch, build settings, model and wiring
SETUPS = {
    "gimbal": ("64", {"KIND": 0, "PP": 11}, GIMBAL),
    "hub": ("64", {"KIND": 0, "PP": 15, "HALLS": 1}, HUB),
    "stepper": ("64", {"KIND": 1, "PP": 50}, dict(STEPPER, pin_en=8)),
    "hybrid": ("64", {"KIND": 2, "PP": 50}, dict(STEPPER, pin_en_a=8, pin_en_b=7, pin_en_c=12)),
}
if a.boards:
    for b in ("f103", "g431"):
        SETUPS[b] = (b, {"KIND": 0, "PP": 11, "LOW_SIDE": 1, "SIM_BOARD": 1}, dict(GIMBAL, **BOARD))
    # hub motor at 24 V and 25 rad/s: more than a limit of 12 V allows. The op-amps of the board read with the other sign (sketches/phased)
    SETUPS["esc1"] = ("esc1", {"KIND": 0, "PP": 15, "HALLS": 1, "SIM_BOARD": 1, "BOARD_ESC1": 1},
                      dict(HUB, vbus=24, voltage_limit=23, speed=25, align_v=1.2, cs_vref=3.3, cs_gain=-0.003 * 64 / 7, cs_mid=16 * 3.3 / 22 / (1 / 1.5 + 1 / 22 + 1 / 2.2)))
WHERE = {t: ["gimbal"] for t in TRAPS}  # the setups that play each mistake
WHERE["none"] = list(SETUPS)
WHERE["align_voltage_high"] = WHERE["supply_after_init"] = WHERE["current_gain_wrong"] = ["hub"]
WHERE["hybrid_driver_link_last"] = ["hybrid"]
WHERE["cs_driver_link_missing"] = ["gimbal", "stepper"]
if a.boards:
    for t in ("driver_init_missing", "cs_before_driver", "motor_before_driver", "cs_driver_link_missing", "cs_init_missing", "sensor_init_missing"):
        WHERE[t] = WHERE[t] + ["f103", "g431"]
    for t in ("driver_init_missing", "cs_before_driver", "motor_before_driver", "cs_driver_link_missing", "cs_init_missing", "cs_motor_link_missing", "wrong_pole_pairs",
              "supply_wrong", "supply_after_init", "current_gain_wrong"):
        WHERE[t] = WHERE[t] + ["esc1"]
WHERE["supply_absent"] = ["esc1"] if a.boards else []
# what the object answers: "runs" (the mistake cannot be written, or is harmless), "refused" (nothing was powered, or nothing after the
# failed alignment), "corrected" / "stopped" while running, "missed" (the motor does the same as without the object)
EXPECT = dict(dict.fromkeys(TRAPS, "runs"), **dict.fromkeys(
    ["cs_motor_link_missing", "one_current_pin", "sensor_init_missing", "sensor_link_missing", "init_foc_missing", "enable_after_failure", "resistance_missing"], "refused"),
    mode_changed_running="stopped", limit_changed_running="corrected", negative_limit_running="corrected", zero_limit_running="stopped",
    **dict.fromkeys(["supply_after_init", "wrong_pole_pairs", "magnets_for_pole_pairs", "align_voltage_high", "supply_wrong", "current_gain_wrong", "pid_limit_replaced"], "missed"))
EXPECT["supply_absent"] = "refused"
# with the object of the board: exactly the same as a right program, to the bit, for every mistake but this one
EXPECT_ESC1 = dict(dict.fromkeys(TRAPS, "right"), none="runs", wrong_pole_pairs="missed", supply_absent="refused")
NOISE = re.compile(r"^$|^\[sim|Monitor enabled|^MOT: ?(Init|Enable driver|Align|sensor dir|PP check: OK|Zero elec|Success|Ready|BLDCDriver linked)"
                   r"|^CS: (Switch|Inv)|FOC: alignment current|^Skip dir|^STM32-DRV|^TIM\d.*score|^STM32-CS: (Using|ADC|timer)", re.I)


def make(name):
    arch, defines, _ = SETUPS[name]
    objs, failed = OBJS[arch]
    exe = os.path.join(a.out, "bin", name)
    defs = dict(defines)
    ino = os.path.join(a.out, "bin", name + ".ino")
    os.makedirs(os.path.dirname(ino), exist_ok=True)
    with open(ino, "w") as f:  # the object is in another folder
        f.write('#include "%s"\n#line 1 "focsystem.ino"\n' % os.path.abspath(os.path.join(SRC, "FocSystem.h")))
        text = open(os.path.join(HERE, "focsystem.ino")).read().replace('#include "FocSystem.h"\n', "\n")
        f.write(text.replace('"Esc1Board.h"', '"%s"' % os.path.abspath(os.path.join(SRC, "Esc1Board.h"))))
    err = build.build_example(a.lib, ino, objs, exe, arch, defines=defs)
    if err:
        sys.exit("%s: %s" % (name, (str(next(iter(failed.values()), {}).get("line", "")) + "\n" + err)[:1500]))
    return exe


def play(job):
    setup, trap, obj, quiet = job
    d = os.path.join(a.out, "runs", "%s-%s-%d%d" % (setup, trap, obj, quiet))
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    cfg = dict(SETUPS[setup][2], trap=TRAPS.index(trap), object=obj, quiet=quiet, tsim=3, setup_max=20, model_div=12, th0=20)
    if trap == "supply_absent":  # the board on its USB cable, the program made for the main supply
        cfg.update(vbus_said=cfg["vbus"], vbus=4)
    with open(os.path.join(d, "scenario.cfg"), "w") as f:
        f.writelines("%s=%r\n" % (k, float(v)) for k, v in sorted(cfg.items()))
    try:
        code = subprocess.run([os.path.join(a.out, "bin", setup), os.path.join(d, "scenario.cfg"), d], capture_output=True, timeout=300).returncode
    except subprocess.TimeoutExpired:
        code = "timeout"
    r = {"setup": setup, "trap": trap, "object": obj, "quiet": quiet, "code": code, "target": 25 if trap == "supply_after_init" else cfg["speed"]}
    with open(os.path.join(d, "serial.log"), errors="replace") as f:
        r["said"] = [ln for ln in f.read().splitlines() if not NOISE.search(ln)]
    if code == 0:
        with open(os.path.join(d, "info.txt")) as f:
            info = dict(ln.strip().split("=", 1) for ln in f if "=" in ln)
        t1 = float(next(v for k, v in info.items() if "setup" in k))
        with open(os.path.join(d, "trace.csv")) as f:
            rows = [{k: float(v) for k, v in x.items()} for x in csv.DictReader(f)]
        amps = lambda x: max(abs(x["ia"]), abs(x["ib"]), abs(x["ic"]))  # noqa: E731
        end = [x for x in rows if x["t"] > rows[-1]["t"] - 0.5]
        r["speed"] = sum(x["w"] for x in end) / len(end)
        r["amps_end"] = max(map(amps, end))
        r["amps_start"] = max(amps(x) for x in rows if x["t"] <= t1)
        r["amps_run"] = max(amps(x) for x in rows if x["t"] >= t1)
    return r


jobs = [(s, t, o, q) for t in TRAPS for s in WHERE[t] for o, q in ((0, 0), (0, 1), (1, 0)) if (not a.only or t in a.only.split(",") + ["none"]) and (not a.setups or s in a.setups.split(","))]
OBJS = {arch: build.build_library(a.lib, os.path.join(a.out, "build"), os.cpu_count(), arch=arch) for arch in {SETUPS[j[0]][0] for j in jobs}}
with ThreadPoolExecutor(os.cpu_count()) as ex:
    list(ex.map(make, sorted({j[0] for j in jobs})))
    results = list(ex.map(play, jobs))
with open(os.path.join(a.out, "results.json"), "w") as f:
    json.dump(results, f, indent=1)

bad = 0
for r in results:
    if r["quiet"] and r["trap"] == "none":
        continue
    how = "object" if r["object"] else "quiet " if r["quiet"] else "plain "
    what = "%.1f rad/s for %g; A: start-up %.1f, then %.1f, end %.1f" % (r["speed"], r["target"], r["amps_start"], r["amps_run"], r["amps_end"]) if r["code"] == 0 \
        else "CRASH or stop, code %s" % r["code"]
    print("%-24s %-8s %s  %s\n%s" % (r["trap"], r["setup"], how, what, "".join("%37s | %s\n" % ("", s) for s in r["said"][:8])), end="")
trace = lambda s, t, k: open(os.path.join(a.out, "runs", "%s-%s-%s" % (s, t, k), "trace.csv")).read()  # noqa: E731
plain = {(r["setup"], r["trap"]): r for r in results if not r["object"] and not r["quiet"]}
for r in results:
    if r["object"]:
        want, near = (EXPECT_ESC1 if r["setup"] == "esc1" else EXPECT)[r["trap"]], abs(r.get("speed", 0) - r["target"]) < 0.02 * r["target"]
        ok = r["code"] == 0 and {
            "runs": lambda: near, "right": lambda: trace(r["setup"], r["trap"], "10") == trace(r["setup"], "none", "10"), "refused": lambda: r["amps_run"] < 0.01, "stopped": lambda: r["amps_end"] < 0.01 and abs(r["speed"]) < 0.1,
            "corrected": lambda: abs(r["speed"] - plain[r["setup"], r["trap"]]["speed"]) > 1,
            "missed": lambda: abs(r["speed"] - plain[r["setup"], r["trap"]]["speed"]) < 0.1}[want]()
        if not ok:
            print("CHANGED: %s on %s should be: %s" % (r["trap"], r["setup"], want))
            bad += 1
for s in sorted({j[0] for j in jobs}):  # right program: every recorded value identical
    t = [trace(s, "none", k) for k in ("00", "10")]
    print("right program, %-8s with and without the object: %s (%d lines)" % (s, "identical" if t[0] == t[1] else "DIFFERENT", t[0].count("\n")))
    bad += t[0] != t[1]
sys.exit(1 if bad else 0)
