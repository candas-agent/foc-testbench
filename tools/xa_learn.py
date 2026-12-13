#!/usr/bin/env python3
"""
Running offset learning (XA source 1, SV5 observer) with the wheel turning, Candas1/simplefoc-work#67 step 5. ⚡

THE MOTOR TURNS: velocity mode at --target rad/s (default 2), soft PI, dead-time compensation, measured hall table
(ST1) and SV5. The learning runs in --runs runs of --run-s seconds (ME1 ... ME0, default 3 x 22 s: the bench run
timeout is 30 s), then XA prints the shift found and XA0 stops the tracking (the shift stays applied until a reset).
Main supply on (26 V), owner present (CLAUDE.md).

During each run the tool reads dbg and aborts (ME0) on a fault, on |iq| above --imax or on a speed above 3 x the
target. Abort: phase current above --imax (1.5 A, under the 4 A firmware cut), or |iq| above it after 0.5 s in
closed loop (dbg iq is stale in open loop). It prints per run the mean / sd of the measured iq and velocity: the iq sd while turning, compared with the
0 V noise (--zero, ~2 s at 0 V before the learning, as adc_noise.py), says how much of the running iq sd the white
sense noise explains (virtual bench model: 0.085 A noise gives iq sd ~0.07 A at 2 rad/s, the board gave ~0.15 A).

  python tools/xa_learn.py --env combo_f103 [--target 2] [--pi 0.2/0.3/0.01] [--dt 0.38] [--runs 3] [--run-s 22]
                           [--zero] [--keep] [--out f.csv]
  # second pass, same session, PI 0.4 / 1: the shift found should not move much (source 1 does not depend on the PI)
  python tools/xa_learn.py --env combo_f103 --pi 0.4/1/0.01

--keep leaves the tracking on at the end (XA not stopped), for the +-1 rad/s campaign with the tracking active
(#67 step 8). Commands are limited to 20 characters (docs/pitfalls.md).
Virtual bench: BENCH_SIM=127.0.0.1:5556 with `simfw_f103_combo serve=5556` (test_native/benchfw).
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

XA_RE = re.compile(r"shifted so far \[A\]: a (-?[\d.]+) b (-?[\d.]+)")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="combo_f103")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--target", type=float, default=2.0, help="[rad/s] learning speed (sign = direction)")
    p.add_argument("--pi", default="0.2/0.3/0.01", help="velocity PI P/I/Tf")
    p.add_argument("--dt", type=float, default=0.38, help="[V] dead-time compensation (D), 0 = off")
    p.add_argument("--tau", type=float, default=20.0, help="[s] XA time constant")
    p.add_argument("--runs", type=int, default=3)
    p.add_argument("--run-s", type=float, default=22.0, help="[s] per run (< 30 s run timeout)")
    p.add_argument("--settle", type=float, default=2.0, help="[s] excluded from the statistics of each run")
    p.add_argument("--imax", type=float, default=1.5, help="[A] abort above this phase current (any time) or |iq| (closed loop, after 0.5 s)")
    p.add_argument("--zero", action="store_true", help="also read the 0 V noise first (motor enabled at 0 V, 2 s)")
    p.add_argument("--keep", action="store_true", help="leave the tracking on at the end (no XA0)")
    p.add_argument("--out", help="CSV (default data/<today>/xa_learn.csv, appended)")
    a = p.parse_args()
    if not 0 < a.run_s <= 25:
        sys.exit("--run-s must be in (0, 25] s: the bench run timeout is 30 s")
    if abs(a.target) > 5:
        sys.exit("--target above 5 rad/s: not a learning speed of this protocol")
    kp, ki, tf = a.pi.split("/")
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), "xa_learn.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)

    with BoardMemory(elf) as mem:
        port = RttPort(mem, timeout=0.1)

        def cmd(c, t=0.3):
            if len(c) > 20:
                raise ValueError(f"{c!r}: more than 20 characters, the Commander ignores it")
            port.write((c + "\n").encode())
            end, txt = time.time() + t, ""
            while time.time() < end:
                txt += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            return txt.strip()

        def xa_shift(c="XA"):
            ans = cmd(c, 0.5)
            m = XA_RE.search(ans)
            if not m:
                raise RuntimeError(f"no XA answer to {c}: {ans!r} (firmware without XA source 1?)")
            return float(m.group(1)), float(m.group(2))

        def read_run(dur, closed=True):
            rows, ts, hist = [], time.time(), []
            try:
                return _read_run(dur, closed, rows, ts, hist)
            except RuntimeError:
                # last reads before the abort: time since ME1, hall state / count, velocity, iq, phase currents
                print("last reads (t since ME1 [s], hall, count, velocity, iq, ia, ib):")
                for h in hist[-40:]:
                    print(f"  {h[0]:7.3f} {h[1]} {h[2]:6d} {h[3]:+7.2f} {h[4]:+6.2f} {h[5]:+6.2f} {h[6]:+6.2f}")
                raise

        def _read_run(dur, closed, rows, ts, hist):
            while time.time() - ts < dur:
                d = mem.read_dbg()
                hist.append((time.time() - ts + 0.1, d["hall"], d["hall_count"], d["velocity"], d["iq"], d["ia"], d["ib"]))
                del hist[:-40]
                if d["fault"] or not d["enabled"]:
                    raise RuntimeError(f"abort (fault or motor disabled): fault {d['fault']} enabled {d['enabled']}")
                # phase currents: measured every loop, also in open loop. dbg.iq (motor.current.q) is only updated by
                # loopFOC in closed loop: in the 0 V open loop part it keeps a stale value (seen: -4.06 A on the board)
                iph = max(abs(d["ia"]), abs(d["ib"]), abs(d["ic"]))
                if iph > a.imax:
                    raise RuntimeError(f"abort {time.time() - ts + 0.1:.2f} s after ME1 (phase current {iph:.2f} A > {a.imax} A): {d}")
                if closed and time.time() - ts > 0.5 and abs(d["iq"]) > a.imax:
                    raise RuntimeError(f"abort {time.time() - ts + 0.1:.2f} s after ME1 (|iq| {d['iq']:.2f} A > {a.imax} A): {d}")
                if abs(d["velocity"]) > 3 * abs(a.target) + 1:
                    raise RuntimeError(f"abort {time.time() - ts + 0.1:.2f} s after ME1 (velocity {d['velocity']:.2f} rad/s): {d}")
                rows.append((time.time() - ts, d["iq"], d["velocity"], d["ia"], d["ib"]))
            return rows

        time.sleep(0.2)
        port.reset_input_buffer()
        cmd("ME0")
        start = xa_shift()
        print(f"shift before [A]: a {start[0]:+.4f} b {start[1]:+.4f}")
        results = []
        try:
            if a.zero:
                for c in ["VO", "D0", "XF0", "DB0", "MC4", "MT0", "ME1"]:
                    cmd(c, 0.1)
                time.sleep(1.0)
                z = read_run(2.0, closed=False)
                cmd("ME0", 0.2)
                sa, sb = st.pstdev([r[3] for r in z]), st.pstdev([r[4] for r in z])
                print(f"0 V noise: sd ia {sa * 1000:.0f} mA, ib {sb * 1000:.0f} mA (n {len(z)})")
                results.append(("zero", 0, 0, 0, sa, sb, len(z)))
                for c in ["DB0.3", "MT2", "MC1", "M0"]:
                    cmd(c)
            setup = ["VO", f"MVP{kp}", f"MVI{ki}", f"MVF{tf}", "MLC2", "MT2", "XF0", "DM0", f"D{a.dt:g}", "DT0.2",
                     "ST1", "SV5", "MC1", f"M{a.target:g}", f"XA{a.tau:g},1"]
            for c in setup:
                cmd(c)
            for k in range(a.runs):
                cmd("ME1", 0.1)
                try:
                    rows = [r for r in read_run(a.run_s) if r[0] > a.settle]
                finally:
                    cmd("ME0", 0.3)
                iq = [r[1] for r in rows]
                v = [r[2] for r in rows]
                sh = xa_shift()
                print(f"run {k + 1}/{a.runs}: iq {st.mean(iq):+.3f} sd {st.pstdev(iq):.3f} A, velocity "
                      f"{st.mean(v):+.2f} sd {st.pstdev(v):.2f} rad/s (n {len(rows)}); shift a {sh[0]:+.4f} "
                      f"b {sh[1]:+.4f} A", flush=True)
                results.append((f"run{k + 1}", st.mean(iq), st.pstdev(iq), st.mean(v), sh[0], sh[1], len(rows)))
                time.sleep(1.0)
            end = xa_shift()
            print(f"shift after [A]: a {end[0]:+.4f} b {end[1]:+.4f}; this pass: a {end[0] - start[0]:+.4f} "
                  f"b {end[1] - start[1]:+.4f}")
        finally:
            try:
                cmd("ME0", 0.4)
                if not a.keep:
                    cmd("XA0")
                cmd("M0")
            except Exception as e:
                print("restore failed (ME0 by hand):", e)
    new = not os.path.exists(out)
    with open(out, "a", newline="") as f:
        w = csv.writer(f)
        if new:
            w.writerow(["time", "target", "pi", "dt", "row", "iq_mean_or_0", "iq_sd_or_0", "v_mean_or_0",
                        "shift_a_or_sd_ia", "shift_b_or_sd_ib", "n"])
        now = datetime.datetime.now().isoformat(timespec="seconds")
        for r in results:
            w.writerow([now, a.target, a.pi, a.dt, r[0]] + [f"{x:.5f}" for x in r[1:6]] + [r[6]])
    print("saved", out)


if __name__ == "__main__":
    main()
