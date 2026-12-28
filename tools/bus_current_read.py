#!/usr/bin/env python3
"""
Flashes and reads env bus_current_f103 (src/bus_current): zero, noise and drift of the bus current inputs of the F103
mainboard at rest, USB only, no motor. The firmware only reads the ADC: the motor cannot move. The board must be in a
state where flashing is allowed (motor disabled, CLAUDE.md). The run takes about 65 s.
Amperes: 50 ADC steps per ampere (A2BIT_CONV, EFeru config.h), NOT measured on this board.

  python tools/bus_current_read.py --elf .pio/cloud/<run>/bus_current_f103/firmware.elf [--probe UID] [--no-flash] [--csv FILE]
"""
import argparse
import os
import statistics
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
N_DRIFT, STEPS_PER_A = 1200, 50.0
FMT = "<4I" + "fffHH" * 40 + "8f" + f"{3 * N_DRIFT}H"
NAMES = ("PC1 bus, right", "PC0 bus, left", "PC4 phase, right", "PC5 phase, right", "VREFINT")
SAMPLING = (1.5, 7.5, 13.5, 28.5, 41.5, 55.5, 71.5, 239.5)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--no-flash", action="store_true")
    p.add_argument("--csv", help="write the drift (PC1, PC0, PC4 every 50 ms, ADC steps)")
    p.add_argument("--timeout", type=float, default=120)
    a = p.parse_args()
    if not a.no_flash:
        subprocess.run([PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else []), check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["bus_cur"])["bus_cur"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach", target_override="cortex_m") as s:
        s.target.reset()                          # run again while connected: delayMicroseconds needs the cycle counter
        end = time.time() + a.timeout
        while True:
            time.sleep(2)
            magic, state = s.target.read_memory_block32(addr, 2)
            if magic == 0x31DC0B05 and state == 5:
                break
            if time.time() > end:
                sys.exit(f"not done: magic {magic:#x} state {state}")
        v = struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))
    print(f"{v[2] / 1e6:.0f} MHz, ADC steps (0-4095)")
    for c, name in enumerate(NAMES):
        for k, cycles in enumerate(SAMPLING):
            mean, sd, sd16, lo, hi = v[4 + 5 * (8 * c + k):][:5]
            print(f"{name:17s} sampling {cycles:5.1f} cycles: mean {mean:7.1f}  sd {sd:5.2f}  sd of means of 16 {sd16:5.2f}  range {lo}-{hi}"
                  + (f"  (sd {1000 * sd / STEPS_PER_A:.0f} mA, means {1000 * sd16 / STEPS_PER_A:.0f} mA)" if c < 2 else ""))
    pull = v[204:212]
    for c in range(4):
        print(f"{NAMES[c]:17s} pull-up {pull[2 * c]:7.1f}  pull-down {pull[2 * c + 1]:7.1f}  (239.5 cycles)")
    drift = [[x / 16 for x in v[212 + c * N_DRIFT:][:N_DRIFT]] for c in range(3)]
    for c in range(3):
        parts = [statistics.fmean(drift[c][k:k + 200]) for k in range(0, N_DRIFT, 200)]
        print(f"{NAMES[c]:17s} 60 s, means of 10 s: " + " ".join(f"{x:.2f}" for x in parts) + f"  sd of the points {statistics.pstdev(drift[c]):.2f}")
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("t_s,pc1,pc0,pc4\n")
            f.writelines(f"{k * .05:.2f},{x},{y},{z}\n" for k, (x, y, z) in enumerate(zip(*drift)))


if __name__ == "__main__":
    main()
