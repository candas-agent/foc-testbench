#!/usr/bin/env python3
"""
Gen 1 F103 board: hardware break of the STM32 6PWM driver (TIM1, BKIN = PB12, active low),
Candas1/simplefoc-work#66. Firmware src/breakcheck, env break66_f103.
Steps (cmd written over SWD, see break_check.cpp): before enable, enableBreak, software break (EGR.BG), rearm,
PB12 driven low (pin break), rearm while low (must fail), PB12 released, rearm. For each: TIM1 BDTR (BKE, BKP,
AOE, MOE), SR.BIF, isBroken, the result of the call, and the 6 PWM pins + PB12 (% of samples high).
Expected with MOE=0: high sides 0 %, low sides 100 % (active low: idle = off, #60).
ONLY with the main supply OFF (board on the ST-Link 3.3 V): the firmware refuses to start the driver above 10 V.
  python tools/break_check.py --elf .pio/cloud/<run>/break66_f103/firmware.elf

Registers: stm32f103xe.h (TIM1_BASE 0x40012C00, SR +0x10, BDTR +0x44, BKE bit 12, BKP 13, AOE 14, MOE 15, BIF bit 7;
GPIOA/B IDR 0x40010808 / 0x40010C08).
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

TIM1 = 0x40012C00
SR, BDTR = TIM1 + 0x10, TIM1 + 0x44
GPIOA_IDR, GPIOB_IDR = 0x40010808, 0x40010C08
PINS = [("HA", "A", 10), ("HB", "A", 9), ("HC", "A", 8), ("LA", "B", 15), ("LB", "B", 14), ("LC", "B", 13),
        ("PB12", "B", 12)]
STEPS = [("before enable", 0), ("enableBreak", 1), ("software break", 2), ("rearm", 3), ("PB12 low", 4),
         ("rearm, PB12 low", 3), ("PB12 released", 5), ("rearm", 3)]
SAMPLES = 300


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    a = p.parse_args()
    sym = elf_symbols(a.elf, ["cmd", "status", "vbus_measured", "result", "broken", "done"])

    from pyocd.core.helpers import ConnectHelper
    session = ConnectHelper.session_with_chosen_probe(connect_mode="attach", target_override="cortex_m",
                                                      frequency=4_000_000, options={"resume_on_disconnect": True})
    if session is None:
        sys.exit("no debug probe found")
    with session:
        t = session.board.target
        rd32 = t.read32
        status = rd32(sym["status"][0])
        vbus = struct.unpack("<f", struct.pack("<I", rd32(sym["vbus_measured"][0])))[0]
        print(f"status {status}  vbus {vbus:.2f} V")
        if status != 1:
            sys.exit("driver not running (2: bus voltage above 10 V, 3: driver init failed, 0: not started)")
        print(f"{'step':18} res BKE BKP AOE MOE BIF brk  " + " ".join(f"{n:>4}" for n, _, _ in PINS))
        for name, c in STEPS:
            res = "-"
            if c:
                before = rd32(sym["done"][0])
                t.write32(sym["cmd"][0], c)
                while rd32(sym["done"][0]) == before:
                    time.sleep(0.005)
                res = str(rd32(sym["result"][0]))
            time.sleep(0.02)
            bdtr, sr, brk = rd32(BDTR), rd32(SR), rd32(sym["broken"][0])
            counts = [0] * len(PINS)
            for _ in range(SAMPLES):
                idr = {"A": rd32(GPIOA_IDR), "B": rd32(GPIOB_IDR)}
                for i, (_, port, bit) in enumerate(PINS):
                    counts[i] += (idr[port] >> bit) & 1
            bits = [(bdtr >> b) & 1 for b in (12, 13, 14, 15)] + [(sr >> 7) & 1, brk]
            print(f"{name:18} {res:>3} " + " ".join(f"{b:>3}" for b in bits) + "  "
                  + " ".join(f"{100 * n // SAMPLES:>4}" for n in counts))


if __name__ == "__main__":
    main()
