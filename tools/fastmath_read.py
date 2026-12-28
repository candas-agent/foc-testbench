#!/usr/bin/env python3
"""
Flashes and reads env fastmath_f103 (src/fastmath): cycles of the parts of loopFOC, of lighter variants and of whole
lighter loops, and their compare values against dev. No peripheral is used: the motor cannot move. The board must be in a
state where flashing is allowed (motor disabled, CLAUDE.md). Several ST-Links: --probe <unique id>.

  python tools/fastmath_read.py --elf .pio/cloud/<run>/fastmath_f103/firmware.elf [--probe UID] [--no-flash] [--json out]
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

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
PARTS = ("_micros|HallSensor::update|electricalAngle|getPhaseCurrents|getABCurrents (Clarke)|getDQCurrents (Park)|"
         "LowPassFilter|PIDController|setPhaseVoltage + setPwm|setPwm + compare values|move() velocity + hall speed|"
         "HallSensor::getVelocity").split("|")
FNS = ("sincos dev|sincos one index|sincos one index + bits|sincos polynomial|sincos rotation|sincos integers|sinf + cosf|"
       "atan2 dev|atan2 dev + bits|atan2 order 2 + bits|atan2 integers|atan2f|normalize dev|normalize no fmodf|sqrt dev|"
       "sqrt + Newton|sqrtf|constrain dev|constrain bits|fabsf|fabs bits|0.5f * x|half on the exponent|a + b|a * b|a / b|"
       "a < b float|a < b bits").split("|")
LOOPS = ("dev", "float regrouped", "float + bits + int SVPWM", "integers", "integers, int angle",
         "integers, hall estimator (interpolated, speed)", "integers, hall estimator, fixed dt, no clock")
NP, NF, NL = len(PARTS), len(FNS), len(LOOPS)
FMT = f"<4I{2 * NP}I{2 * NF}I{2 * NL}I2I{NL}i{NL}II"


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
    addr, size = elf_symbols(a.elf, ["fm"])["fm"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects (DEMCR = 0), also after a flash: run again while connected
        s.target.reset()
        time.sleep(1)
        for _ in range(60):
            v = list(struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size))))
            if v[0] == 0x5E2F0F02 and v[1] == 5:
                break
            time.sleep(0.5)
        else:
            sys.exit(f"not done: magic {v[0]:#x} state {v[1]}")
    assert v[3] == NP | NF << 8 | NL << 16, hex(v[3])
    mhz = v[2] / 1e6
    take = lambda n: [v.pop(0) for _ in range(n)]
    take(4)
    pairs = lambda n: [take(2) for _ in range(n)]
    parts, fns, loops = pairs(NP), pairs(NF), pairs(NL)
    volt, ok = take(2)
    if any(m[0] == 0 or m[0] > 1000000 for m in parts + fns + loops):
        sys.exit("cycle counter stopped during the run: values not valid")
    dmax, dsum, dn = take(NL), take(NL), take(1)[0]
    row = lambda name, m: print(f"  {name:32s} {m[0]:6d} / {m[1]:6d} cycles  {m[0] / mhz:7.2f} us")
    print(f"{mhz:.0f} MHz, mean / max per call\nparts of dev")
    for n, m in zip(PARTS, parts):
        row(n, m)
    print("functions")
    for n, m in zip(FNS, fns):
        row(n, m)
    print("loopFOC, foc_current + SVPWM, 2 currents, halls")
    for k, (n, m) in enumerate(zip(LOOPS, loops)):
        row(n, m)
        if k >= 5:
            continue
        if k:
            print(f"{'':35s}compare values against dev: max {dmax[k]} ticks of 2000, mean {dsum[k] / dn:.3f}")
    print(f"  dev, torque mode voltage: {volt} cycles {volt / mhz:.2f} us; integer range ok: {ok}")
    if a.json:
        with open(a.json, "w") as f:
            json.dump({"mhz": mhz, "parts": dict(zip(PARTS, parts)), "functions": dict(zip(FNS, fns)),
                       "loops": dict(zip(LOOPS, loops)), "voltage": volt, "diff_max": dmax, "diff_sum": dsum, "diff_n": dn}, f)


if __name__ == "__main__":
    main()
