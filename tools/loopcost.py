#!/usr/bin/env python3
"""
Flashes and reads the loopcost_* firmwares (src/loopcost) one after the other: cycles of loopFOC / move with several versions
of SimpleFOC, and the compare values of each version against the first one. No peripheral is used: the motor cannot move.
The board must be in a state where flashing is allowed (motor disabled, CLAUDE.md). Several ST-Links: --probe <unique id>.

  python tools/loopcost.py --dir .pio/cloud/<run> dev s1 s2 [--probe UID] [--json out]     # <dir>/loopcost_<name>/firmware.elf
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
CASES = ("foc_current|foc_current, d and q different, D, ramp|foc_current, 3 currents|foc_current, sine PWM|dc_current|"
         "estimated_current|voltage|move velocity|move angle").split("|")
N, T = len(CASES), 1024
FMT = f"<4I{3 * N}I{2 * T * 3}H"


def read(elf, probe):
    subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", elf] + (["-u", probe] if probe else []), check=True, capture_output=True)
    addr, size = elf_symbols(elf, ["lc"])["lc"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=probe, connect_mode="attach", target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects (DEMCR = 0), also after a flash: run again while connected
        s.target.reset()
        for _ in range(60):
            time.sleep(0.5)
            head = s.target.read_memory_block32(addr, 4)
            if head[0] == 0x5E2F1341 and head[1] == 5:
                break
        else:
            sys.exit(f"{elf}: not done, magic {head[0]:#x} state {head[1]}")
        v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
    assert v[3] == N, v[3]
    cyc = [v[4 + 3 * i:7 + 3 * i] for i in range(N)]
    if any(m[0] == 0 or m[0] > 1000000 for m in cyc):
        sys.exit("cycle counter stopped during the run: values not valid")
    return {"mhz": v[2] / 1e6, "cycles": cyc, "trace": v[4 + 3 * N:]}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("names", nargs="+")
    p.add_argument("--dir", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--json")
    a = p.parse_args()
    res = {}
    for n in a.names:
        res[n] = r = read(os.path.join(a.dir, f"loopcost_{n}", "firmware.elf"), a.probe)
        ref = res[a.names[0]]
        print(f"{n}: {r['mhz']:.0f} MHz")
        for c, m, m0 in zip(CASES, r["cycles"], ref["cycles"]):
            print(f"  {c:42s} {m[0]:6d} / {m[1]:6d} / {m[2]:6d} cycles (mean/min/max) {m[0] / r['mhz']:7.2f} us {100 * (m[0] / m0[0] - 1):+6.1f} %")
        for k, what in enumerate(("same d and q settings", "different")):
            d = [abs(x - y) for x, y in zip(r["trace"][k * 3 * T:(k + 1) * 3 * T], ref["trace"][k * 3 * T:(k + 1) * 3 * T])]
            print(f"  compare values against {a.names[0]}, {what}: {sum(x > 0 for x in d)} of {len(d)} differ, max {max(d)} of 2000")
        print(f"  compare values used: {min(r['trace'])} to {max(r['trace'])}", flush=True)
    if a.json:
        with open(a.json, "w") as f:
            json.dump(res, f)


if __name__ == "__main__":
    main()
