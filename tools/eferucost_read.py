#!/usr/bin/env python3
"""
Flashes and reads the envs eferucost_* (src/eferucost): cycles of the motor controller of the EFeru hoverboard firmware,
for one motor and for both, on moments of simulated runs (tools/eferu_traces.py). No peripheral is used: the motor cannot
move. The board must be in a state where flashing is allowed (motor disabled, CLAUDE.md). Several ST-Links: --probe <id>.

  python tools/eferucost_read.py --elf .pio/cloud/<run>/eferucost_f103/firmware.elf [--probe UID] [--no-flash] [--json out]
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
from eferu_traces import SCENARIOS  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
MAGIC, DONE, NS = 0xEFE20C01, 1000, len(SCENARIOS)
FMT = "<5I" + "9I" * NS


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--no-flash", action="store_true")
    p.add_argument("--json")
    a = p.parse_args()
    if not a.no_flash:
        cmd = [PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else [])
        subprocess.run(cmd, check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["ef"])["ef"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects (DEMCR = 0), also after a flash: run again while connected
        s.target.reset()
        time.sleep(1)
        for _ in range(60):
            v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
            if v[0] == MAGIC and v[1] == DONE:
                break
            time.sleep(0.5)
        else:
            sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    assert v[3] == NS, v[3]
    mhz = v[2] / 1e6
    print(f"{mhz:.0f} MHz, empty measurement {v[4]} cycles; mean / max in us (cycles)")
    print(f"  {'':60s} {'one motor':>22s} {'right alone':>22s} {'both, ADC to compare':>22s}  replay")
    rows, bad = {}, False
    for n, (name, text, *_ ) in enumerate(SCENARIOS):
        r = v[5 + 9 * n:14 + 9 * n]
        one, two, right, ok = r[0:2], r[2:4], r[4:6], r[8]
        if min(one[0], two[0], right[0]) == 0 or max(one[1], two[1], right[1]) > 1000000:
            sys.exit("cycle counter stopped during the run: values not valid")
        cell = lambda m: f"{m[0] / mhz:6.2f} / {m[1] / mhz:6.2f} ({m[0]:4d})"
        print(f"  {name + ': ' + text:60s} {cell(one)} {cell(right)} {cell(two)}  {'same as simulated' if ok else 'DIFFERENT'}")
        rows[name] = {"one": one, "right": right, "both": two, "ok": ok}
        bad |= not ok
    if a.json:
        with open(a.json, "w") as f:
            json.dump({"mhz": mhz, "empty": v[4], "scenarios": rows}, f)
    if bad:
        sys.exit("outputs differ from the simulated run: times not valid for that scenario")


if __name__ == "__main__":
    main()
