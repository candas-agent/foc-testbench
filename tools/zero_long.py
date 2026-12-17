#!/usr/bin/env python3
"""
Long trace of the current sense zero (Candas1/simplefoc-work#84): does the slow wander of the offsets (+-6-10 mA from
one 2 s calibration to the next on the ESC1) jump between discrete levels (burst / "popcorn" noise of an amplifier)
or drift continuously?

ESC1 (or any build with BENCH_CALIB_SAMPLES, e.g. esc1_cs): XZ back to back for --minutes. Each XZ replays the offset
calibration (motor disabled, driver enabled at 50 %) and leaves its 2000 raw readings (1 ms apart, ADC counts,
phases A and B) in cal_buf; they are read through the probe and appended to <out>. Between two XZ there is a gap of
~0.5 s (reply + probe read). MOTOR NEVER ENABLED: run it with the main supply off (ESC1 on the ST-Link USB only,
Vbus read ~3.5-4.3 V at boot), then no current can flow.

Output: the format of recal_test.py --samples (tools/calib_samples.py reads it), plus t_host_s (host time of the
XZ reply from the start) and t0_us (MCU micros() at the first reading of the capture).
Analysis: tools/zero_long_plot.py.

F103 (env dt_f103_6427_cal_cs, BENCH_PROBE set): --port rtt.

  python tools/zero_long.py --elf <esc1_cs elf> [--port COM8 | rtt] [--minutes 10] [--out data/<day>/zero_long_esc1.csv]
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
    p.add_argument("--elf", required=True)
    p.add_argument("--port", default="COM8", help="ESC1: its serial port (ST-Link virtual COM port); F103: rtt")
    p.add_argument("--minutes", type=float, default=10.0)
    p.add_argument("--out", default=os.path.join("data", datetime.date.today().isoformat(), "zero_long_esc1.csv"))
    a = p.parse_args()
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)

    def xz():
        port.reset_input_buffer()
        port.write(b"XZ\n")
        end, txt = time.time() + 5.0, ""
        while time.time() < end:
            txt += port.read(4096).decode(errors="replace")
            if "XZ: offsets recalibrated" in txt and txt.endswith("\n"):
                return txt.strip().replace("\n", " | ")
        raise RuntimeError(f"XZ refused or no reply: {txt!r}")

    with BoardMemory(a.elf) as mem:
        if a.port.lower() == "rtt":
            port = RttPort(mem, timeout=0.05)
        else:
            import serial
            port = serial.Serial(a.port, 115200, timeout=0.05)
        if not mem.has_calib():
            raise RuntimeError("no cal_buf in this ELF: flash esc1_cs")
        d = mem.read_dbg()
        if d["magic"] == 0:
            raise RuntimeError("dbg.magic 0: wrong ELF or firmware not running")
        if d["enabled"]:
            raise RuntimeError("motor enabled: stop (ME0) first")
        print(f"Vbus read at boot {d['vbus']:.2f} V", flush=True)
        port.write(b"ME0\n")
        time.sleep(0.3)
        seq = mem.read_calib()["seq"]
        t0, k = time.time(), 0
        with open(a.out, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["step", "capture", "seq", "source", "lsb_v", "gain_a", "gain_b", "dt_us", "k", "a", "b",
                        "vref", "vref_cal", "vref_cal_mv", "t_host_s", "t0_us"])
            while time.time() - t0 < a.minutes * 60:
                xz()
                th = time.time() - t0
                c = mem.read_calib()
                if c["seq"] == seq or c["source"] != 1:
                    raise RuntimeError(f"no new XZ readings (seq {c['seq']}, source {c['source']})")
                seq = c["seq"]
                dt = (c["t_us"][1] - c["t_us"][0]) & 0xFFFFFFFF
                vr = c.get("vref", [""] * len(c["a"]))
                for i, (va, vb) in enumerate(zip(c["a"], c["b"])):
                    w.writerow([f"Z{k}", "trace", c["seq"], 1, f"{c['lsb']:.9g}", f"{c['gain_a']:.6g}",
                                f"{c['gain_b']:.6g}", dt, i, va, vb, vr[i], c.get("vref_cal", ""),
                                c.get("vref_cal_mv", ""), f"{th:.3f}", c["t_us"][0]])
                f.flush()
                if k % 10 == 0:
                    print(f"t {th:6.1f} s XZ {k}: mean a {st.mean(c['a']):.2f} b {st.mean(c['b']):.2f} counts",
                          flush=True)
                k += 1
        port.write(b"ME0\n")
    print(f"{k} captures, saved {a.out}")


if __name__ == "__main__":
    main()
