#!/usr/bin/env python3
"""Averaging test of the F103 current readings (Candas1/simplefoc-work#106). Logic only: motor DISABLED.

Firmware: env dt_f103_6427_cal_burst (adcBurst in bench.cpp). The tool writes burst_arm over SWD; the board, if the
motor is disabled, stores the injected data of 600 consecutive conversions (one per PWM period, ~30 ms at 20 kHz):
ranks 1-4 = phase A, phase B, and the other motor's amps PC3 / PC0 (env _xadc ranks). No SWD access while it records.

Per channel: sd of single readings, sd of the means of N consecutive conversions (N = 2, 4, 5, 8, 10, 16) and the
ratio to the ideal sd / sqrt(N) (1.0 = independent noise, averaging works fully; higher = slow / correlated noise).
Robust sd (1.4826 * MAD) also given: rare spikes inflate the plain sd.

  python tools/adc_burst.py --elf <flashed elf> [--runs 3] [--tag name]
"""
import argparse
import datetime
import json
import os
import struct
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, elf_symbols  # noqa: E402

MAGIC = 0x5C0A0001
BURST_N = 600
NAMES = ("A", "B", "x1_PC3", "x2_PC0")


def rsd(x):
    return float(1.4826 * np.median(np.abs(x - np.median(x))))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--runs", type=int, default=3)
    p.add_argument("--tag", default="burst")
    p.add_argument("--names", default=",".join(NAMES),
                   help="labels of ranks 1-4 (env _gnd: A,B,x1_PA2,x2_PA3)")
    a = p.parse_args()
    names = a.names.split(",")
    outdir = os.path.join("data", datetime.date.today().isoformat())
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, "adc_burst_%s_%s" % (a.tag, time.strftime("%H%M%S")))
    sym = elf_symbols(a.elf, ["burst_buf", "burst_arm", "burst_count", "burst_magic", "burst_timeouts"])
    runs = []
    with BoardMemory(a.elf) as mem:
        u32 = lambda n: struct.unpack("<I", bytes(mem._read(sym[n][0], 4)))[0]  # noqa: E731
        w32 = lambda n, x: mem._write(sym[n][0], struct.pack("<I", x))  # noqa: E731
        for r in range(a.runs):
            d = mem.read_dbg()
            if not d["magic"]:
                raise RuntimeError("dbg.magic 0: wrong ELF or firmware not running")
            if d["enabled"]:
                raise RuntimeError("motor enabled: refusing (send ME0 first)")
            w32("burst_magic", 0)
            w32("burst_arm", 1)
            time.sleep(0.5)  # ~30 ms of recording, no SWD access meanwhile
            if u32("burst_magic") != MAGIC:
                raise RuntimeError("no burst_magic (count %d, timeouts %d)" % (u32("burst_count"), u32("burst_timeouts")))
            raw = bytes(mem._read(sym["burst_buf"][0], BURST_N * 8))
            runs.append(np.frombuffer(raw, dtype="<u2").reshape(BURST_N, 4).astype(float))
    res = {"elf": a.elf, "runs": []}
    for k, buf in enumerate(runs):
        rr = {}
        for c, nm in enumerate(names):
            x = buf[:, c]
            s1 = float(np.std(x))
            e = {"mean_lsb": float(np.mean(x)), "sd_lsb": s1, "rsd_lsb": rsd(x), "min": int(x.min()), "max": int(x.max()),
                 "zero_frac": float(np.mean(x == 0)), "avg": {}}
            for n in (2, 4, 5, 8, 10, 16):
                m = x[:BURST_N // n * n].reshape(-1, n).mean(axis=1)
                e["avg"][str(n)] = {"sd_lsb": float(np.std(m)), "rsd_lsb": rsd(m),
                                    "ratio_to_ideal": float(np.std(m) * np.sqrt(n) / s1) if s1 > 0 else 0.0}
            rr[nm] = e
        res["runs"].append(rr)
    np.save(base + ".npy", np.stack(runs))
    with open(base + ".json", "w") as f:
        json.dump(res, f, indent=1)
    print("%-7s %5s | %6s %6s | %6s %6s %6s (ratio to ideal at 10)" % ("chan", "run", "sd1", "rsd1", "sd10", "rsd10", "ratio"))
    for k, rr in enumerate(res["runs"]):
        for nm in names:
            e = rr[nm]
            t = e["avg"]["10"]
            print("%-7s %5d | %6.2f %6.2f | %6.2f %6.2f %6.2f%s" % (nm, k + 1, e["sd_lsb"], e["rsd_lsb"], t["sd_lsb"],
                  t["rsd_lsb"], t["ratio_to_ideal"], "  (stuck)" if e["max"] >= 4095 and e["sd_lsb"] < 1 else
                  "  (%.0f %% at 0: clipped, sd too low)" % (100 * e["zero_frac"]) if e["zero_frac"] > 0.02 else ""))
    print("files:", base + ".{npy,json}")


if __name__ == "__main__":
    main()
