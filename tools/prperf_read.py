#!/usr/bin/env python3
"""
Flashes and reads the on-target cost of upstream PRs simplefoc/Arduino-FOC#583 (_atan2) and #524 (_sin / _cos)
(src/prperf, env prperf_f103): cycles per call against dev and results bit for bit. No peripheral is used: the motor
cannot move, safe with the main supply on or off. Several ST-Links: --probe <unique id>.

  python tools/prperf_read.py --elf .pio/cloud/<run>/prperf_f103/firmware.elf [--probe UID] [--no-flash]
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
FIELDS = ("magic state am0 am1 am2 amean0 amean1 amean2 a00_0 a00_1 a00_2 smin0 smin1 smean0 smean1 "
          "cmin0 cmin1 cmean0 cmean1 sneg0 sneg1 cneg0 cneg1 acases adiff anandev ananpr sccases sdiff cdiff "
          "esn0 esn1 ecn0 ecn1 esp0 esp1").split()
FMT = "<30I6f"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe")
    p.add_argument("--no-flash", action="store_true")
    a = p.parse_args()
    if not a.no_flash:
        cmd = [PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else [])
        subprocess.run(cmd, check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["prperf"])["prperf"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        t = s.target
        for _ in range(120):
            r = dict(zip(FIELDS, struct.unpack(FMT, bytes(t.read_memory_block8(addr, size)))))
            if r["magic"] == 0x5E2F0583 and r["state"] == 1:
                break
            time.sleep(1)
        else:
            sys.exit(f"not done: magic {r['magic']:#x} state {r['state']}")
    print("cycles per call (64 MHz, soft float): min / mean / (0,0)")
    for k, n in enumerate(("_atan2 dev", "_atan2 #583", "_atan2 fix A")):
        print(f"  {n:14s} {r[f'am{k}']:5d} / {r[f'amean{k}']:5d} / {r[f'a00_{k}']:5d}")
    print("  angles [0, 2pi): min / mean;  [-2pi, 0): mean")
    for k, n in enumerate(("dev", "#524")):
        print(f"  _sin {n:5s} {r[f'smin{k}']:5d} / {r[f'smean{k}']:5d};  {r[f'sneg{k}']:5d}")
        print(f"  _cos {n:5s} {r[f'cmin{k}']:5d} / {r[f'cmean{k}']:5d};  {r[f'cneg{k}']:5d}")
    print(f"#583 vs dev: {r['acases']} inputs, {r['adiff']} differ, dev NaN {r['anandev']}, #583 NaN {r['ananpr']}")
    print(f"#524 vs dev on [0, 2000) rad: {r['sccases']} angles, _sin differs {r['sdiff']}, _cos differs {r['cdiff']}")
    print(f"max |error| vs sinf/cosf: _sin [-100,0) dev {r['esn0']:.3g} #524 {r['esn1']:.3g};  "
          f"_cos [-100,0) dev {r['ecn0']:.3g} #524 {r['ecn1']:.3g};  _sin (0,100] dev {r['esp0']:.3g} #524 {r['esp1']:.3g}")


if __name__ == "__main__":
    main()
