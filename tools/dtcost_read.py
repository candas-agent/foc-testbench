#!/usr/bin/env python3
"""
Reads the dtcost_* firmware (src/dtcost), already flashed: time of setPhaseVoltage() with the dead-time compensation off and on.
No peripheral is used: the motor cannot move.

  python tools/dtcost_read.py --elf .pio/cloud/<run>/dtcost_ramp_f103/firmware.elf [--probe UID]
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

CASES = ("sine PWM, off", "sine PWM, on", "SVPWM, off", "SVPWM, on")
FMT = "<16I4f"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    a = p.parse_args()
    addr, size = elf_symbols(a.elf, ["dt_cost"])["dt_cost"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        s.target.reset()  # pyocd stops the cycle counter when it disconnects: run again while connected
        for _ in range(20):
            time.sleep(0.5)
            v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
            if v[0] == 0x31DC0D70 and v[1] == 5:
                break
        else:
            sys.exit(f"not done, magic {v[0]:#x} state {v[1]}")
    mhz, cyc = v[2] / 1e6, v[4:16]
    if min(cyc) == 0 or max(cyc) > 1000000:
        sys.exit("cycle counter stopped during the run: values not valid")
    print(f"{mhz:.0f} MHz, {v[3]} calls per case")
    for i, name in enumerate(CASES):
        m, lo, hi = cyc[3 * i:3 * i + 3]
        print(f"  {name:14s} {m:5d} / {lo:5d} / {hi:5d} cycles (mean/min/max) {m / mhz:6.2f} us, sum {v[16 + i]:.3f} V")
    for i in (0, 2):
        print(f"  compensation, {CASES[i].split(',')[0]}: {(cyc[3 * i + 3] - cyc[3 * i]) / mhz:.2f} us")


if __name__ == "__main__":
    main()
