#!/usr/bin/env python3
"""
Flash several firmwares one after the other on the F103 board, run the same test tool on each, and compare the lines
that must be identical (registers, levels). Each run is saved to <out>/<env>.log; the console shows the summary only.
  python tools/ab_run.py --elf .pio/cloud/<run>/idle60_ref_f103/firmware.elf .pio/cloud/<run>/idle60_br_f103/firmware.elf \
      --cmd "tools/idle_states.py --elf {elf}" --compare "CR2|CCER|MOE [01] "
The first ELF is the reference. {elf} in --cmd is replaced by each ELF path. Exit code 1 if the compared lines differ.
ONLY flash with the owner's go (foc-testbench CLAUDE.md, safety rules); the tool given in --cmd keeps its own limits.
"""
import argparse
import difflib
import os
import re
import shlex
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VENV = os.path.join(ROOT, ".venv", "Scripts")
PYOCD = os.path.join(VENV, "pyocd.exe")
PYTHON = os.path.join(VENV, "python.exe")
NOISE = re.compile(r"^\d{7} [A-Z] |WARNING")   # pyOCD log lines


def env_name(elf):
    return os.path.basename(os.path.dirname(os.path.abspath(elf)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", nargs="+", required=True, help="firmwares, the first one is the reference")
    p.add_argument("--cmd", required=True, help="test tool and its arguments, {elf} = firmware path")
    p.add_argument("--compare", required=True, help="regex of the lines that must be identical")
    p.add_argument("--target", default="stm32f103rc")
    p.add_argument("--out", default=os.path.join(os.environ.get("TEMP", "."), "ab_run"))
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    pattern = re.compile(a.compare)

    results = {}
    for elf in a.elf:
        env = env_name(elf)
        log = os.path.join(a.out, env + ".log")
        f = subprocess.run([PYOCD, "flash", "-t", a.target, elf], capture_output=True, text=True, timeout=180)
        if f.returncode != 0:
            sys.exit(f"{env}: flash failed\n{f.stderr[-800:]}")
        time.sleep(1)   # let the firmware start
        cmd = [PYTHON] + shlex.split(a.cmd.replace("{elf}", elf), posix=False)
        r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, timeout=600)
        lines = [l for l in (r.stdout + r.stderr).splitlines() if not NOISE.search(l)]
        with open(log, "w", encoding="utf-8") as fh:
            fh.write("\n".join(lines) + "\n")
        results[env] = [l.strip() for l in lines if pattern.search(l)]
        print(f"{env}: flashed, test exit {r.returncode}, {len(results[env])} compared lines -> {log}")
        if r.returncode != 0:
            sys.exit(f"{env}: test tool failed, see {log}")

    ref, ref_lines = next(iter(results.items()))
    same = True
    for env, lines in list(results.items())[1:]:
        diff = list(difflib.unified_diff(ref_lines, lines, ref, env, lineterm="", n=0))
        if diff:
            same = False
            print("\n".join(diff))
        else:
            print(f"{env}: identical to {ref}")
    sys.exit(0 if same else 1)


if __name__ == "__main__":
    main()
