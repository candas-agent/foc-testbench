#!/usr/bin/env python3
"""
Candas1/simplefoc-work#61 / #62: 6PWM outputs after driver.init() and in each PhaseState, gen 1 F103 board,
firmware src/phasecheck built with PHASECHECK_INIT_WAIT (envs sw61_* = software 6PWM pins, init62_* = the board's
hardware 6PWM pins). Flashes, waits for the stop after init (status 4), samples the 6 pins (GPIO IDR, % of samples
at the high level) and reads the timer registers, then releases the firmware (go = 1: enable()) and repeats for
each step (phase states written over SWD, duty 0.3 unless said).
The level that means "on" depends on the polarity: low sides active low on this board (on = 0 % high).
ONLY with the main supply OFF: the firmware refuses to start the driver above 10 V (status 2).

  python tools/phase_sw61.py --elf .pio/cloud/<run>/sw61_ref_f103/firmware.elf --sw [--probe UID] [--no-flash]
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
PORT = {"A": 0x40010800, "B": 0x40010C00, "C": 0x40011000}
TIMERS = {"TIM1": 0x40012C00, "TIM8": 0x40013400, "TIM4": 0x40000800}  # RM0008 memory map
SW_PINS = ["PA8", "PA9", "PC6", "PC7", "PB8", "PB9"]
HW_PINS = ["PA10", "PB15", "PA9", "PB14", "PA8", "PB13"]
STEPS = [("ON x3 0.3", (1, 1, 1), 0.3), ("OFF x3", (0, 0, 0), 0.3), ("HI x3 0.3", (2, 2, 2), 0.3),
         ("LO x3 0.3", (3, 3, 3), 0.3), ("ON x3 1.0", (1, 1, 1), 1.0), ("ON x3 0.0", (1, 1, 1), 0.0)]


def sample(t, pins, n=200):
    hi = {p: 0 for p in pins}
    for _ in range(n):
        idr = {k: t.read32(b + 8) for k, b in PORT.items()}
        for p in pins:
            hi[p] += (idr[p[1]] >> int(p[2:])) & 1
    return "  ".join(f"{p} {100 * hi[p] // n:3d}%" for p in pins)


def regs(t):
    out = []
    for name, b in TIMERS.items():
        ccer, arr, bdtr = t.read32(b + 0x20), t.read32(b + 0x2C), t.read32(b + 0x44)
        ccr = [t.read32(b + 0x34 + 4 * k) for k in range(4)]
        ccmr = (t.read32(b + 0x18), t.read32(b + 0x1C))
        out.append(f"{name}: CCER {ccer:#06x} CCR {ccr} ARR {arr} CCMR {ccmr[0]:#06x}/{ccmr[1]:#06x}"
                   + (f" MOE {bdtr >> 15 & 1}" if name != "TIM4" else ""))
    return "\n    ".join(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--sw", action="store_true", help="software 6PWM pins (sw61_* envs)")
    p.add_argument("--probe")
    p.add_argument("--no-flash", action="store_true")
    a = p.parse_args()
    pins = SW_PINS if a.sw else HW_PINS
    if not a.no_flash:
        subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else []),
                       check=True, capture_output=True)
    sym = elf_symbols(a.elf, ["req_state", "req_duty", "status", "go", "applied", "vbus_measured"])
    A = {k: v[0] for k, v in sym.items()}
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        t = s.target
        for _ in range(50):
            st = t.read32(A["status"])
            if st in (2, 3, 4) or (st == 1 and t.read32(A["go"])):
                break
            time.sleep(0.1)
        vbus = struct.unpack("<f", struct.pack("<I", t.read32(A["vbus_measured"])))[0]
        print(f"{os.path.basename(os.path.dirname(a.elf))}: status {st}, Vbus {vbus:.1f} V, pins {' '.join(pins)} (high, low per phase)")
        if st in (2, 3):
            sys.exit("driver not started (2: bus voltage too high, 3: init failed)")
        if st == 4:
            print(f"after init  {sample(t, pins)}\n    {regs(t)}")
            t.write32(A["go"], 1)
        for label, states, duty in STEPS:
            t.write_memory_block8(A["req_state"], list(states))
            t.write32(A["req_duty"], struct.unpack("<I", struct.pack("<f", duty))[0])
            n = t.read32(A["applied"])
            while t.read32(A["applied"]) < n + 3:
                time.sleep(0.01)
            print(f"{label:11s} {sample(t, pins)}\n    {regs(t)}")


if __name__ == "__main__":
    main()
