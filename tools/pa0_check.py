#!/usr/bin/env python3
"""Flashes and reads pa0check_f103 (src/pa0check): does the library ever return the ADC channel of PA0? Nothing can move.

  python tools/pa0_check.py <firmware.elf> --probe <unique id>
"""
import argparse
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("elf")
    p.add_argument("--probe", required=True)
    a = p.parse_args()
    subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", a.elf, "-u", a.probe], check=True, capture_output=True)
    sym = elf_symbols(a.elf, ["pa", "uwTick"])
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        s.target.reset()
        for wait in (1, 2, 5):
            time.sleep(wait)
            magic, state, pa1, pa0 = s.target.read_memory_block32(sym["pa"][0], 4)
            print("magic %#x, state %d, PA1 -> %#x, PA0 -> %#x, clock of the processor %d ms" % (
                magic, state, pa1, pa0, s.target.read32(sym["uwTick"][0])), flush=True)
    if magic != 0x5041300A:
        sys.exit("wrong firmware or not running")
    print("PA0: the library never returns" if state == 2 else "PA0: the library returns" if state == 3 else "stopped before PA0")


if __name__ == "__main__":
    main()
