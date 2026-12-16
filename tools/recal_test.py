#!/usr/bin/env python3
"""
Origin of the current sense offset error seen at 0 V right after start-up (#84: -29 mA on both phases, cold or warm).

The library calibrates the offsets once at start-up (driver enabled, all phases at 50 %, 2000 reads 1 ms apart).
This tool replays that same calibration later, with the board settled (bench command XZ, motor disabled), and reads
the error at 0 V right after, as offset_drift.py --mode zero:
  - about 0 after XZ: the start-up error comes from the start-up moment (something still settling 1-3 s after power-on);
  - about the same -29 mA after XZ: it comes from the method (calibration state differs from the running state).

Each pass: zero reading (before), XZ, zero reading (after). Zero reading = THE MOTOR IS ENABLED at 0 V in open loop
(DB0, MC4, MT0, as offset_trim.py) for --avg s after 1 s, then ME0. Real current 0. The offsets are left as the
last XZ set them (reset the board to get the start-up calibration back).

  python tools/recal_test.py --env dt_f103_6427_cal --elf <flashed elf> [--passes 5] [--avg 4] [--out f.csv]
"""
import argparse
import csv
import datetime
import os
import statistics as st
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort  # noqa: E402


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="dt_f103_6427_cal")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--passes", type=int, default=5)
    p.add_argument("--avg", type=float, default=4.0, help="[s] averaging time per zero reading")
    p.add_argument("--out", help="CSV (default data/<today>/recal_test.csv)")
    a = p.parse_args()
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), "recal_test.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)

    with BoardMemory(elf) as mem:
        port = RttPort(mem, timeout=0.1)

        def cmd(c, t=0.3):
            port.write((c + "\n").encode())
            end, txt = time.time() + t, ""
            while time.time() < end:
                txt += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            return txt.strip().replace("\n", " | ")

        def zero():
            cmd("ME1", 0.1)
            try:
                time.sleep(1.0)
                rows, ts = [], time.time()
                while time.time() - ts < a.avg:
                    d = mem.read_dbg()
                    if d["fault"] or not d["enabled"]:
                        raise RuntimeError(f"abort (fault or motor disabled): {d}")
                    if max(abs(d["ia"]), abs(d["ib"])) > 3:
                        raise RuntimeError(f"abort (current > 3 A at 0 V): {d}")
                    rows.append((d["ia"], d["ib"]))
            finally:
                cmd("ME0", 0.2)
            ia = [r[0] for r in rows]
            ib = [r[1] for r in rows]
            n = len(rows)
            return st.mean(ia), st.mean(ib), st.pstdev(ia) / n ** 0.5, n

        if mem.read_dbg()["magic"] == 0:
            raise RuntimeError("dbg.magic 0: wrong ELF or firmware not running")
        time.sleep(0.2)
        port.reset_input_buffer()
        cmd("ME0")
        for c in ["VO", "D0", "XF0", "DB0", "MC4", "MT0"]:
            cmd(c)
        t0 = time.time()
        try:
            with open(out, "w", newline="") as f:
                w = csv.writer(f)
                w.writerow(["pass", "t_s", "reading", "ia", "ib", "se_ia", "n", "xz_reply"])
                for k in range(a.passes):
                    for r in ["before", "after"]:
                        reply = ""
                        if r == "after":
                            reply = cmd("XZ", 3.0)
                            if "XZ: offsets recalibrated" not in reply:
                                raise RuntimeError(f"XZ refused or missing in this firmware: {reply!r}")
                            print(f"  {reply}", flush=True)
                        ia, ib, se, n = zero()
                        t = time.time() - t0
                        w.writerow([k, f"{t:.1f}", r, f"{ia:.5f}", f"{ib:.5f}", f"{se:.5f}", n, reply])
                        f.flush()
                        print(f"pass {k} t {t:6.1f} s {r:6s}: ia {ia * 1000:+7.1f} ib {ib * 1000:+7.1f} mA "
                              f"(+-{se * 1000:.1f} mA, n {n})", flush=True)
        finally:
            cmd("ME0", 0.4)
            for c in ["DB0.3", "MT2", "MC1", "M0"]:
                cmd(c)
    print("saved", out)


if __name__ == "__main__":
    main()
