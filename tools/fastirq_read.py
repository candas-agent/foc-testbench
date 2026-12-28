#!/usr/bin/env python3
"""
Flashes and reads the fastirq_* firmwares (src/fastirq): loopFOC() run by the interrupt of the current readings. The outputs of the
driver stay off: the motor cannot turn, USB supply is enough. The board must be in a state where flashing is allowed (CLAUDE.md).

  python tools/fastirq_read.py --elf .pio/cloud/<run>/fastirq_int_f103/firmware.elf [--probe UID] [--target stm32g431cbux]
"""
import argparse
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
CASES = 8
LOG = 24
FMT = f"<{7 + 12 * CASES + 7 + 3 * LOG}I"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--target", default="stm32f103rc")
    p.add_argument("--no-flash", action="store_true", help="already flashed (OpenOCD): reset and read")
    a = p.parse_args()
    if not a.no_flash:
        subprocess.run([PYOCD, "flash", "-t", a.target, a.elf] + (["-u", a.probe] if a.probe else []), check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["fq"])["fq"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        s.target.reset()  # pyocd switches the cycle counter off when it disconnects: run again while connected
        for _ in range(60):
            time.sleep(1)
            v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
            if v[0] == 0xFA571240 and v[1] in (5, 9):
                break
        else:
            sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    if v[1] == 9:
        sys.exit("init failed")
    mhz, pwm = v[2] / 1e6, v[3]
    print(f"{mhz:.0f} MHz, PWM {pwm} Hz (period {1e6 / pwm:.1f} us), integers in {v[4]} cases of {CASES}, outputs seen on: {v[6]} (must be 0)")
    print("every smooth | loopFOC per s | mean us  longest us | calls longer than a period, periods without a call | time left % | move() us, loop() per s | started counting down, counter")
    for k in range(CASES):
        every, smooth, calls, mean, longest, over, free, moves, move, down, first, last = v[7 + 12 * k:19 + 12 * k]
        print(f"{every:5d} {'yes' if smooth else 'no':>6s} | {calls:13d} | {mean / mhz:7.2f} {longest / mhz:10.2f} | {over:8d} {pwm - every * calls:8d} | {free / 10:11.1f} | {move / mhz:9.1f} {2 * moves:8d} | {down:6d} of {calls}, {first} to {last}")

    m = v[7 + 12 * CASES:14 + 12 * CASES]
    names = ("velocity", "velocity, fixed sampling time", "angle, fixed sampling time", "velocity, fixed, display each time")
    print("move() alone, no interrupt: " + "; ".join(f"{n} {c / mhz:.1f} us" for n, c in zip(names, m) if c))
    if m[4]:
        print(f"move() asked 1000 times per s: {m[5]} worked, {m[4]} loopFOC, {m[6]} turns of loop()")
    print("update event blocked once, between interrupts 7 and 8: time since the previous one [us], direction, counter")
    e = [v[14 + 12 * CASES + 3 * i:17 + 12 * CASES + 3 * i] for i in range(LOG)]
    print("  " + "  ".join(f"{((e[i][0] - e[i - 1][0]) & 0xFFFFFFFF) / mhz:.1f}{'v' if e[i][1] else '^'}{e[i][2]}" for i in range(1, LOG)))


if __name__ == "__main__":
    main()
