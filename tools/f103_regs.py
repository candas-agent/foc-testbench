#!/usr/bin/env python3
"""
Reads the registers that drive the power stage and the current sense of a gen 1 hoverboard mainboard (STM32F103 /
GD32F103): TIM1, ADC1-3, the GPIO configuration and levels of the PWM, current and hall pins, clocks. Read only, over
SWD, the firmware keeps running; nothing is sent to the board. To compare two firmwares (e.g. the bench firmware,
which has driven the motor, and src/intfoc_f103): save one with --json, give it to the other read with --ref.

  python tools/f103_regs.py [--probe UID] [--json out.json] [--ref other.json]
"""
import argparse
import json
import os
import sys

BASES = {"RCC": 0x40021000, "AFIO": 0x40010000, "GPIOA": 0x40010800, "GPIOB": 0x40010C00, "GPIOC": 0x40011000,
         "TIM1": 0x40012C00, "ADC1": 0x40012400, "ADC2": 0x40012800, "ADC3": 0x40013C00}
REGS = {
    "RCC": {"CFGR": 0x04, "APB2ENR": 0x18},
    "AFIO": {"MAPR": 0x04},
    "GPIOA": {"CRL": 0x00, "CRH": 0x04, "IDR": 0x08, "ODR": 0x0C},
    "GPIOB": {"CRL": 0x00, "CRH": 0x04, "IDR": 0x08, "ODR": 0x0C},
    "GPIOC": {"CRL": 0x00, "CRH": 0x04, "IDR": 0x08, "ODR": 0x0C},
    "TIM1": {"CR1": 0x00, "CR2": 0x04, "SMCR": 0x08, "DIER": 0x0C, "CCMR1": 0x18, "CCMR2": 0x1C, "CCER": 0x20,
             "PSC": 0x28, "ARR": 0x2C, "RCR": 0x30, "CCR1": 0x34, "CCR2": 0x38, "CCR3": 0x3C, "CCR4": 0x40, "BDTR": 0x44},
    "ADC1": {"CR1": 0x04, "CR2": 0x08, "SMPR1": 0x0C, "SMPR2": 0x10, "JSQR": 0x38, "SQR1": 0x2C, "SQR3": 0x34},
    "ADC2": {"CR1": 0x04, "CR2": 0x08, "SMPR1": 0x0C, "SMPR2": 0x10, "JSQR": 0x38, "SQR1": 0x2C, "SQR3": 0x34},
    "ADC3": {"CR1": 0x04, "CR2": 0x08, "SMPR1": 0x0C, "SMPR2": 0x10, "JSQR": 0x38, "SQR1": 0x2C, "SQR3": 0x34},
}
# pins of the board (include/board_stm32f103_split.h)
PINS = [("PA8", "high side C"), ("PA9", "high side B"), ("PA10", "high side A"), ("PB13", "low side C"),
        ("PB14", "low side B"), ("PB15", "low side A"), ("PC4", "current B"), ("PC5", "current A"),
        ("PC2", "bus voltage"), ("PC10", "hall A"), ("PC11", "hall B"), ("PC12", "hall C"), ("PA5", "power latch")]
MODES = {0x0: "analog", 0x4: "input floating", 0x8: "input pull", 0x1: "output PP 10M", 0x2: "output PP 2M",
         0x3: "output PP 50M", 0x9: "AF PP 10M", 0xA: "AF PP 2M", 0xB: "AF PP 50M", 0x5: "output OD 10M",
         0x6: "output OD 2M", 0x7: "output OD 50M", 0xD: "AF OD 10M", 0xE: "AF OD 2M", 0xF: "AF OD 50M"}


def decode(v):
    """What matters for the power stage, in words."""
    t = v["TIM1"]
    ccer, bdtr, cr1, cr2 = t["CCER"], t["BDTR"], t["CR1"], t["CR2"]
    out = {}
    out["timer period (ARR), prescaler, repetition"] = f'{t["ARR"]}, {t["PSC"]}, {t["RCR"]}'
    out["counting"] = {0: "edge aligned", 1: "center aligned 1", 2: "center aligned 2", 3: "center aligned 3"}[cr1 >> 5 & 3]
    out["timer running"] = cr1 & 1
    for ch in (1, 2, 3):
        b = ccer >> (4 * (ch - 1)) & 0xF
        mode = (t["CCMR1"] >> (4 + 8 * (ch - 1)) & 7) if ch < 3 else (t["CCMR2"] >> 4 & 7)
        out[f"channel {ch}"] = (f'mode {mode}, high side {"on" if b & 1 else "off"} active {"low" if b & 2 else "high"}, '
                                f'low side {"on" if b & 4 else "off"} active {"low" if b & 8 else "high"}, '
                                f'idle levels {cr2 >> (8 + 2 * (ch - 1)) & 1} / {cr2 >> (9 + 2 * (ch - 1)) & 1}')
    out["dead time (DTG)"] = bdtr & 0xFF
    out["outputs enabled (MOE)"] = bdtr >> 15 & 1
    out["OSSR, OSSI, AOE, BKE"] = f"{bdtr >> 11 & 1}, {bdtr >> 10 & 1}, {bdtr >> 14 & 1}, {bdtr >> 12 & 1}"
    out["ADC clock divider"] = (2, 4, 6, 8)[v["RCC"]["CFGR"] >> 14 & 3]
    for adc in ("ADC1", "ADC2", "ADC3"):
        a = v[adc]
        n = (a["JSQR"] >> 20 & 3) + 1
        chans = [a["JSQR"] >> (15 - 5 * k) & 31 for k in range(n)][::-1]
        smp = lambda c: (a["SMPR1"] >> (3 * (c - 10)) & 7) if c >= 10 else (a["SMPR2"] >> (3 * c) & 7)
        out[adc] = (f'on {a["CR2"] & 1}, dual mode {a["CR1"] >> 16 & 15}, injected channels {chans} sampling codes '
                    f'{[smp(c) for c in chans]}, injected trigger {a["CR2"] >> 12 & 7} enabled {a["CR2"] >> 15 & 1}, '
                    f'JEOC interrupt {a["CR1"] >> 7 & 1}')
    for pin, what in PINS:
        port, n = "GPIO" + pin[1], int(pin[2:])
        cfg = (v[port]["CRL" if n < 8 else "CRH"] >> (4 * (n & 7))) & 0xF
        out[f"{pin} {what}"] = f'{MODES.get(cfg, hex(cfg))}, level {v[port]["IDR"] >> n & 1}'
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--json")
    p.add_argument("--ref", help="JSON of another read: the differences are marked")
    a = p.parse_args()
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        v = {blk: {name: s.target.read32(BASES[blk] + off) for name, off in regs.items()} for blk, regs in REGS.items()}
    d = decode(v)
    ref = json.load(open(a.ref)) if a.ref else None
    refd = decode(ref["raw"]) if ref else {}
    for k, x in d.items():
        mark = "" if not ref or refd.get(k) == x else f"    <-- reference: {refd.get(k)}"
        print(f"{k:42s} {x}{mark}")
    print("raw:")
    for blk, regs in v.items():
        print("  " + blk + " " + " ".join(f"{n}={x:#x}" for n, x in regs.items()))
    if a.json:
        with open(a.json, "w") as f:
            json.dump({"raw": v, "decoded": d}, f, indent=1)


if __name__ == "__main__":
    sys.exit(main())
