#!/usr/bin/env python3
"""
Current sense offset drift after a cold start: mean measured currents every --period seconds for --minutes.

Two readings, chosen with --mode:
  off   (default, the motor is never enabled): driver disabled, MOSFETs off. With R_ds_on sensing the reading is not
        0 A there (~-11 A on the F103 board), only its change over time matters: drift of the amplifier, ADC and
        reference, without the MOSFETs. If the reading is stuck at the same value to the last digit, the amplifier
        is saturated and this mode says nothing.
  zero  THE MOTOR IS ENABLED at 0 V in open loop (DB0, MC4, MT0, as offset_trim.py) for ~3 s per point, then ME0:
        real current 0, the mean measured current is the offset error (total drift, MOSFETs included).
  both  off then zero at each point.

Cold start: board unpowered and cold (> 30 min off), start the tool first (it waits for the board), then power
the board: t = 0 is the first read, ~3-5 s after power-on (1 s delay + 2 s offset calibration in the firmware).
The offsets are not touched (no XO): the tool only reads.

  python tools/offset_drift.py --env combo_f103 [--mode off|zero|both] [--minutes 15] [--period 20] [--out f.csv]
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


def connect(elf, wait_s):
    """Wait for the board (unpowered at start): retry the attach until dbg answers."""
    end = time.time() + wait_s
    while True:
        mem = BoardMemory(elf)
        try:
            return mem.__enter__()
        except Exception as e:  # probe busy, target unpowered, firmware not running yet
            try:
                mem.__exit__(None, None, None)
            except Exception:
                pass
            if time.time() > end:
                raise RuntimeError(f"board not found after {wait_s} s: {e}")
            time.sleep(0.5)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="combo_f103")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--mode", choices=["off", "zero", "both"], default="off")
    p.add_argument("--minutes", type=float, default=15.0)
    p.add_argument("--period", type=float, default=20.0, help="[s] between points (>= 5)")
    p.add_argument("--avg", type=float, default=4.0, help="[s] averaging time per reading")
    p.add_argument("--wait", type=float, default=600.0, help="[s] max wait for the board at start")
    p.add_argument("--out", help="CSV (default data/<today>/offset_drift_<mode>.csv)")
    a = p.parse_args()
    a.period = max(a.period, 5.0)
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), f"offset_drift_{a.mode}.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)

    print(f"waiting for the board ({elf}) ...", flush=True)
    mem = connect(elf, a.wait)
    t0 = time.time()
    print("board found: t = 0", flush=True)
    try:
        port = RttPort(mem, timeout=0.1)

        def cmd(c, t=0.3):
            port.write((c + "\n").encode())
            end, txt = time.time() + t, ""
            while time.time() < end:
                txt += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            return txt.strip().replace("\n", " | ")

        def measure(enabled):
            rows, ts = [], time.time()
            while time.time() - ts < a.avg:
                d = mem.read_dbg()
                if d["fault"] or bool(d["enabled"]) != enabled:
                    raise RuntimeError(f"abort (fault or enable state): {d}")
                if enabled and max(abs(d["ia"]), abs(d["ib"])) > 3:
                    raise RuntimeError(f"abort (current > 3 A at 0 V): {d}")
                rows.append((d["ia"], d["ib"]))
            ia = [r[0] for r in rows]
            ib = [r[1] for r in rows]
            return st.mean(ia), st.mean(ib), st.pstdev(ia), len(rows)

        time.sleep(0.2)
        port.reset_input_buffer()
        cmd("ME0")
        if a.mode != "off":
            for c in ["VO", "D0", "XF0", "DB0", "MC4", "MT0"]:
                cmd(c)
        first = {}
        with open(out, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["t_s", "reading", "ia", "ib", "ic", "sd_ia", "n", "dia", "dib"])
            k = 0
            while time.time() - t0 < a.minutes * 60:
                t_pt = t0 + k * a.period
                while time.time() < t_pt:
                    time.sleep(0.05)
                readings = ["off", "zero"] if a.mode == "both" else [a.mode]
                for r in readings:
                    if r == "zero":
                        cmd("ME1", 0.1)
                        try:
                            time.sleep(1.0)
                            ia, ib, sd, n = measure(True)
                        finally:
                            cmd("ME0", 0.2)
                    else:
                        ia, ib, sd, n = measure(False)
                    t = time.time() - t0
                    f0 = first.setdefault(r, (ia, ib))
                    dia, dib = ia - f0[0], ib - f0[1]
                    w.writerow([f"{t:.1f}", r, f"{ia:.5f}", f"{ib:.5f}", f"{-ia - ib:.5f}", f"{sd:.4f}", n,
                                f"{dia:+.5f}", f"{dib:+.5f}"])
                    f.flush()
                    print(f"t {t:6.1f} s {r:4s}: ia {ia:+.4f} ib {ib:+.4f} ic {-ia - ib:+.4f} A "
                          f"(+-{sd / n ** 0.5 * 1000:.1f} mA, n {n})  change ia {dia:+.4f} ib {dib:+.4f}", flush=True)
                k += 1
    finally:
        try:
            cmd("ME0", 0.4)
            if a.mode != "off":
                for c in ["DB0.3", "MT2", "MC1", "M0"]:
                    cmd(c)
        finally:
            mem.__exit__(None, None, None)
    print("saved", out)


if __name__ == "__main__":
    main()
