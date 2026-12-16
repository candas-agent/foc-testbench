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

--reset (F103, firmware with XZR / XZ1): instead of the passes, how long the start-up error lasts and whether the ADC
self-calibration carries it (each reading as above, t from the MCU reset, the setup takes ~3.5 s):
  A (x2) reset (XZR), XZ as soon as the firmware answers (~4 s), zero reading;
  B      reset, zero reading (start-up error), XZ (~10 s), zero reading;
  C      XZ1 (ADC self-calibration + offsets), zero reading; XZ, zero reading; XZ1, zero reading.
--points 1,5,6,7,2,0 (build dt_f103_6427_cal_recalpt): the setup replays the calibration at point n (see XZP in bench.cpp; 1 right after the
library calibration, 2 before motor.init, 3 after motor.init, 4 end of the setup, 0 none) after the next reset.
--startup N: N x (reset, zero reading = start-up error of this build, XZ, zero reading), e.g. on the #84 builds
dt_f103_6427_cal_predelay / _swdelay (start-up calibration 5 s later; the firmware then answers ~8 s after the reset).
--xz-only (with --startup, #94): no zero reading, THE MOTOR IS NEVER ENABLED. The start-up error is the shift XZ prints
(start-up offsets minus offsets recalibrated with the board settled). For a board without its power supply (ESC1 on
the ST-Link USB only: real current 0, the gate driver is not powered), e.g.
  python tools/recal_test.py --env esc1_cal94_fix --elf <elf> --port COM8 --startup 10 --xz-only
--port COMx: commands on a serial port (ESC1: ST-Link virtual COM port) instead of RTT.
--samples (builds with BENCH_CALIB_SAMPLES, e.g. dt_f103_6427_cal_cs, esc1_cs): after each reset the 2000 raw
readings of the start-up calibration, after each XZ those of XZ, to <out>_samples.csv (tools/calib_samples.py), e.g.
  python tools/recal_test.py --env esc1_cs --elf <elf> --port COM8 --startup 10 --xz-only --samples
"""
import argparse
import csv
import datetime
import os
import re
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
    p.add_argument("--reset", action="store_true", help="reset plan A/B/C (see above) instead of the passes")
    p.add_argument("--startup", type=int, default=0,
                   help="N x (reset, start-up reading, XZ, reading): start-up error of the flashed build (F103, XZR)")
    p.add_argument("--points", help="e.g. 1,2,3,4,0: per point XZP<n> (build _recalpt: replay of the calibration at "
                   "point n of the setup after the next reset), reset, start-up reading, XZ, reading")
    p.add_argument("--xz-only", action="store_true",
                   help="with --startup: no zero reading (motor never enabled), start-up error = XZ shift")
    p.add_argument("--port", default="rtt", help="command port: rtt (default) or a serial port (ESC1: COM8)")
    p.add_argument("--samples", action="store_true",
                   help="save the raw readings of each calibration (start-up and XZ) to <out>_samples.csv")
    a = p.parse_args()
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), "recal_test.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)

    if a.xz_only and not a.startup:
        p.error("--xz-only goes with --startup N")
    st_ = {"mem": None, "port": None, "t_reset": None, "serial": None, "cal_seq": None, "step": ""}
    samples_out = None
    if a.samples:
        samples_out = open(os.path.splitext(out)[0] + "_samples.csv", "w", newline="")
        sw = csv.writer(samples_out)
        sw.writerow(["step", "capture", "seq", "source", "lsb_v", "gain_a", "gain_b", "dt_us", "k", "a", "b",
                     "vref", "vref_cal", "vref_cal_mv"])

    def capture(kind):
        """raw readings of the calibration that just ran (start-up after a reset, or XZ)"""
        if not a.samples:
            return
        c = st_["mem"].read_calib()
        if c["n"] == 0 or c["seq"] == st_["cal_seq"]:
            raise RuntimeError(f"no new calibration readings ({kind}): seq {c['seq']}, n {c['n']}")
        if c["source"] != (0 if kind == "start-up" else 1):
            raise RuntimeError(f"calibration readings from source {c['source']}, expected {kind}")
        st_["cal_seq"] = c["seq"]
        dt = (c["t_us"][1] - c["t_us"][0]) & 0xFFFFFFFF
        vr = c.get("vref", [""] * len(c["a"]))
        for k, (va, vb) in enumerate(zip(c["a"], c["b"])):
            sw.writerow([st_["step"], kind, c["seq"], c["source"], f"{c['lsb']:.9g}", f"{c['gain_a']:.6g}",
                         f"{c['gain_b']:.6g}", dt, k, va, vb, vr[k], c.get("vref_cal", ""), c.get("vref_cal_mv", "")])
        samples_out.flush()
        mpc = 1000 * c["lsb"]
        mean_a, mean_b = st.mean(c["a"]), st.mean(c["b"])
        print(f"  {kind} readings: n {c['n']} in {dt / 1e6:.2f} s, mean a {mean_a:.2f} b {mean_b:.2f} counts, "
              f"sd a {st.pstdev(c['a']) * mpc * abs(c['gain_a']):.0f} b {st.pstdev(c['b']) * mpc * abs(c['gain_b']):.0f} mA",
              flush=True)
        if c.get("vref"):
            v = [x for x in c["vref"] if x > 0]
            vdda = [c["vref_cal_mv"] * c["vref_cal"] / x for x in v]
            print(f"  {kind} VDDA (VREFINT): {st.mean(vdda):.1f} mV, sd {st.pstdev(vdda):.2f} mV, "
                  f"{len(c['vref']) - len(v)} failed reads", flush=True)
    if a.port.lower() != "rtt":
        import serial
        st_["serial"] = serial.Serial(a.port, 115200, timeout=0.1)

    def attach(wait_s=20.0):
        """(Re)attach to the board and its RTT, retrying while it boots (dbg.magic 0 until the setup is done)."""
        end = time.time() + wait_s
        while True:
            mem = BoardMemory(elf)
            try:
                mem.__enter__()
                break
            except Exception as e:
                try:
                    mem.__exit__(None, None, None)
                except Exception:
                    pass
                if time.time() > end:
                    raise RuntimeError(f"board not answering after {wait_s} s: {e}")
                time.sleep(0.2)
        st_["mem"], st_["port"] = mem, (st_["serial"] or RttPort(mem, timeout=0.1))
        st_["port"].reset_input_buffer()

    def cmd(c, t=0.3):
        port = st_["port"]
        port.write((c + "\n").encode())
        end, txt = time.time() + t, ""
        while time.time() < end:
            txt += port.read(4096).decode(errors="replace")
            time.sleep(0.02)
        return txt.strip().replace("\n", " | ")

    def setup_zero():
        cmd("ME0")
        if a.xz_only:
            return
        for c in ["VO", "D0", "XF0", "DB0", "MC4", "MT0"]:
            cmd(c)

    def zero():
        mem = st_["mem"]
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

    def reset():
        reply = cmd("XZR", 0.3)
        if "XZR: reset" not in reply:
            raise RuntimeError(f"XZR refused or missing in this firmware: {reply!r}")
        st_["t_reset"] = time.time()
        try:
            st_["mem"].__exit__(None, None, None)
        except Exception:
            pass
        time.sleep(0.3)
        attach()
        # dbg.magic is set before the end of the setup (a build may still be busy, e.g. _recalend): wait for a reply
        end = time.time() + 20.0
        while True:
            try:
                if "timeout" in cmd("X", 0.5):  # X alone prints the safety settings
                    break
            except TimeoutError:
                pass
            if time.time() > end:
                raise RuntimeError("firmware not answering commands 20 s after the reset")
            time.sleep(0.5)
        if st_["mem"].read_dbg()["magic"] == 0:
            raise RuntimeError("dbg.magic 0 after the reset: wrong ELF")
        print(f"reset: firmware answering after {time.time() - st_['t_reset']:.1f} s", flush=True)
        st_["cal_seq"] = None  # the counter restarts at the reset
        capture("start-up")
        setup_zero()

    def xz(c):
        reply = cmd(c, 3.0)
        if "XZ: offsets recalibrated" not in reply:
            raise RuntimeError(f"{c} refused or missing in this firmware: {reply!r}")
        print(f"  {reply}", flush=True)
        capture("XZ")
        return reply

    attach(5.0)
    if st_["mem"].read_dbg()["magic"] == 0:
        raise RuntimeError("dbg.magic 0: wrong ELF or firmware not running")
    if a.samples:
        st_["cal_seq"] = st_["mem"].read_calib()["seq"]
    setup_zero()
    t0 = time.time()
    try:
        with open(out, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["step", "t_s", "t_reset_s", "reading", "ia", "ib", "se_ia", "n", "reply"])

            def row(step, r, reply=""):
                ia, ib, se, n = zero()
                t = time.time() - t0
                tr = time.time() - st_["t_reset"] if st_["t_reset"] else float("nan")
                w.writerow([step, f"{t:.1f}", f"{tr:.1f}", r, f"{ia:.5f}", f"{ib:.5f}", f"{se:.5f}", n, reply])
                f.flush()
                print(f"{step:3s} t {t:6.1f} s (reset +{tr:5.1f} s) {r:12s}: ia {ia * 1000:+7.1f} ib {ib * 1000:+7.1f} mA "
                      f"(+-{se * 1000:.1f} mA, n {n})", flush=True)

            if a.points:
                try:
                    for pt in [int(x) for x in a.points.split(",")]:
                        reply = cmd(f"XZP{pt}", 0.5)
                        if f"XZP: replay point after the next reset {pt}" not in reply:
                            raise RuntimeError(f"XZP refused or missing in this firmware: {reply!r}")
                        reset()
                        row(f"P{pt}", "start-up")
                        row(f"P{pt}", "after XZ", xz("XZ"))
                finally:
                    cmd("XZP0", 0.5)
            elif a.startup and a.xz_only:
                for k in range(a.startup):
                    st_["step"] = f"S{k}"
                    reset()
                    reply = xz("XZ")
                    m = re.search(r"shifted \[A\]: a (\S+) b (\S+)", reply)
                    if not m:
                        raise RuntimeError(f"XZ reply not understood: {reply!r}")
                    # XZ shift = -(new - start-up offset) * gain: the start-up error is minus the shift
                    ea, eb = -float(m.group(1)), -float(m.group(2))
                    t = time.time() - t0
                    w.writerow([f"S{k}", f"{t:.1f}", f"{time.time() - st_['t_reset']:.1f}", "start-up (XZ shift)",
                                f"{ea:.5f}", f"{eb:.5f}", "", "", reply])
                    f.flush()
                    print(f"S{k:<2d} start-up error ia {ea * 1000:+7.1f} ib {eb * 1000:+7.1f} mA", flush=True)
            elif a.startup:
                for k in range(a.startup):
                    st_["step"] = f"S{k}"
                    reset()
                    row(f"S{k}", "start-up")
                    row(f"S{k}", "after XZ", xz("XZ"))
            elif a.reset:
                for k in range(2):
                    reset()
                    row(f"A{k}", "after XZ", xz("XZ"))
                reset()
                row("B", "start-up")
                row("B", "after XZ", xz("XZ"))
                row("C", "after XZ1", xz("XZ1"))
                row("C", "after XZ", xz("XZ"))
                row("C", "after XZ1", xz("XZ1"))
            else:
                for k in range(a.passes):
                    st_["step"] = f"{k}"
                    row(f"{k}", "before")
                    row(f"{k}", "after XZ", xz("XZ"))
    finally:
        try:
            cmd("ME0", 0.4)
            for c in ([] if a.xz_only else ["DB0.3", "MT2", "MC1", "M0"]):
                cmd(c)
        finally:
            st_["mem"].__exit__(None, None, None)
            if samples_out:
                samples_out.close()
    print("saved", out)


if __name__ == "__main__":
    main()
