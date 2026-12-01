#!/usr/bin/env python3
"""
Gen 1 F103 board (STM32F103RC / GD32F103RC): idle states of the 6PWM driver with active low low sides,
Candas1/simplefoc-work#60. Firmware src/phasecheck, envs idle60_ref_f103 (dev) / idle60_br_f103 (branch).
For each step: writes the phase states over SWD, optionally clears MOE (BDTR bit 15), then reads TIM1 CR2 / CCER /
BDTR and samples the 6 PWM pins and the break inputs PA6 / PB12 (GPIO IDR): % of the samples at the high level.
Put a 10k resistor on a low side pin (PB15 = phase A) to 3.3 V, run, then to GND and run again: a pin that follows
the resistor is released (floating), one that does not is driven.
ONLY with the main supply OFF (board on the ST-Link 3.3 V): the firmware refuses to start the driver above 10 V.
  python tools/idle_states.py --elf .pio/cloud/<run>/idle60_br_f103/firmware.elf

Register addresses, same on both chips: stm32f103xe.h (TIM1_BASE 0x40012C00, GPIOA/B_BASE 0x40010800/0x40010C00,
TIM_BDTR_MOE_Pos 15) and gd32f10x_timer.h / gd32f10x_gpio.h (TIMER0, GPIO_ISTAT +0x08, TIMER_CCHP_POEN BIT(15)).
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

TIM1 = 0x40012C00
CR2, CCER, BDTR = TIM1 + 0x04, TIM1 + 0x20, TIM1 + 0x44
MOE = 1 << 15
GPIOA_IDR, GPIOB_IDR = 0x40010808, 0x40010C08
OFF, ON, HI, LO = 0, 1, 2, 3
NAMES = {OFF: "OFF", ON: "ON", HI: "HI", LO: "LO"}
# phase: (timer channel, high side pin (port, bit), low side pin), include/board_stm32f103_split.h DRIVER_PINS
PHASES = {"A": (2, ("A", 10), ("B", 15)), "B": (1, ("A", 9), ("B", 14)), "C": (0, ("A", 8), ("B", 13))}
PINS = [("A", 8), ("A", 9), ("A", 10), ("B", 13), ("B", 14), ("B", 15), ("A", 6), ("B", 12)]
# (states A/B/C, duty, MOE) - plan tests 1 to 3 (#60)
STEPS = [((OFF, OFF, OFF), 0.3, 1), ((HI, HI, HI), 0.3, 1), ((ON, ON, ON), 0.0, 1),
         ((ON, ON, ON), 0.0, 0), ((OFF, OFF, OFF), 0.0, 0), ((OFF, OFF, OFF), 0.3, 1)]
SAMPLES = 400


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    a = p.parse_args()
    sym = elf_symbols(a.elf, ["req_state", "req_duty", "status", "vbus_measured", "applied"])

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

        def apply(states, duty):
            t.write32(sym["req_duty"][0], struct.unpack("<I", struct.pack("<f", duty))[0])
            t.write_memory_block8(sym["req_state"][0], list(states))
            before = rd32(sym["applied"][0])
            while rd32(sym["applied"][0]) < before + 2:   # applied by the firmware loop
                time.sleep(0.01)

        def set_moe(on):
            v = rd32(BDTR)
            t.write32(BDTR, (v | MOE) if on else (v & ~MOE))
            time.sleep(0.01)

        try:
            for states, duty, moe in STEPS:
                set_moe(True)
                apply(states, duty)
                if not moe:
                    set_moe(False)
                cr2, ccer, bdtr = rd32(CR2), rd32(CCER), rd32(BDTR)
                counts = {pin: 0 for pin in PINS}
                for _ in range(SAMPLES):
                    pa, pb = rd32(GPIOA_IDR), rd32(GPIOB_IDR)
                    for port, bit in PINS:
                        counts[(port, bit)] += ((pa if port == "A" else pb) >> bit) & 1
                pct = {pin: 100 * c / SAMPLES for pin, c in counts.items()}
                label = "/".join(NAMES[s] for s in states)
                print(f"\nstates A/B/C = {label:12s} duty {duty:.2f}  MOE {(bdtr >> 15) & 1}   "
                      f"CR2 0x{cr2:04X}  CCER 0x{ccer:04X}  BDTR 0x{bdtr:04X}")
                for ph, (ch, hpin, lpin) in PHASES.items():
                    print(f"  phase {ph}  high P{hpin[0]}{hpin[1]} {pct[hpin]:5.1f} %   "
                          f"low P{lpin[0]}{lpin[1]} {pct[lpin]:5.1f} %  (% high)")
                print(f"  break inputs PA6 {pct[('A', 6)]:5.1f} %  PB12 {pct[('B', 12)]:5.1f} %")
            # driven or floating, without an external resistor: with all phases OFF (CCxE = CCxNE = 0), flip CCxNP
            # (then OISxN with MOE=0) with the core halted (the firmware loop rewrites CCER every 1 ms; TIM1 keeps
            # running, DBGMCU_CR TIMx_STOP = 0 by default) and see whether the low side pins follow the bit
            print("\nfloating test, all phases OFF, core halted (low side pins PB15 / PB14 / PB13, % high)")
            apply((OFF, OFF, OFF), 0.0)
            t.halt()
            try:
                ccer0, cr20 = rd32(CCER), rd32(CR2)
                lows = [("B", 15), ("B", 14), ("B", 13)]

                def lows_pct():
                    c = [0, 0, 0]
                    for _ in range(SAMPLES):
                        pb = rd32(GPIOB_IDR)
                        for i, (_, bit) in enumerate(lows):
                            c[i] += (pb >> bit) & 1
                    return " / ".join(f"{100 * x / SAMPLES:5.1f}" for x in c)

                np_bits = 0x888   # CC1NP, CC2NP, CC3NP
                ois_n = 0x2A00    # OIS1N, OIS2N, OIS3N
                for moe in (1, 0):
                    set_moe(moe)
                    for ccer in (ccer0 | np_bits, ccer0 & ~np_bits):
                        t.write32(CCER, ccer)
                        if moe:
                            print(f"  MOE 1  CCER 0x{ccer:04X}: {lows_pct()}")
                        else:
                            for cr2 in (cr20 | ois_n, cr20 & ~ois_n):
                                t.write32(CR2, cr2)
                                print(f"  MOE 0  CCER 0x{ccer:04X} CR2 0x{cr2:04X}: {lows_pct()}")
                t.write32(CR2, cr20)
                t.write32(CCER, ccer0)
            finally:
                set_moe(True)
                t.resume()
        finally:
            set_moe(True)
            apply((OFF, OFF, OFF), 0.0)
            print("\nMOE 1, all phases OFF")


if __name__ == "__main__":
    main()
