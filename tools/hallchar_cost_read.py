#!/usr/bin/env python3
"""
Flashes and reads envs hallchar_cost_f103, hallchar_lib_f103, hallchar_fast_f103, hallchar_raw_f103 (src/hallchar_cost): time of the class HallMotorCharacteriser, calculation only. No
peripheral is used: the motor cannot move. The board must be in a state where flashing is allowed (motor disabled, CLAUDE.md).

  python tools/hallchar_cost_read.py --elf .pio/cloud/<run>/hallchar_cost_f103/firmware.elf [--probe UID] [--no-flash]
      [--expect <check sum printed by test_native/motorid/library/cost_on_pc.py>]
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
FMT = "<4I27I8I10f5If"
PHASES = ("rest", "voltage ramp", "voltage steps", "(solving)", "halls, one turn", "(solving)", "wheel held", "free wheel", "(solving)")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--no-flash", action="store_true")
    p.add_argument("--expect")
    p.add_argument("--timeout", type=float, default=300)
    a = p.parse_args()
    if not a.no_flash:
        subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else []), check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["hall_cost"])["hall_cost"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects, also after a flash: run again while connected
        s.target.reset()
        end = time.time() + a.timeout
        while True:
            time.sleep(1)
            v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
            if v[0] == 0x31DC0C1A and v[1] == 5:
                break
            if v[0] == 0x31DC0C1A and v[1] == 9:
                sys.exit("the lighter driver or current sense did not find its registers")
            if time.time() > end:
                sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    mhz, n, mean, top = v[2] / 1e6, v[4:13], v[13:22], v[22:31]
    if not 0 < mean[7] < 1000000:
        sys.exit("cycle counter stopped during the run: times not valid")
    print(f"{mhz:.0f} MHz, status {v[3]} (2 = done)")
    for k, name in enumerate(PHASES):
        if n[k]:
            print(f"step(), {name:16s} {n[k]:6d} steps  mean {mean[k] / mhz:7.2f} us  longest {top[k] / mhz:7.2f} us")
    print(f"  of which current readings and voltages to the driver: mean {v[31] / mhz:.2f} us")
    print(f"poll(), free wheel: per step {v[32] / mhz:.2f} us, longest call {v[33] / mhz:.0f} us for {v[34]} steps")
    print("poll(), end of the voltage steps {:.1f} ms, of the halls {:.2f} ms, of the test {:.2f} ms".format(*(x / mhz / 1000 for x in v[35:38])))
    if v[49]:
        names = ("library, memory", "library, registers", "lighter", "lighter, calibration fixed", "raw, no float")
        print("reading of two phases: " + ", ".join(f"{k} {c / mhz:.2f} us" for k, c in zip(names, v[49:54])))
        print(f"  largest gap library / lighter over the 4096 ADC steps: {v[54] * 1000:.2f} mA (1 step = 29.8 mA)")
    f = v[39:49]
    print(f"found R {f[0]:.5f} L {f[1] * 1e3:.4f} mH KV {f[2]:.3f} dead {f[3] * 1e6:.3f} us")
    print(f"check sum 0x{v[38]:08x}", "" if not a.expect else "same as the PC" if v[38] == int(a.expect, 0) else f"DIFFERENT from the PC {a.expect}")


if __name__ == "__main__":
    main()
