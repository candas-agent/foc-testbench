#!/usr/bin/env python3
"""
Flashes and reads env motorid_cost_f103 (src/motorid_cost): time of src/motorid, the board that measures its own motor,
calculation only. No peripheral is used: the motor cannot move. The board must be in a state where flashing is allowed
(motor disabled, CLAUDE.md). Several ST-Links: --probe <unique id>. The run takes some tens of seconds.

  python tools/motorid_cost_read.py --elf .pio/cloud/<run>/motorid_cost_f103/firmware.elf [--probe UID] [--no-flash]
      [--expect <check sum printed by test_native/motorid/cost_host>]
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
FMT = "<13I34f8Bf"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--no-flash", action="store_true")
    p.add_argument("--expect")
    p.add_argument("--timeout", type=float, default=180)
    a = p.parse_args()
    if not a.no_flash:
        subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else []), check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["mid_cost"])["mid_cost"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects, also after a flash: run again while connected
        s.target.reset()
        end = time.time() + a.timeout
        while True:
            time.sleep(1)
            v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
            if v[0] == 0x31DC0571 and v[1] == 5:
                break
            if time.time() > end:
                sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    mhz = v[2] / 1e6
    if v[4] == 0 or v[4] > 1000000:
        sys.exit("cycle counter stopped during the run: values not valid")
    us = lambda c: f"{c:7d} cycles {c / mhz:8.2f} us"
    print(f"{mhz:.0f} MHz, end {v[3]} (1 = done)")
    print("mid_period, still test   mean", us(v[4]), " max", us(v[5]))
    print("mid_period, free wheel   mean", us(v[6]), " max", us(v[7]))
    print("mid_poll, per period     mean", us(v[8]))
    print(f"mid_poll, longest call        {us(v[9])}  for {v[10]} periods = {v[10] * 62.5:.0f} us")
    print("mid_finish                   ", us(v[11]))
    f = v[13:]
    print(f"found R {f[0]:.5f} Lq {f[1] * 1e3:.4f} Ld {f[4] * 1e3:.4f} mH flux {f[2]:.5f} dead {f[3] * 1e6:.3f} us (A {f[7] * 1e6:.3f} B {f[8] * 1e6:.3f} C {f[9] * 1e6:.3f})"
          f" Halls {f[10]:.2f} {f[11]:.2f} {f[12]:.2f}")
    print(f"inertia {f[27] * 1e3:.3f} g.m2 dry {f[28]:.4f} N.m viscous {f[29] * 1e3:.3f} mN.m.s bump {f[30] * 1e3:.2f} mN.m")
    print(f"check sum 0x{v[12]:08x}", "" if not a.expect else "same as the PC build" if v[12] == int(a.expect, 0) else f"DIFFERENT from the PC build {a.expect}")


if __name__ == "__main__":
    main()
