#!/usr/bin/env python3
"""
Coast-down test: THE MOTOR MOVES (owner next to the bench, CLAUDE.md). The wheel is brought to a speed in velocity
mode (soft PI, current limit --imax), then the motor is disabled (ME0: all MOSFETs off, no current below the
rectification speed, ~46 rad/s on the hoverboard motor) and the wheel slows down on its own friction. The hall edges
time-stamped by the board (hall edge log, BoardMemory.read_hall_edges) give the angle against time; the fit of

    J dw/dt = -tc - B w    ->    theta(t) = w0 (1 - e^-bt) / b + a ((1 - e^-bt) / b^2 - t / b),  a = tc/J, b = B/J

gives tc/J and B/J without Kt nor the current measurement. With the dry friction tc from the steady iq
(charac_run.py friction, --tc), J = tc / a. On the virtual bench (F103 model, J 0.004, tc 0.12) the wheel stops in
~0.25 s from 10 rad/s (20 edges): a within +-10 % per coast and J within 3 % on 6 coasts per direction; b poorly
separated (short coast): --b fixes it (e.g. B / J from charac_run's B and a first J), a then within 1-2 %.

  python tools/coast_down.py --env dt_f103_6427 [--speeds 10,-10] [--repeat 5] [--tc 0.25] [--b 0.75]
  simulator: test_native/benchfw/simfw_f103 serve=5555, then BENCH_SIM=127.0.0.1:5555 python tools/coast_down.py ...

Safety: current limit lowered to --imax during the spin-up (restored at the end), heartbeat on (XH1), run timeout
and the board cuts kept, phase current and speed checked while driven, ME0 at the end and on any error.
Results: printed, edges to <out>.csv, fits to <out>.json.
"""
import argparse
import json
import math
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory  # noqa: E402
from charac_run import Bench  # noqa: E402


def fit(t, th, b_fixed=None):
    """least squares fit of theta(t) (see the docstring): linear in w0, a and a constant for a given b, grid on b"""
    best = None
    grid = [b_fixed] if b_fixed is not None else np.linspace(0.01, 5.0, 500)
    for b in grid:
        e = 1 - np.exp(-b * t)
        X = np.c_[e / b, e / b ** 2 - t / b, np.ones(len(t))]
        sol = np.linalg.lstsq(X, th, rcond=None)[0]
        r = float(np.sum((X @ sol - th) ** 2))
        if best is None or r < best[0]:
            best = (r, sol[0], sol[1], b)
    r, w0, a, b = best
    return dict(w0=float(w0), a=float(a), b=float(b), rms_deg=math.degrees(math.sqrt(r / len(t))))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="dt_f103_6427")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--pp", type=int, default=15, help="pole pairs (6 x pp hall edges per turn)")
    p.add_argument("--speeds", default="10,-10", help="start speeds [rad/s], comma separated (VELOCITY_LIMIT 10 in the firmware)")
    p.add_argument("--repeat", type=int, default=5)
    p.add_argument("--spinup", type=float, default=3.0, help="time at the speed before ME0 [s]")
    p.add_argument("--imax", type=float, default=1.5, help="current limit during the spin-up [A], at most 2")
    p.add_argument("--vmax", type=float, default=20.0, help="abort above this speed [rad/s]")
    p.add_argument("--pi", default="0.2/0.3", help="velocity PI P/I during the spin-up (restored after)")
    p.add_argument("--setup", default="", help="bench commands before the runs, comma separated (e.g. ST1)")
    p.add_argument("--tc", type=float, help="dry friction [Nm] (charac_run friction) -> J = tc / (tc/J)")
    p.add_argument("--b", type=float, help="fix B/J [1/s] in the fit (default: fitted)")
    p.add_argument("--out", default="coast_down")
    a = p.parse_args()
    if a.imax > 2.0:
        sys.exit("--imax above 2 A: ask first (CLAUDE.md)")
    speeds = [float(s) for s in a.speeds.split(",") if s]
    if any(abs(s) > 15 for s in speeds) or max(abs(s) for s in speeds) >= a.vmax:
        sys.exit("speeds above 15 rad/s (the board overspeed cut) or above --vmax")
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    step = 2 * math.pi / (6 * a.pp)  # mechanical angle of one hall edge
    rows, res = [], []
    with BoardMemory(elf) as mem:
        b = Bench(mem, a.imax)
        time.sleep(0.2)
        b.port.reset_input_buffer()
        lc0 = b.value("MLC", r"curr: (-?[\d.]+)")
        p0, i0 = b.value("MVP", r"P: (-?[\d.]+)"), b.value("MVI", r"I: (-?[\d.]+)")
        vp, vi = a.pi.split("/")
        err = None
        try:
            if not lc0 == lc0:
                raise RuntimeError("current limit not read")
            for c in ["ME0", f"MLC{min(a.imax, lc0):.3f}", "XH1", f"MVP{vp}", f"MVI{vi}", "MT2", "MC1", "M0"] + \
                    [c for c in a.setup.split(",") if c]:
                b.cmd(c, 0.1)
            for k in range(a.repeat):
                for v in speeds:
                    b.standstill()
                    b.cmd(f"M{v:g}", 0.05)
                    b.cmd("ME1", 0.05)
                    b.wait(a.spinup, vmax=a.vmax)
                    mem.read_hall_edges()  # drop the driven edges
                    b.cmd("ME0", 0.02)
                    t_off = time.time()
                    edges, still = [], time.time()
                    while time.time() - still < 0.5 and time.time() - t_off < 5:
                        new = mem.read_hall_edges()
                        if new:
                            edges += new
                            still = time.time()
                        b.ping()
                        time.sleep(0.01)
                    b.cmd("M0", 0.05)
                    if len(edges) < 6:
                        print(f"{v:+5.1f} rad/s #{k + 1}: {len(edges)} edges, no fit")
                        continue
                    t = np.array([e[0] for e in edges], float)
                    t = (t - t[0]) % 2 ** 32 * 1e-6  # board micros(), wraps
                    cnt = np.array([e[1] for e in edges], float)
                    th = np.abs(cnt - cnt[0]) * step
                    # keep the monotonic part (the last edges can rock back and forth on one edge)
                    mono = np.r_[True, np.diff(th) > 0]
                    keep = np.cumprod(mono).astype(bool)
                    r = fit(t[keep], th[keep], a.b)
                    r.update(speed=v, run=k + 1, edges=int(keep.sum()), t_stop=float(t[keep][-1]))
                    if a.tc:
                        r["J"] = a.tc / r["a"] if r["a"] > 0 else float("nan")
                    res.append(r)
                    rows += [(v, k + 1, ti, ci) for ti, ci in zip(t, cnt)]
                    print(f"{v:+5.1f} rad/s #{k + 1}: {r['edges']} edges, stop {r['t_stop']:.2f} s, w0 {r['w0']:.2f}, "
                          f"tc/J {r['a']:.1f}, B/J {r['b']:.2f}, rms {r['rms_deg']:.2f} deg"
                          + (f", J {r['J']:.5f}" if "J" in r else ""), flush=True)
        except RuntimeError as e:   # abort (board fault, current, speed): keep the coasts already fitted
            err = e
            print(f"ABORT: {e}", flush=True)
        finally:
            b.cmd("ME0", 0.2)
            b.cmd("M0")
            if lc0 == lc0:
                b.cmd(f"MLC{lc0:.3f}")
            if p0 == p0:
                b.cmd(f"MVP{p0}")
            if i0 == i0:
                b.cmd(f"MVI{i0}")
            b.cmd("XH0")
    for sgn, name in ((1, "forward"), (-1, "backward")):
        s = [r for r in res if r["speed"] * sgn > 0]
        if s:
            av = np.array([r["a"] for r in s])
            line = f"{name}: tc/J {av.mean():.1f} (sd {av.std():.1f}, n {len(s)})"
            if a.tc:
                line += f", J {a.tc / av.mean():.5f}"
            print(line)
    with open(a.out + ".csv", "w") as f:
        f.write("speed,run,t_s,hall_count\n")
        f.writelines(f"{v:g},{k},{ti:.6f},{ci:.0f}\n" for v, k, ti, ci in rows)
    with open(a.out + ".json", "w") as f:
        json.dump(dict(args=vars(a), runs=res), f, indent=1)
    print(f"results: {a.out}.json, edges: {a.out}.csv")
    if err:
        sys.exit(1)


if __name__ == "__main__":
    main()
