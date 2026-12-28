#!/usr/bin/env python3
"""
Reads the pwmcost_* firmware (src/pwmcost), already flashed: cycles from the phase voltages to the compare registers, library
against lighter ways, and the compare values that differ from the library. No pin is connected to the timer.

  python tools/pwmcost.py --elf .pio/cloud/<run>/pwmcost_f103/firmware.elf [--probe UID]
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

WAYS = ("dev|one division|+ register pointers|+ period kept|+ phase state on change|+ volts to ticks in one product|"
        "+ limits in integers|with centring: dev|with centring: float|with centring: integers|bench driver, factor every call|bench driver, factor once|with centring: bench driver|sine PWM, centring by bench driver").split("|")
W = len(WAYS)
FMT = f"<5I{3 * W}I{W}II{W}I5I"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    a = p.parse_args()
    addr, size = elf_symbols(a.elf, ["pc"])["pc"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        s.target.reset()  # pyocd stops the cycle counter when it disconnects: run again while connected
        for _ in range(20):
            time.sleep(0.5)
            head = s.target.read_memory_block32(addr, 2)
            if head[0] == 0x5E2F1342 and head[1] == 5:
                break
        else:
            sys.exit(f"not done, magic {head[0]:#x} state {head[1]}")
        v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
    mhz, n, cyc = v[2] / 1e6, v[4], v[5:5 + 3 * W]
    differ, most, gap = v[5 + 3 * W:5 + 4 * W], v[5 + 4 * W], v[6 + 4 * W:6 + 5 * W]
    checks, check_differ, check_gap, check_outputs, unsafe = v[6 + 5 * W:]
    if min(cyc) == 0 or max(cyc) > 1000000:
        sys.exit("cycle counter stopped during the run: values not valid")
    print(f"{mhz:.0f} MHz, largest compare value {most} of 2000, unsafe {unsafe}")
    for i, name in enumerate(WAYS):
        m, lo, hi = cyc[3 * i:3 * i + 3]
        print(f"  {name:34s} {m:5d} / {lo:5d} / {hi:5d} cycles (mean/min/max) {m / mhz:6.2f} us, {differ[i]} of {3 * n} differ from dev, max {gap[i]} ticks")
    print(f"  bench driver, {checks} random supplies, limits, voltages and phase states: {check_differ} of {3 * checks} compare values "
          f"differ from dev, max {check_gap} ticks; output enables differ {check_outputs} times")


if __name__ == "__main__":
    main()
