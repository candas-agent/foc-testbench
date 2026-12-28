#!/usr/bin/env python3
"""
Known SimpleFOC bugs on the real microcontroller, without power and without a motor (src/fixcheck, envs fixcheck_*).
Reads the text the firmware leaves in RAM (SWD, does not flash). Exit code 1 if a check is BAD (expected with _dev).

  python tools/fixcheck.py --elf <elf> --probe <serial>              pyOCD: gen 1 mainboard
  python tools/fixcheck.py --port COM8                               ESC1: same text on its serial port, every 5 s
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
MAGIC = 0xF1C5C4EC


def by_swd(elf, probe):
    from board_mem import elf_symbols
    from pyocd.core.helpers import ConnectHelper
    syms = elf_symbols(elf, ["fixcheck_magic", "fixcheck_len", "fixcheck_log"])
    with ConnectHelper.session_with_chosen_probe(unique_id=probe, connect_mode="attach",
                                                 target_override="stm32f103rc") as s:
        t = s.board.target
        t.resume()
        for _ in range(30):  # the checks last up to 20 s
            if t.read32(syms["fixcheck_magic"][0]) == MAGIC:
                n = t.read32(syms["fixcheck_len"][0])
                return bytes(t.read_memory_block8(syms["fixcheck_log"][0], n)).decode(errors="replace")
            time.sleep(1)
    sys.exit("no result: wrong ELF, or the firmware stopped before the end")


def by_serial(port):
    import serial
    with serial.Serial(port, 115200, timeout=1) as s:
        text, end = "", time.time() + 30
        while time.time() < end:
            text += s.read(4096).decode(errors="replace")
            a = text.find("fixcheck, library")
            b = text.find("TOTAL", a)
            if a >= 0 and b >= 0 and "\n" in text[b:]:
                return text[a:text.index("\n", b) + 1]
    sys.exit("no complete result on the serial port")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf")
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--port")
    a = p.parse_args()
    if not a.port and not a.elf:
        p.error("--elf or --port")
    text = by_serial(a.port) if a.port else by_swd(a.elf, a.probe)
    print(text.replace("\r", ""))
    sys.exit(1 if "\nBAD " in text else 0)


if __name__ == "__main__":
    main()
