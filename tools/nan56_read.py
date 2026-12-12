#!/usr/bin/env python3
"""
Flashes and reads the simplefoc-work #56 on-target test (src/nan56, env nan56_f103): cycles of the library _atan2
and of the two fixes, fixes vs dev bit for bit, and what a NaN electrical angle gives (phase voltages, duty cycles,
timer counts). No peripheral is used: safe on 3.3 V. Several ST-Links: --probe <unique id>.

  python tools/nan56_read.py --elf .pio/cloud/<run>/nan56_f103/firmware.elf [--probe UID] [--no-flash]
"""
import argparse
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
FIELDS = ("magic state cyc_min0 cyc_min1 cyc_min2 cyc_mean0 cyc_mean1 cyc_mean2 cyc00_0 cyc00_1 cyc00_2 "
          "cases diffA diffB maxdiffA maxdiffB worstB_y worstB_x nanDev nanA nanB r00_0 r00_1 r00_2 "
          "rnz0 rnz1 rnz2 sin_nan cos_nan norm_nan f2u_nan "
          "sU0 sU1 sU2 sdc0 sdc1 sdc2 sd0 sd1 sd2 vU0 vU1 vU2 vdc0 vdc1 vdc2 vd0 vd1 vd2 rU0 rU1 rU2 rd0 rd1 rd2").split()
FMT = "<11I3I4f3I3f3f3fI" + "3f3f3I" * 2 + "3f3I"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe")
    p.add_argument("--no-flash", action="store_true")
    a = p.parse_args()
    if not a.no_flash:
        cmd = [PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else [])
        subprocess.run(cmd, check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["nan56"])["nan56"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        t = s.target
        for _ in range(60):
            r = dict(zip(FIELDS, struct.unpack(FMT, bytes(t.read_memory_block8(addr, size)))))
            if r["magic"] == 0x56A72A00 and r["state"] == 1:
                break
            time.sleep(1)
        else:
            sys.exit(f"not done: magic {r['magic']:#x} state {r['state']}")
    names = ("dev", "fix A (early return)", "fix B (FLT_MIN)")
    print("cycles per call (64 MHz): min / mean / (0,0)")
    for k, n in enumerate(names):
        print(f"  {n:22s} {r[f'cyc_min{k}']:4d} / {r[f'cyc_mean{k}']:4d} / {r[f'cyc00_{k}']:4d}")
    print(f"vs dev, {r['cases']} inputs: A differs {r['diffA']} (max {r['maxdiffA']:.3g}), "
          f"B differs {r['diffB']} (max {r['maxdiffB']:.3g} at y={r['worstB_y']:.3g} x={r['worstB_x']:.3g})")
    print(f"NaN results: dev {r['nanDev']}, A {r['nanA']}, B {r['nanB']}")
    print(f"(0,0): dev {r['r00_0']} A {r['r00_1']} B {r['r00_2']};  (-0,-0): dev {r['rnz0']} A {r['rnz1']} B {r['rnz2']}")
    print(f"NaN angle: _sin {r['sin_nan']} _cos {r['cos_nan']} _normalizeAngle {r['norm_nan']}, "
          f"(uint32_t)(NaN*2000) = {r['f2u_nan']}")
    for tag, lab in (("s", "SinePWM"), ("v", "SpaceVectorPWM")):
        print(f"  {lab:15s} U {[round(r[f'{tag}U{i}'], 3) for i in range(3)]} dc {[r[f'{tag}dc{i}'] for i in range(3)]} "
              f"counts {[r[f'{tag}d{i}'] for i in range(3)]}")
    print(f"  reference angle 1.0 SinePWM: U {[round(r[f'rU{i}'], 3) for i in range(3)]} counts {[r[f'rd{i}'] for i in range(3)]}")


if __name__ == "__main__":
    main()
