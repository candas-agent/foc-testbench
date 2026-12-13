#!/usr/bin/env python3
"""
Characterisation routines on the board (RTT + dbg reads), checked first on the board model (test_native/benchfw
charac_new.py). THE MOTOR MOVES: only with the owner next to the bench (CLAUDE.md).

  deadtime  static voltage vector, 6 angles x 2 directions, 6 amplitudes up to --imax per phase (max 2 A): fit
            u_ab = R i_ab + Clarke(g(ia), g(ib), g(ic)), g the dead-time loss of one phase with a finite commutation
            (Ud (1 - i0 / 2|i|) above i0, linear below) -> R, Ud (plateau, the D value), i0 (knee). The library's
            linear ramp gets DT = 2.2 x i0 (the knee itself over-compensates at low current: the observer integrates
            the excess, test_native/benchfw/obs_floor.py, 2026-12-10).
            The rotor aligns on each vector (it turns by up to half an electrical turn).
  fluxzero  closed loop velocity at +-3, 6, 9 rad/s: slopes of ud and uq over the electrical speed -> flux (KV, Kt)
            and the sensor zero error; suggested MSE value (applied with --apply).
  friction  breakaway current (slow torque ramp, information), then velocity mode at +-2, 4, 6, 8 rad/s: mean iq
            at a steady speed -> tc, B (needs Kt).
  inertia   velocity steps 4 -> 6.5 -> 4 rad/s (soft PI), each transient (0.8 s or a 2 rad/s change): integral
            fit w - w0 = (1/J) int (Kt iq - tc - B w) dt - b t with the measured iq -> J.
  all       the four in this order (each one uses the results of the previous ones).

Safety: current limit lowered to --imax during the routines (MLC, restored at the end), heartbeat on (XH1, the board disables the motor if this script stops), run timeout kept (each run < 25 s,
the motor is disabled between runs), overcurrent / overspeed cuts kept, the script stops a run above --imax or
--vmax, ME0 at the end and on any error. Compensation D / DT and the zero angle are restored unless --apply.
Results: printed and written to --out (JSON).

  python tools/charac_run.py --env gd32f130 all [--imax 1.5] [--apply]
  simulator: test_native/benchfw/simfw serve=5555, then BENCH_SIM=127.0.0.1:5555 python tools/charac_run.py ...
"""
import argparse
import json
import math
import os
import re
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort  # noqa: E402

S3 = math.sqrt(3)


class Bench:
    def __init__(self, mem, imax):
        self.mem, self.port, self.imax = mem, RttPort(mem, timeout=0.1), imax
        self.last_ping = 0

    def cmd(self, c, t=0.3):
        self.port.write((c + "\n").encode())
        self.last_ping = time.time()
        end, out = time.time() + t, ""
        while time.time() < end:
            out += self.port.read(4096).decode(errors="replace")
            time.sleep(0.02)
        return out

    def ping(self):
        if time.time() - self.last_ping > 0.5:
            self.port.write(b"P\n")
            self.last_ping = time.time()

    def wait(self, s, vmax=None):
        """waits s seconds, pinging, and checks the run (fault, enabled, current, speed)"""
        self.sample(s, vmax=vmax)

    def sample(self, s, vmax=None, dv_stop=None):
        """reads dbg for s seconds (or until the speed changed by dv_stop rad/s), checks the run"""
        rows, end = [], time.time() + s
        while time.time() < end:
            d = self.mem.read_dbg()
            d["t"] = time.time()
            if d["fault"] or not d["enabled"]:
                raise RuntimeError(f"run stopped by the board (fault {d['fault']}, enabled {d['enabled']})")
            # runaway check on the mean of the last 10 reads (one R_ds_on read is noisy: ~0.2 A sd per phase, more on
            # the computed third phase), and a hard limit on single reads; the board overcurrent cut (4 A) stays on
            rows.append(d)
            last = rows[-10:]
            ma, mb = mean(last, "ia"), mean(last, "ib")
            if max(abs(ma), abs(mb), abs(ma + mb)) > 1.2 * self.imax + 0.3 or \
                    max(abs(d["ia"]), abs(d["ib"]), abs(d["ia"] + d["ib"])) > self.imax + 1.5:
                raise RuntimeError(f"phase current over the limit: ia {ma:.2f} ib {mb:.2f} (10 reads)")
            if vmax and abs(d["velocity"]) > vmax:
                raise RuntimeError(f"velocity {d['velocity']:.1f} over {vmax} rad/s")
            self.ping()
            if dv_stop and len(rows) > 20 and abs(mean(rows[-10:], "velocity") - mean(rows[:10], "velocity")) > dv_stop:
                break
        return rows

    def stop(self):
        self.cmd("ME0", 0.2)

    def standstill(self, tmax=20.0):
        """waits until the hall edge counter stays still for 1 s (the velocity is not updated while disabled)"""
        end, last, still = time.time() + tmax, None, time.time()
        while time.time() < end:
            n = self.mem.read_dbg()["hall_count"]
            if n != last: last, still = n, time.time()
            if time.time() - still > 1.0: return True
            self.ping(); time.sleep(0.05)
        return False

    def value(self, c, pat):
        m = re.findall(pat, self.cmd(c, 0.5))
        return float(m[-1]) if m else float("nan")


def mean(rows, k):
    return float(np.mean([r[k] for r in rows]))


# ---- dead time + R -------------------------------------------------------------------------------------------------
# threshold of the library's linear ramp for a physical knee i0: best observer floor on the model at 2.0-2.2 x i0
# (2.6 x i0 is the least-squares fit of the shape, slightly worse at low speed), 1 x i0 over-compensates
RAMP_DT_PER_I0 = 2.2


def g_loss(i, i0):
    a = np.abs(i)
    return np.sign(i) * np.where(a > i0, 1 - i0 / (2 * np.maximum(a, 1e-9)), a / (2 * i0))


def fit_deadtime(pts):
    best = None
    for i0 in np.geomspace(0.02, 2.0, 120):
        A, b = [], []
        for u, th, ia, ib, ic in pts:
            ga, gb, gc = g_loss(np.array([ia, ib, ic]), i0)
            A.append([ia, (2 * ga - gb - gc) / 3]); b.append(-u * math.sin(th))
            A.append([(ib - ic) / S3, (gb - gc) / S3]); b.append(u * math.cos(th))
        A, b = np.array(A), np.array(b)
        x = np.linalg.lstsq(A, b, rcond=None)[0]
        r = float(np.sum((A @ x - b) ** 2))
        if best is None or r < best[0]:
            best = (r, x[0], x[1], i0)
    _, R, Ud, i0 = best
    return dict(R=float(R), Ud=float(Ud), i0=float(i0), DT=float(RAMP_DT_PER_I0 * i0))


def deadtime(b, a):
    pts = []
    print("deadtime: static vector, compensation off during the measurement", flush=True)
    b.cmd("D0")
    for half in (0, 180):          # one run per direction (run timeout)
        # MC4 before MT0: on the board (not the simulator) MT0 in a closed loop mode is forced back to foc_current,
        # the static vector then ran current-regulated at MLC and never reached --imax (run timeout, 2026-12-13)
        for c in ("DB0", "MC4", "MT0",f"M{math.radians(half) / a.pp:.5f}", "DB0.3", "ME1"):
            b.cmd(c, 0.1)
        b.wait(0.8)
        try:
            u_hi = None
            for k in range(6):
                th = math.radians(half + 10 * k)
                b.cmd(f"DB0.4", 0.05); b.cmd(f"M{th / a.pp:.5f}", 0.05)
                b.wait(0.4)
                if u_hi is None:   # amplitude giving --imax on the largest phase (first angle of the run)
                    u = 0.3
                    while u < a.umax:
                        b.cmd(f"DB{u:.3f}", 0.05)
                        r = b.sample(0.12)
                        ia, ib = mean(r, "ia"), mean(r, "ib")
                        if max(abs(ia), abs(ib), abs(ia + ib)) >= a.imax: break
                        u += 0.03
                    u_hi = u
                    print(f"  amplitude for {a.imax} A: {u_hi:.2f} V", flush=True)
                for u in np.linspace(0.35 * u_hi, u_hi, 6):
                    b.cmd(f"DB{u:.3f}", 0.05)
                    b.wait(0.2)
                    r = b.sample(0.15)
                    ia, ib = mean(r, "ia"), mean(r, "ib")
                    pts.append((u, th, ia, ib, -ia - ib))
                b.cmd("DB0.3", 0.05)
        finally:
            b.cmd("DB0", 0.05); b.stop()
        b.cmd("P", 0.5)            # a short pause, the heartbeat kept
    res = fit_deadtime(pts)
    res["points"] = len(pts)
    print(f"deadtime: R {res['R']:.3f} Ohm, Ud {res['Ud']:.3f} V (D), knee i0 {res['i0']:.3f} A -> DT {res['DT']:.3f} A "
          f"(linear ramp, {RAMP_DT_PER_I0} x i0), {len(pts)} points")
    return res


# ---- flux + zero ---------------------------------------------------------------------------------------------------
def fluxzero(b, a):
    print("fluxzero: closed loop velocity at +-3, 6, 9 rad/s", flush=True)
    we, ud, uq = [], [], []
    for sgn in (1, -1):
        for c in ("MT2", "MC1", f"M{3 * sgn}", "ME1"):
            b.cmd(c, 0.1)
        try:
            for v in (3, 6, 9):
                b.cmd(f"M{v * sgn}", 0.05)
                b.wait(3.0, vmax=a.vmax)
                r = b.sample(2.0, vmax=a.vmax)
                we.append(mean(r, "velocity") * a.pp); ud.append(mean(r, "ud")); uq.append(mean(r, "uq"))
                print(f"  {v * sgn:+d} rad/s: ud {ud[-1]:+.3f} uq {uq[-1]:+.3f} V", flush=True)
        finally:
            b.cmd("M0", 0.05); b.stop()
        b.cmd("P", 1.0)
    sd, sq = np.polyfit(we, ud, 1)[0], np.polyfit(we, uq, 1)[0]
    psi = math.hypot(sd, sq)
    eps = math.atan2(-sd, sq)
    z = b.value("S", r"zero el\. angle: (-?[\d.]+)")
    res = dict(psi=psi, kv=1 / (psi * a.pp * S3 * 0.104719755), kt=1.5 * a.pp * psi, zero_error_deg=math.degrees(eps),
               zero=z, zero_suggested=z - eps)
    print(f"fluxzero: KV {res['kv']:.2f}, Kt {res['kt']:.3f} Nm/A, zero error {res['zero_error_deg']:+.1f} deg el., "
          f"zero {z:.4f} -> MSE{res['zero_suggested']:.4f}")
    return res


# ---- friction ------------------------------------------------------------------------------------------------------
def friction(b, a, kt):
    """breakaway (slow torque ramp, information: static friction), then velocity mode at +-2, 4, 6, 8 rad/s: at a
    steady speed Kt iq = tc + B w (no runaway as in torque mode; both directions cancel the current offsets)"""
    print("friction: breakaway (torque ramp), then steady speeds in velocity mode", flush=True)
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    for c in ("MT2", "MC0", "M0", "ME1"):
        b.cmd(c, 0.1)
    i_b = None
    try:
        i, t0 = 0.0, time.time()
        while i < a.imax and time.time() - t0 < 22:
            i += 0.008
            b.cmd(f"M{i:.3f}", 0.05)
            r = b.sample(0.35, vmax=a.vmax)
            if abs(mean(r, "velocity")) > 0.3: i_b = i; break
    finally:
        b.cmd("M0", 0.05); b.stop()
    print(f"  breakaway {i_b if i_b else float('nan'):.3f} A (torque ramp 0.008 A / 0.4 s, reads high: the speed takes time to build)", flush=True)
    w, iq = [], []
    for sgn in (1, -1):
        b.cmd("P", 1.0)
        for c in ("MT2", "MC1", f"M{2 * sgn}", "ME1"):
            b.cmd(c, 0.1)
        try:
            for v in (2, 4, 6, 8):
                b.cmd(f"M{v * sgn}", 0.05)
                b.wait(2.5, vmax=a.vmax)
                r = b.sample(2.5, vmax=a.vmax)
                m, sd = abs(mean(r, "velocity")), float(np.std([x["velocity"] for x in r]))
                ok = sd < 0.25 * m
                print(f"  {v * sgn:+d} rad/s: {m:.2f} rad/s (sd {sd:.2f}), iq {mean(r, 'iq'):+.3f} A"
                      + ("" if ok else ": not steady, not used"), flush=True)
                if ok:
                    w.append(m); iq.append(sgn * mean(r, "iq"))
        finally:
            b.cmd("M0", 0.05); b.stop()
    if len(w) < 3: raise RuntimeError("not enough steady speeds (try a softer --friction-pi)")
    B, tc = np.polyfit(w, kt * np.array(iq), 1)
    res = dict(tc=float(tc), B=float(B), breakaway_a=i_b, speeds=w, iq=iq)
    print(f"friction: tc {tc:.4f} Nm ({tc / kt:.3f} A), B {B:.5f} Nm s/rad"
          + (f", breakaway {i_b:.3f} A = {kt * i_b:.4f} Nm" if i_b else ""))
    return res


# ---- inertia -------------------------------------------------------------------------------------------------------
def inertia(b, a, kt, tc, B):
    """velocity mode (soft PI): steady 4 rad/s, target step to 6.5, steady, step back to 4; each transient recorded
    (0.8 s or a 2 rad/s change). The fit uses the measured iq and velocity, whatever drives the acceleration."""
    print("inertia: velocity steps 4 -> 6.5 -> 4 rad/s, twice", flush=True)
    X, Y = [], []
    for run in range(2):
        b.cmd("P", 1.0)
        for c in ("MT2", "MC1", "M4", "ME1"):
            b.cmd(c, 0.1)
        try:
            b.wait(min(a.settle, 6.0), vmax=a.vmax)
            for target in (6.5, 4):
                b.cmd(f"M{target}", 0.0)
                r = b.sample(0.8, vmax=a.vmax, dv_stop=2.0)
                t = np.array([x["t"] for x in r]); t -= t[0]
                w = np.array([x["velocity"] for x in r]); iq = np.array([x["iq"] for x in r])
                dt = np.diff(t, prepend=t[0])
                Xi = np.cumsum((kt * iq - tc * np.sign(w) - B * w) * dt)
                X.extend(np.c_[Xi, -t]); Y.extend(w - w[:max(1, len(w) // 20)].mean())
                print(f"  -> {target} rad/s: {len(r)} reads, {t[-1]:.2f} s, speed {w[0]:.2f} -> {w[-1]:.2f}, "
                      f"iq max {np.max(np.abs(iq)):.2f} A", flush=True)
                b.wait(3.0, vmax=a.vmax)
        finally:
            b.cmd("M0", 0.0); b.stop()
    x = np.linalg.lstsq(np.array(X), np.array(Y), rcond=None)[0]
    res = dict(J=float(1 / x[0]), current_bias_a=float(x[1] / x[0] / kt))
    print(f"inertia: J {res['J']:.5f} kg m^2 (current bias {res['current_bias_a'] * 1000:+.1f} mA)")
    return res


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("step", choices=["deadtime", "fluxzero", "friction", "inertia", "all"])
    p.add_argument("--env", default="gd32f130")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--pp", type=int, default=15, help="pole pairs")
    p.add_argument("--imax", type=float, default=1.5, help="phase current limit of the routines [A], at most 2")
    p.add_argument("--umax", type=float, default=2.0, help="static vector amplitude limit [V]")
    p.add_argument("--vmax", type=float, default=12.0, help="velocity limit of the routines [rad/s]")
    p.add_argument("--settle", type=float, default=12.0, help="longest wait for a steady speed [s] (< run timeout)")
    p.add_argument("--friction-pi", default="0.2/0.3", help="velocity PI P/I during the friction and inertia runs (restored after)")
    p.add_argument("--kt", type=float, help="Kt [Nm/A] if fluxzero is not run")
    p.add_argument("--tc", type=float); p.add_argument("--B", type=float)
    p.add_argument("--setup", default="", help="bench commands before the routines, comma separated (e.g. ST1,SV5)")
    p.add_argument("--apply", action="store_true", help="keep the measured D, DT and zero angle")
    p.add_argument("--out", default="charac_results.json")
    a = p.parse_args()
    if a.imax > 2.0: sys.exit("--imax above 2 A: ask first (CLAUDE.md)")
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    res = {}
    with BoardMemory(elf) as mem:
        b = Bench(mem, a.imax)
        time.sleep(0.2); b.port.reset_input_buffer()
        d0 = b.value("D", r"comp \[V\]: (-?[\d.]+)"); dt0 = b.value("D", r"threshold: (-?[\d.]+)")
        z0 = b.value("S", r"zero el\. angle: (-?[\d.]+)")
        lc0 = b.value("MLC", r"curr: (-?[\d.]+)")
        p0, i0_ = b.value("MVP", r"P: (-?[\d.]+)"), b.value("MVI", r"I: (-?[\d.]+)")
        try:
            if not lc0 == lc0: raise RuntimeError("current limit not read")
            b.cmd(f"MLC{min(a.imax, lc0):.3f}")   # the closed loop routines stay within --imax (lowered only)
            for c in ["ME0", "VO", "XF0", "XC", "XH1"] + [c for c in a.setup.split(",") if c]:
                b.cmd(c, 0.1)
            steps = ["deadtime", "fluxzero", "friction", "inertia"] if a.step == "all" else [a.step]
            if "deadtime" in steps:
                res["deadtime"] = deadtime(b, a)
            if res.get("deadtime"):
                b.cmd(f"D{res['deadtime']['Ud']:.3f}"); b.cmd(f"DT{res['deadtime']['DT']:.3f}")
            elif d0 == d0:
                b.cmd(f"D{d0}")
            if "fluxzero" in steps:
                res["fluxzero"] = fluxzero(b, a)
                b.cmd(f"MSE{res['fluxzero']['zero_suggested']:.4f}")
            kt = res.get("fluxzero", {}).get("kt") or a.kt
            if ("friction" in steps or "inertia" in steps) and not kt:
                raise RuntimeError("Kt needed: run fluxzero or give --kt")
            vp, vi = (float(x) for x in a.friction_pi.split("/"))
            b.cmd(f"MVP{vp}"); b.cmd(f"MVI{vi}")   # steady speeds need a soft PI (the default one cycles at 2 rad/s)
            if "friction" in steps:
                res["friction"] = friction(b, a, kt)
            if "inertia" in steps:
                fr = res.get("friction") or dict(tc=a.tc, B=a.B)
                if fr["tc"] is None or fr["B"] is None: raise RuntimeError("tc, B needed: run friction or give --tc --B")
                res["inertia"] = inertia(b, a, kt, fr["tc"], fr["B"])
        finally:
            b.cmd("ME0", 0.2); b.cmd("M0")
            if lc0 == lc0: b.cmd(f"MLC{lc0:.3f}")
            if p0 == p0: b.cmd(f"MVP{p0}")
            if i0_ == i0_: b.cmd(f"MVI{i0_}")
            if not a.apply:
                if d0 == d0: b.cmd(f"D{d0}")
                if dt0 == dt0: b.cmd(f"DT{dt0}")
                if z0 == z0: b.cmd(f"MSE{z0:.4f}")
            for c in ("DB0.3", "MT2", "MC1", "XH0"):
                b.cmd(c, 0.1)
    with open(a.out, "w") as f:
        json.dump(res, f, indent=1)
    print(f"results: {a.out}")


if __name__ == "__main__":
    main()
