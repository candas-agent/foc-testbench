#!/usr/bin/env python3
"""
Reads the on-target cost of simplefoc/Arduino-FOC#529 (_sign, _round, _constrain as functions), src/macros529, one env
per library version: macros529_<dev|pr|fix|cmp>_<f103|esc1>. No peripheral is used: the motor cannot move. Does not flash.

  python tools/macros529_read.py --elf <flashed elf> --name dev_f103 --json m529.json [--probe UID]   one board read, added to the file
  python tools/macros529_read.py --show m529.json                                                     tables, no board
"""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))

MAGIC, N = 0x5E2F0529, 32
FMT = f"<4I{N}I{N}I24if"
CASES = [f"_sign {v}, x {s}" for v in ("library", "two tests", "== 0 + signbit", "bits") for s in ("< 0", "= 0", "> 0")] + [
    "_constrain, below", "_constrain, inside", "_constrain, above", "_round", "PID", "setPwm (no timer write)",
    "loopFOC voltage, sine", "loopFOC voltage, SVPWM", "loopFOC foc_current, sine", "loopFOC foc_current, SVPWM",
    "move torque", "move velocity", "move angle", "move angle_openloop, forward", "move angle_openloop, backward"]
SIGN_INPUTS = "-2.5 -0.1 -0.0 0 0.1 2.5"


def parse(raw):
    v = struct.unpack(FMT, raw)
    n = v[3]
    s = v[4 + 2 * N:]
    return {"magic": v[0], "state": v[1], "cpu_hz": v[2], "mean": v[4:4 + n], "min": v[4 + N:4 + N + n],
            "sign": [s[k:k + 6] for k in range(0, 24, 6)], "nan_constrained": repr(s[24])}


def read_board(elf, probe):
    from board_mem import elf_symbols
    from pyocd.core.helpers import ConnectHelper
    addr, size = elf_symbols(elf, ["m529"])["m529"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    with ConnectHelper.session_with_chosen_probe(unique_id=probe, connect_mode="attach", target_override="cortex_m") as s:
        for _ in range(20):
            r = parse(bytes(s.target.read_memory_block8(addr, size)))
            if r["magic"] == MAGIC and r["state"] == 1:
                assert len(r["mean"]) == len(CASES), len(r["mean"])
                return r
            time.sleep(0.5)
    sys.exit(f"not done or wrong ELF: magic {r['magic']:#x} state {r['state']}")


def show(d):
    for board in sorted({k.split("_")[1] for k in d}):
        names = [k for k in ("dev", "pr", "fix", "cmp") if f"{k}_{board}" in d]
        rs = [d[f"{k}_{board}"] for k in names]
        print(f"\n{board}, {rs[0]['cpu_hz'] / 1e6:.0f} MHz, mean cycles (difference with {names[0]})")
        for i, c in enumerate(CASES):
            print(f"  {c:32s}" + "".join(f" {k} {r['mean'][i]:5d} ({r['mean'][i] - rs[0]['mean'][i]:+5d})" for k, r in zip(names, rs)))
        for k, r in zip(names, rs):
            print(f"  {k}: _sign({SIGN_INPUTS}) = {list(r['sign'][0])}, _constrain(NaN, -1, 1) = {r['nan_constrained']}")
        print("  variants (two tests, == 0 + signbit, bits): " + ", ".join(str(list(x)) for x in rs[0]["sign"][1:]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf")
    p.add_argument("--name")
    p.add_argument("--json")
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--show")
    a = p.parse_args()
    path = a.show or a.json
    d = json.load(open(path)) if path and os.path.exists(path) else {}
    if not a.show:
        if not (a.elf and a.name and a.json):
            p.error("--elf, --name and --json, or --show")
        d[a.name] = read_board(a.elf, a.probe)
        json.dump(d, open(a.json, "w"), indent=1)
    show(d)


if __name__ == "__main__":
    main()
