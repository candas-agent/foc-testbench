#!/usr/bin/env python3
"""
Current sense zero over the 12 s after the library start-up calibration (#84), build dt_f103_6427_cal_zerotrace.

The firmware records, right after currentSense.init(), 120 chunks of 100 reads 1 ms apart with the driver at 50 % (0 V,
no current: the same state as the library calibration) and stores for each chunk the reading [A] it would give with the
library offsets (zt_a, zt_b). A flat trace at ~0 means the library calibration was right; a trace that ends at -30 mA
means the zero moved after it. The motor is never enabled (the driver switches at 0 V inside the setup, as at every
boot): the tool sends ME0 and XZR (reset, motor disabled) only.

--quiet S: no SWD access for S seconds after the reset (default 18: start-up ~3 s + trace 12 s without probe activity);
--quiet 0: the tool keeps reconnecting during the trace (as recal_test.py after XZR), to see whether the probe matters.

  python tools/zero_trace.py --elf <flashed elf> [--quiet 18] [--runs 1] [--out f.csv]
"""
import argparse
import csv
import datetime
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort, elf_symbols  # noqa: E402

ZT_MAGIC = 0x2E7A0001


def attach(elf, wait_s):
    end = time.time() + wait_s
    while True:
        mem = BoardMemory(elf)
        try:
            mem.__enter__()
            return mem
        except Exception as e:
            try:
                mem.__exit__(None, None, None)
            except Exception:
                pass
            if time.time() > end:
                raise RuntimeError(f"board not answering after {wait_s} s: {e}")
            time.sleep(0.2)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--quiet", type=float, default=18.0, help="[s] without SWD access after the reset")
    p.add_argument("--runs", type=int, default=1)
    p.add_argument("--out", help="CSV (default data/<today>/zero_trace.csv)")
    a = p.parse_args()
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), "zero_trace.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    sym = elf_symbols(a.elf, ["zt_a", "zt_b", "zt_magic"])
    n = sym["zt_a"][1] // 4

    with open(out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["run", "quiet_s", "chunk", "t_s", "ia_mA", "ib_mA"])
        for run in range(a.runs):
            mem = attach(a.elf, 30.0)  # the setup of this build takes ~15 s (dbg.magic 0 meanwhile)
            port = RttPort(mem, timeout=0.1)
            port.reset_input_buffer()
            port.write(b"ME0\n")
            time.sleep(0.3)
            d = mem.read_dbg()
            if d["enabled"] or d["fault"]:
                raise RuntimeError(f"motor not disabled: {d}")
            port.write(b"X\n")  # check that the firmware answers commands before sending XZR
            end, txt = time.time() + 1.0, ""
            while time.time() < end and "timeout" not in txt:
                txt += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            if "timeout" not in txt:
                raise RuntimeError(f"firmware not answering commands: {txt!r}")
            mem._write(sym["zt_magic"][0], struct.pack("<I", 0))  # stays 0 if the reset does not happen
            port.write(b"XZR\n")
            t_reset = time.time()
            # the reply may be lost in the reset: no check here, zt_magic (cleared at boot) tells whether it restarted
            time.sleep(0.3)
            try:
                mem.__exit__(None, None, None)
            except Exception:
                pass
            if a.quiet > 0:
                time.sleep(max(0.0, a.quiet - (time.time() - t_reset)))
            mem = attach(a.elf, 30.0)
            try:
                end = time.time() + 20
                while struct.unpack("<I", mem._read(sym["zt_magic"][0], 4))[0] != ZT_MAGIC:
                    if time.time() > end:
                        raise RuntimeError("trace not complete 20 s after attaching")
                    time.sleep(0.5)
                za = struct.unpack(f"<{n}f", mem._read(sym["zt_a"][0], 4 * n))
                zb = struct.unpack(f"<{n}f", mem._read(sym["zt_b"][0], 4 * n))
            finally:
                mem.__exit__(None, None, None)
            print(f"run {run} (quiet {a.quiet:.0f} s after the reset): reading with the library offsets [mA], "
                  f"t = end of the 100 ms chunk after the library calibration", flush=True)
            for k in range(n):
                w.writerow([run, a.quiet, k, f"{(k + 1) * 0.1:.1f}", f"{za[k] * 1000:.2f}", f"{zb[k] * 1000:.2f}"])
            f.flush()
            # 0.5 s means for the printout
            for k in range(0, n, 5):
                ma = sum(za[k:k + 5]) / len(za[k:k + 5]) * 1000
                mb = sum(zb[k:k + 5]) / len(zb[k:k + 5]) * 1000
                print(f"  t {k * 0.1:4.1f}-{(k + 5) * 0.1:4.1f} s: ia {ma:+7.1f} ib {mb:+7.1f} mA", flush=True)
    print("saved", out)


if __name__ == "__main__":
    main()
