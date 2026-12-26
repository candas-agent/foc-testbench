#!/usr/bin/env python3
"""
Flashes and reads env intfoc_cost_f103 (src/intfoc_cost): time of the integer FOC firmware (src/intfoc), calculation
only, from the ADC codes to the timer compare values. No peripheral is used: the motor cannot move. The board must be
in a state where flashing is allowed (motor disabled, CLAUDE.md). Several ST-Links: --probe <unique id>.

  python tools/intfoc_cost_read.py --elf .pio/cloud/<run>/intfoc_cost_f103/firmware.elf [--probe UID] [--no-flash]
      [--expect "<check sums printed by test_native/intfoc/cost_host>"] [--json out]
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
RUNS = ("fast step, current mode (hall angle, currents, 2 PI, PWM, over-current)",
        "same + slow step every 16 periods (speed, limits)",
        "same + slow step every period",
        "fast step with the filter on the d and q currents",
        "fast step, voltage mode",
        "fast step, speed mode, slow step every 16 periods",
        "slow step alone (speed filter, speed PI)")
N = len(RUNS)
FMT = f"<4I{4 * N}I"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--no-flash", action="store_true")
    p.add_argument("--expect", help="check sums of the PC build, space separated")
    p.add_argument("--json")
    a = p.parse_args()
    if not a.no_flash:
        cmd = [PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else [])
        subprocess.run(cmd, check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["ifoc_cost"])["ifoc_cost"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects (DEMCR = 0), also after a flash: run again while connected
        s.target.reset()
        time.sleep(1)
        for _ in range(60):
            v = list(struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size))))
            if v[0] == 0x1F0CC057 and v[1] == 5:
                break
            time.sleep(0.5)
        else:
            sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    assert v[3] == N, v[3]
    mhz = v[2] / 1e6
    mean, mx, sums, faults = (v[4 + k * N:4 + (k + 1) * N] for k in range(4))
    if any(m == 0 or m > 1000000 for m in mean):
        sys.exit("cycle counter stopped during the run: values not valid")
    print(f"{mhz:.0f} MHz, mean / max per call")
    for k, name in enumerate(RUNS):
        print(f"  {name:72s} {mean[k]:5d} / {mx[k]:5d} cycles  {mean[k] / mhz:6.2f} / {mx[k] / mhz:6.2f} us"
              + (f"  FAULT {faults[k]}" if faults[k] else ""))
    got = " ".join(f"0x{x:08x}" for x in sums)
    print("check sums of the compare values:", got)
    if a.expect:
        print("same as the PC build" if got.split() == a.expect.split() else f"DIFFERENT from the PC build: {a.expect}")
    if a.json:
        with open(a.json, "w") as f:
            json.dump({"mhz": mhz, "runs": {n: [mean[k], mx[k]] for k, n in enumerate(RUNS)}, "sums": got}, f)


if __name__ == "__main__":
    main()
