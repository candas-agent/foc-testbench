#!/usr/bin/env python3
"""Reference of the armbits envs: builds src/armbits/armbits.h as the simulator builds its suites for an STM32 (32-bit ARM
Linux), without and with fused multiply-add, and prints or compares the CRC of each function. No board.

  python tools/armbits_host.py --sim ../Arduino-FOC-sim --lib ../Arduino-FOC                 # writes the references
  python tools/armbits_host.py --sim ... --lib ... --board serial.txt --fused yes|no          # compares a board's lines

Needs arm-linux-gnueabihf-g++, and qemu-arm when this computer is not an ARM one. The simulator gives Arduino.h and the
compiler options (suite/build.py); the library must be the commit pinned by the env."""
import argparse
import os
import platform
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "src", "armbits")
LIBRARY = ["common/foc_utils.cpp", "common/pid.cpp", "common/lowpass_filter.cpp", "common/time_utils.cpp", "BLDCMotor.cpp",
           "common/base_classes/FOCMotor.cpp", "common/base_classes/CurrentSense.cpp", "common/base_classes/Sensor.cpp",
           "communication/SimpleFOCDebug.cpp"]


def parse(text):
    return {m[1]: (m[2], int(m[3])) for m in re.finditer(r"ARMBITS (\w+) ([0-9a-f]{8}) (\d+)", text)}


def host(sim, lib, fused):
    sys.path.insert(0, os.path.join(sim, "suite"))
    import build
    with tempfile.TemporaryDirectory() as d:
        flags = build.includes(lib) + ["-I" + SRC] + (["-ffp-contract=fast"] if fused else [])
        objects = []
        for source in [os.path.join(lib, "src", s) for s in LIBRARY] + [os.path.join(SRC, "host.cpp")]:
            objects.append(os.path.join(d, "%d.o" % len(objects)))
            error = build.compile_file(source, objects[-1], flags, "stm32")
            if error:
                sys.exit(str(error))
        program = os.path.join(d, "armbits")
        subprocess.run([build.STM32_CXX, "-static", "-no-pie", "-Wl,--gc-sections", "-o", program] + objects, check=True)
        run = [program] if platform.machine() in ("aarch64", "armv7l", "armv8l") else ["qemu-arm", program]
        return parse(subprocess.run(run, check=True, capture_output=True, text=True).stdout)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--sim", required=True)
    p.add_argument("--lib", required=True)
    p.add_argument("--board", help="text printed by the board")
    p.add_argument("--fused", choices=["yes", "no"], default="yes", help="how the board's firmware was built")
    a = p.parse_args()
    if not a.board:
        plain, fused = host(a.sim, a.lib, False), host(a.sim, a.lib, True)
        for name in plain:
            print("%-20s %s  fused %s  %d results" % (name, plain[name][0], fused[name][0], plain[name][1]))
        return 0
    want = host(a.sim, a.lib, a.fused == "yes")
    with open(a.board, encoding="utf-8", errors="replace") as f:
        got = parse(f.read())
    bad = [n for n in want if got.get(n) != want[n]]
    for name in want:
        print("%-20s %s" % (name, "same" if name not in bad else "DIFFERENT: board %s, here %s" % (got.get(name), want[name])))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
