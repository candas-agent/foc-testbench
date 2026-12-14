#!/usr/bin/env python3
"""
Passive check of the dbg reads through the probe (no command, the motor is not touched): how often a read spans two
firmware loops (torn: seq_head != seq_tail, firmware with DBG_MAGIC v7), how many loops one read takes, and the loop
period from the update counter (loops counted between reads over the wall clock).

  BENCH_PROBE=<serial> python tools/dbg_tear.py --env esc1_charac --elf <elf> [--seconds 5]

Why: on the ESC1 (loop 31 us with the motor disabled) charac_run.py openloop fitted a read delay of 340 us between
the voltage and the currents of a read, against 80 us on the model, whose reads are atomic (Candas1/simplefoc-work#69).
Then the snapshot on request (dbg_snap): its rate, and that none is torn.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory  # noqa: E402


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="esc1_charac")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--seconds", type=float, default=5.0)
    a = p.parse_args()
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    with BoardMemory(elf) as mem:
        if mem.dbg_v6: sys.exit("firmware without seq_head / seq_tail (dbg v6): flash a v7 build")
        n = torn = 0
        spans, durs = [], []
        t_first = s_first = None
        end = time.time() + a.seconds
        while time.time() < end:
            t0 = time.perf_counter()
            d = mem.read_dbg()
            t1 = time.perf_counter()
            n += 1; torn += d["torn"]
            spans.append((d["seq_tail"] - d["seq_head"]) % 2 ** 32)
            durs.append(t1 - t0)
            if t_first is None: t_first, s_first = (t0 + t1) / 2, d["seq_head"]
            t_last, s_last = (t0 + t1) / 2, d["seq_head"]
        snap = []
        if mem.has_snapshot:
            end = time.time() + a.seconds
            while time.time() < end:
                t0 = time.perf_counter(); d = mem.read_dbg_snapshot(); t1 = time.perf_counter()
                snap.append((t1 - t0, d is None, d is not None and d["torn"]))
    loops = (s_last - s_first) % 2 ** 32
    print(f"{n} reads in {t_last - t_first:.2f} s, read time {1e3 * sum(durs) / n:.2f} ms mean, max {1e3 * max(durs):.2f} ms")
    print(f"torn reads: {torn} ({100 * torn / n:.1f} %)")
    if loops:
        print(f"loop period: {1e6 * (t_last - t_first) / loops:.1f} us ({loops} loops counted)")
        print(f"loops per read: {loops / max(1, n - 1):.1f}")
    if snap:
        print(f"snapshots (dbg_snap): {len(snap)} in {a.seconds:.1f} s, {1e3 * sum(x[0] for x in snap) / len(snap):.2f} ms each, "
              f"no answer {sum(x[1] for x in snap)}, torn {sum(x[2] for x in snap)}")
    else:
        print("no dbg_snap in this firmware")


if __name__ == "__main__":
    main()
