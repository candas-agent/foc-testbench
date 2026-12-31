#!/usr/bin/env python3
"""Automatic check of MotorCharacteriser (Candas1/simplefoc-work#139) on the simulated board, simulation only. One part per run, exit code 1 if something got worse:
  motors   the motors on the shelf, each kind of sensor, 3PWM: all measured, within the goal of own_motors.py
  six      the same with a 6PWM driver and three current sensors
  faults   every fault of one_object_faults.py: the answer written in check_faults.txt (--write makes it again), and the highest real current
  stepper  a NEMA17 on two H-bridges and on a three phase driver: healthy within the goal, and its faults (check_faults_stepper.txt)
  random   motors never adjusted for: number measured, errors
  copies   library/, library/deadtime/ and the drivers repository (commit pinned in platformio.ini) hold the same code
python3 test_native/motorid/library/check.py <part> --lib ../Arduino-FOC [--sim ../arduino-foc-sim] [--drivers ../Arduino-FOC-drivers]"""
import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("part", choices=("motors", "six", "faults", "stepper", "random", "copies"))
p.add_argument("--lib")
p.add_argument("--sim", default=os.path.join(HERE, "../../../ext/arduino-foc-sim"))
p.add_argument("--drivers")
p.add_argument("--write", action="store_true", help="faults: accept the answers of today")
a = p.parse_args()
bad = []


def tool(name, *options):
    r = subprocess.run([sys.executable, os.path.join(HERE, name), "--lib", a.lib, "--sim", a.sim, *options], capture_output=True, text=True)
    print(r.stdout, r.stderr[-2000:], flush=True)
    return r


def compare(outputs, file, limit, allowed):
    """The answer to each fault against the file, and the highest real current [A]"""
    now, most = {}, 0
    for where, text in outputs.items():
        for ln in text.splitlines():
            m = re.match(r"(.{56}) (.{9}) (.*?) 1 +peak .* ([\d.]+) A after", ln)
            if m:
                wrong = re.findall(r"(\w+) [+-]\d+ %", ln.split("WRONG")[1]) if "WRONG" in ln else []
                answer = re.sub(r" [\d.]+(?=,|$)", "", m[3])  # without the ratios of the doubts
                now["%s%s | %s" % (where, m[1].strip(), m[2].strip())] = answer + ("; wrong: " + " ".join(wrong) if wrong else "")
                if "program late" not in ln:  # nothing can react then
                    most = max(most, float(m[4]))
    path = os.path.join(HERE, file)
    if a.write:
        with open(path, "w") as f:
            f.writelines("%s | %s\n" % x for x in now.items())
    with open(path) as f:
        told = dict(ln.rstrip("\n").rsplit(" | ", 1) for ln in f)
    for k in sorted(set(told) | set(now)):
        if told.get(k) != now.get(k):
            bad.append("%s: %s, expected %s" % (k, now.get(k), told.get(k)))
    print("highest real current after a fault: %.1f A for a limit of %g A" % (most, limit))
    if most > allowed:
        bad.append("real current of %.1f A after a fault (%g allowed)" % (most, allowed))


if a.part in ("motors", "six"):
    # the current sensors of the ESC1 are too coarse for the GM5208 at 1 A: this pair is not a goal
    for boards, motors in (("ESC1", "=wheel;=5065;=6354;=YT2804"), ("fine", "=GM5208;=YT2804")):
        r = tool("own_motors.py", "--boards", boards, "--motors", motors, "--starts", "1", "--kinds", "1,4" if a.part == "six" else "0,1,2,3,4,6", *(["--six"] if a.part == "six" else []))
        if r.returncode or "within the goal" not in r.stdout:
            bad.append("a motor refused or outside the goal, " + boards)
elif a.part == "faults":
    r = tool("one_object_faults.py", "--starts", "1", "--kinds", "0,1,4")
    compare({"": r.stdout}, "check_faults.txt", 5, 15)
elif a.part == "stepper":
    runs = {w: (["--hybrid"] if w == "hybrid" else []) for w in ("bridges", "hybrid")}
    for w, option in runs.items():
        r = tool("own_motors.py", "--boards", "fine", "--motors", "=NEMA17;=NEMA17, 12 V", "--starts", "1", "--kinds", "1,2,4", *option)
        if r.returncode or "within the goal" not in r.stdout:
            bad.append("the stepper motor refused or outside the goal, " + w)
    compare({w + ", ": tool("one_object_faults.py", "--starts", "1", "--kinds", "1,4", "--stepper", w).stdout for w in runs}, "check_faults_stepper.txt", 1.7, 5.1)
elif a.part == "random":
    r = tool("one_object_random.py", "--motors", "700,800", "--kinds", "1,4", "--periods", "2")
    LIMITS = dict(R=.8, Lq=5, Ld=3, KV=2.5, J=4)  # [%], 9 motors of 10
    blocks = r.stdout.split(" measured, codes")
    if len(blocks) != 3:
        bad.append("no result")
    for n in re.findall(r"(\d+) of 100 measured", r.stdout):
        if int(n) < 92:
            bad.append("%s of 100 measured, 92 needed" % n)
    for name, v in re.findall(r"^  (\w+) +error median [\d.]+, 90 % ([\d.]+)", r.stdout, re.M):
        if float(v) > LIMITS.get(name, 1e9):
            bad.append("%s: %s %% for 9 motors of 10, %s allowed" % (name, v, LIMITS[name]))
    for v in re.findall(r"without load: error median [\d.]+, 90 % ([\d.]+)", r.stdout):
        if float(v) > 12:
            bad.append("friction: %s %% for 9 motors of 10, 12 allowed" % v)
else:
    EXTRA = re.compile(r"saved_compensation|deadtime_comp|motor\.inertia = |saved_filter_q")
    for e in ("cpp", "h"):
        name = "MotorCharacteriser." + e
        with open(os.path.join(HERE, name)) as f:
            here = f.read().splitlines()
        with open(os.path.join(HERE, "deadtime", name)) as f:
            other = f.read().splitlines()
        if [x for x in here if not EXTRA.search(x)] != [x for x in other if not EXTRA.search(x)]:
            bad.append("library/deadtime/%s is not the same code" % name)
        if a.drivers:
            with open(os.path.join(a.drivers, "src/utilities/motorcharacteriser", name)) as f:
                if f.read().splitlines() != here:
                    bad.append("%s of the drivers repository is not the same" % name)
for x in bad:
    print("::error::" + x if os.environ.get("GITHUB_ACTIONS") else "WORSE: " + x)
print("OK" if not bad else "%d problems" % len(bad))
sys.exit(bool(bad))
