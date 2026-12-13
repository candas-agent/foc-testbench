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
        self.grace_until = 0   # a run briefly disabled on purpose (ME0 ... ME1) until this time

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
            if d["fault"] or (not d["enabled"] and time.time() > self.grace_until):
                raise RuntimeError(f"run stopped by the board (fault {d['fault']}, enabled {d['enabled']})")
            # runaway check on the mean of the last 10 reads (one R_ds_on read is noisy: ~0.2 A sd per phase, more on
            # the computed third phase), and a hard limit on single reads; the board overcurrent cut (4 A) stays on
            if not d["enabled"]:   # (grace time) the R_ds_on sense reads ~-10 A with the MOSFETs off
                self.ping(); continue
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
    """R and Ud by linear least squares for a given knee i0; i0 by a coarse then a fine grid (R moves with i0: a
    4 % step of i0 moved R by up to 8 %)"""
    pts = np.asarray(pts, float)
    u, th, i = pts[:, 0], pts[:, 1], pts[:, 2:5]
    b = np.r_[-u * np.sin(th), u * np.cos(th)]

    def solve(i0):
        g = g_loss(i, i0)
        A = np.c_[np.r_[i[:, 0], (i[:, 1] - i[:, 2]) / S3],
                  np.r_[(2 * g[:, 0] - g[:, 1] - g[:, 2]) / 3, (g[:, 1] - g[:, 2]) / S3]]
        x = np.linalg.lstsq(A, b, rcond=None)[0]
        return float(np.sum((A @ x - b) ** 2)), x[0], x[1], i0

    best = min(solve(i0) for i0 in np.geomspace(0.02, 2.0, 120))
    best = min(solve(i0) for i0 in np.linspace(best[3] * 0.94, best[3] * 1.06, 121))
    _, R, Ud, i0 = best
    return dict(R=float(R), Ud=float(Ud), i0=float(i0), DT=float(RAMP_DT_PER_I0 * i0))


def max_phase(r):
    ia, ib = mean(r, "ia"), mean(r, "ib")
    return max(abs(ia), abs(ib), abs(ia + ib))


def ramp_until(b, u, i_target, step=0.02, umax=2.0):
    """raises the static vector amplitude from u until the largest phase current reaches i_target -> amplitude"""
    while u < umax:
        b.cmd(f"DB{u:.3f}", 0.05)
        if max_phase(b.sample(0.08)) >= i_target:
            return u
        u += step
    raise RuntimeError(f"{i_target:.2f} A not reached at {umax} V (--umax)")


def deadtime(b, a):
    """static vector at 6 angles x 2 directions, 6 amplitudes up to --dt-imax on the largest phase. Before: the
    current sense offsets are re-centred (XO, open loop 0 V at standstill): an offset of -0.05 A left on ia and ib
    gave R +17 % on the model. Each amplitude is held --dwell s (R moves with the knee, and the knee with the noise of
    the mean currents). The rotor is pulled into the vector by a slow ramp, then left to settle (a low friction wheel
    swings: on the GD32 model the first step of 0.4 V threw it and the phase current passed the limit)."""
    print("deadtime: static vector, compensation off during the measurement", flush=True)
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    for c in ("D0", "DB0", "MC4", "MT0", "M0", "ME1"):
        b.cmd(c, 0.1)
    try:
        b.wait(0.3)
        out = b.cmd("XO", 0.8)
        m = re.search(r"removed \[A\]: a (-?[\d.]+) b (-?[\d.]+)", out)
        offs = (float(m.group(1)), float(m.group(2))) if m else (float("nan"),) * 2
        print(f"  offsets re-centred (XO): a {offs[0]:+.4f} b {offs[1]:+.4f} A", flush=True)
    finally:
        b.stop()
    imax0, b.imax = b.imax, a.dt_imax      # the run checks of Bench.sample follow this routine's limit
    pts, u_al, u_hi = [], None, None
    try:
        # pairs of angles, one run each (run timeout 30 s); 180 deg: the other current directions
        for pair in ((0, 10), (20, 30), (40, 50), (180, 190), (200, 210), (220, 230)):
            b.cmd("P", 0.3)
            for c in ("DB0", "MC4", "MT0", f"M{math.radians(pair[0]) / a.pp:.5f}", "ME1"):
                b.cmd(c, 0.1)
            try:
                # pull the rotor in: ramp to half the current (first run) or the known amplitude, settle
                if u_al is None:
                    u_al = ramp_until(b, 0.05, 0.5 * a.dt_imax, umax=a.umax)
                else:
                    for k in range(1, 6):
                        b.cmd(f"DB{u_al * k / 5:.3f}", 0.05); b.wait(0.15)
                b.wait(1.0)
                if u_hi is None:
                    u_hi = ramp_until(b, u_al, a.dt_imax, umax=a.umax)
                    print(f"  amplitude for {a.dt_imax} A: {u_hi:.2f} V (rotor pulled in at {u_al:.2f} V)", flush=True)
                for deg in pair:
                    th = math.radians(deg)
                    b.cmd(f"DB{u_al:.3f}", 0.05); b.cmd(f"M{th / a.pp:.5f}", 0.05)
                    b.wait(0.5)
                    for u in np.linspace(0.35 * u_hi, u_hi, 6):
                        b.cmd(f"DB{u:.3f}", 0.05)
                        b.wait(0.15)
                        r = b.sample(a.dwell)
                        ia, ib = mean(r, "ia"), mean(r, "ib")
                        pts.append((u, th, ia, ib, -ia - ib))
            finally:
                b.cmd("DB0", 0.05); b.stop()
    finally:
        b.imax = imax0
    res = fit_deadtime(pts)
    res.update(points=len(pts), offsets_removed=offs, R_motor=res["R"] - a.rds if a.rds is not None else None,
               rds=a.rds)
    print(f"deadtime: R {res['R']:.4f} Ohm (motor + one MOSFET per phase)"
          + (f", motor {res['R_motor']:.4f} Ohm (R_ds_on {a.rds})" if a.rds is not None else "")
          + f", Ud {res['Ud']:.3f} V (D), knee i0 {res['i0']:.3f} A -> DT {res['DT']:.3f} A "
          f"(linear ramp, {RAMP_DT_PER_I0} x i0), {len(pts)} points")
    return res


# ---- coasts at zero current: flux, zero, inertia -------------------------------------------------------------------
def coasts(b, a):
    """velocity mode up to --coast-speed, then torque mode at iq = 0 with a d current of +-coast-id (XJ, no torque)
    while the wheel slows down on its friction; dbg read until --coast-stop rad/s. Each direction x each id sign,
    --coasts times. Why a d current: at zero current the inverter works in the knee of its dead-time loss, which
    then changes with the voltage, i.e. with the speed (uq slope +6 % on the GD32 model, -17 % with an instant
    commutation); with |id| = 1 A the loss stays on the d axis and does not follow the speed. The +-id pair cancels
    the L we id term of uq (and gives L)."""
    runs = []
    for k in range(a.coasts):
        for sgn in (1, -1):
            for idv in (a.coast_id, -a.coast_id):
                if not b.standstill(): raise RuntimeError("the wheel does not stop")
                b.cmd("P", 0.3)
                v = sgn * a.coast_speed
                for c in ("MT2", "MC1", f"M{v:g}", "ME1"):
                    b.cmd(c, 0.1)
                try:
                    b.wait(1.0, vmax=a.vmax)
                    t_end = time.time() + a.settle
                    while time.time() < t_end and abs(mean(b.sample(0.3, vmax=a.vmax), "velocity") - v) > 0.1 * abs(v):
                        pass
                    b.wait(0.5, vmax=a.vmax)
                    # torque mode at iq = 0 without disabling: ME0 / ME1 at speed restarts the current PI from 0 V
                    # against the back-EMF (2.4 / 2.7 A peaks on the model, ~20 A possible on the board). M0 first: the
                    # velocity PI brakes for a loop or two (MC0 first would push the 9 rad/s target as amps)
                    for c in ("M0", "MC0", f"XJ{idv:g}"):
                        b.cmd(c, 0.0)
                    rows, t_end = [], time.time() + 10
                    while time.time() < t_end:
                        r = b.sample(0.02, vmax=a.vmax)
                        rows += r
                        if abs(mean(r, "velocity")) < a.coast_stop: break
                    # id off before the stop: near standstill the interpolated hall angle runs ahead of the rotor, id
                    # then pulls the rotor like a static vector (the GD32 model swung back to 1.4 rad/s, 2.2 A)
                    b.cmd("XJ0", 0.0)
                finally:
                    b.cmd("XJ0", 0.0); b.cmd("ME0", 0.05); b.cmd("M0", 0.05)
                t = np.array([x["t"] for x in rows]); t -= t[0]
                run = {k_: np.array([x[k_] for x in rows], float) for k_ in ("velocity", "iq", "id", "uq", "ud", "hall_count")}
                run.update(t=t, sign=sgn, id_target=idv)
                runs.append(run)
                te, th, _ = edges(run, a)
                print(f"  coast {v:+g} rad/s, id {idv:+g} A: {len(t)} reads, {len(te)} hall edges in {te[-1] if len(te) else 0:.2f} s, "
                      f"iq {np.mean(run['iq']):+.3f} A (sd {np.std(run['iq']):.3f}), id {np.mean(run['id']):+.3f} A", flush=True)
    return runs


def edges(r, a):
    """hall edges of one coast: time (between the two reads around the change of the counter), mechanical angle
    [rad], and the reads up to that edge. The hall counter is exact (no lag), the velocity estimate is not: it lags
    by half an edge period or more while the wheel slows down (0.4 to 0.8 rad/s on the F103 model, KV -16 %)"""
    n, t = r["hall_count"], r["t"]
    k = np.nonzero(np.diff(n))[0] + 1
    d = np.diff(n)[k - 1]
    k = k[np.cumprod(np.sign(d) == np.sign(d[0])).astype(bool)] if len(k) else k   # up to the first step back
    te = (t[k - 1] + t[k]) / 2
    th = np.abs(n[k] - n[0]) * 2 * math.pi / (6 * a.pp) * r["sign"]   # (the counter may count backwards)
    return te, th, k


def cumint(t, y):
    """running integral of y over the read times (trapezoids), 0 at the first read"""
    return np.r_[0, np.cumsum((y[1:] + y[:-1]) / 2 * np.diff(t))]


def flux_fit(runs, a):
    """at each hall edge: int uq dt = (psi + L id) theta_e + c t + d (c, d per coast: the controllers' lag under the
    slowing back-EMF, R id, the rest of the dead-time loss), and int ud dt = s_d theta_e + c' t + d'. The angle of the
    hall edges, not the velocity estimate (it lags by half an edge period or more while the wheel slows down: KV
    -16 % on the F103 model). -> s_d, psi, L"""
    Xq, Xd, Yq, Yd = [], [], [], []
    nr = len(runs)
    for j, r in enumerate(runs):
        te, th, _ = edges(r, a)
        Uq, Ud = cumint(r["t"], r["uq"]), cumint(r["t"], r["ud"])
        idm = float(np.mean(r["id"]))
        for tt, x in zip(te, th * a.pp):
            row = np.zeros(2 * nr); row[2 * j] = tt; row[2 * j + 1] = 1
            Xq.append(np.r_[x, idm * x, row]); Xd.append(np.r_[x, row])
            Yq.append(np.interp(tt, r["t"], Uq)); Yd.append(np.interp(tt, r["t"], Ud))
    sq, L = np.linalg.lstsq(np.array(Xq), np.array(Yq), rcond=None)[0][:2]
    sd = np.linalg.lstsq(np.array(Xd), np.array(Yd), rcond=None)[0][0]
    return sd, sq, L, len(Xq)


def fluxzero(b, a):
    print(f"fluxzero: coasts at iq 0, id +-{a.coast_id:g} A from +-{a.coast_speed:g} rad/s", flush=True)
    runs = coasts(b, a)
    sd, sq, L, n = flux_fit(runs, a)
    psi = math.hypot(sd, sq)
    eps = math.atan2(-sd, sq)
    z = b.value("S", r"zero el\. angle: (-?[\d.]+)")
    res = dict(psi=psi, kv=1 / (psi * a.pp * S3 * 0.104719755), kt=1.5 * a.pp * psi, zero_error_deg=math.degrees(eps),
               zero=z, zero_suggested=z - eps, L=float(L), points=n)
    print(f"fluxzero: KV {res['kv']:.2f}, Kt {res['kt']:.4f} Nm/A, zero error {res['zero_error_deg']:+.1f} deg el., "
          f"zero {z:.4f} -> MSE{res['zero_suggested']:.4f}, L {L * 1e3:.3f} mH (not checked) ({n} edges)")
    return res, runs


# ---- friction ------------------------------------------------------------------------------------------------------
def friction(b, a, kt):
    """velocity mode at +-2, 4, 6, 8 rad/s: at a steady speed Kt iq = tc + B w (no runaway as in torque mode; both
    directions cancel the current offsets). The breakaway is a separate step (needs tc and J)."""
    print("friction: steady speeds in velocity mode", flush=True)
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
    res = dict(tc=float(tc), B=float(B), speeds=w, iq=iq)
    print(f"friction: tc {tc:.4f} Nm ({tc / kt:.3f} A), B {B:.5f} Nm s/rad")
    return res


# ---- inertia -------------------------------------------------------------------------------------------------------
def inertia_fit(runs, a, kt, tc, B):
    """at each hall edge: theta = theta0 + w0 t + (1/J) int int (Kt iq - tc sgn(w) - B w + k id w) dt dt (theta0, w0
    per coast). The measured iq (close to 0) keeps what the current loop still gives. k id w: the d current turns a
    little into q in the motor (the voltage applied one period after its angle was computed: delay x we), a torque
    the measured iq does not see (on the GD32 model the +id coasts lasted 2.5 s, the -id ones 1.3 s); the +-id pairs
    give k. The angle of the hall edges, not the velocity estimate (it lags: J +40 % on the F103 model); w only in
    the B w and k id w terms. -> J, k"""
    X, Y = [], []
    nr = len(runs)
    for j, r in enumerate(runs):
        te, th, k = edges(r, a)
        w, t = r["velocity"], r["t"]
        torque = kt * r["iq"] - tc * r["sign"] - B * w
        F = cumint(t, cumint(t, torque))
        G = cumint(t, cumint(t, np.mean(r["id"]) * w))
        for tt, x in zip(te, th):
            row = np.zeros(2 + 2 * nr); row[0] = np.interp(tt, t, F); row[1] = np.interp(tt, t, G)
            row[2 + 2 * j] = 1; row[3 + 2 * j] = tt
            X.append(row); Y.append(x)
    sol = np.linalg.lstsq(np.array(X), np.array(Y), rcond=None)[0]
    return 1 / sol[0], sol[1] / sol[0]


def inertia(b, a, kt, tc, B, runs=None):
    if runs is None:
        print(f"inertia: coasts at iq 0, id +-{a.coast_id:g} A from +-{a.coast_speed:g} rad/s", flush=True)
        runs = coasts(b, a)
    J, k = inertia_fit(runs, a, kt, tc, B)
    per = [inertia_fit(runs[i:i + 2], a, kt, tc, B)[0] for i in range(0, len(runs) - 1, 2)]
    res = dict(J=float(J), k_id_w=float(k), J_per_pair=[float(x) for x in per])
    print(f"inertia: J {J:.5f} kg m^2 (per +-id pair {', '.join(f'{x:.5f}' for x in per)}), "
          f"torque of id {k * a.coast_speed * a.coast_id:+.4f} Nm at {a.coast_speed:g} rad/s, {a.coast_id:g} A")
    return res


# ---- breakaway -----------------------------------------------------------------------------------------------------
def breakaway(b, a, kt, tc):
    """torque mode at standstill, current ramp from 0.9 x tc / Kt at --ba-rate x tc / Kt per second until the hall
    counter moves by one edge and stays there 0.1 s (not a rotor rocking on an edge). The current loop noise (sd
    ~0.05 A of true iq on the F103 model) moves the wheel in small slips as soon as its peaks pass the static
    friction: the first edge comes at the friction (F103 model: 0.516 A for 0.512), the next ones much later (2 edges:
    0.58 A, +11 %)."""
    print("breakaway: torque ramp at standstill", flush=True)
    i_tc = tc / kt
    r_a = a.ba_rate * i_tc                          # A/s
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    b.cmd("P", 0.3)
    for c in ("MT2", "MC0", f"M{0.9 * i_tc:.4f}", "ME1"):
        b.cmd(c, 0.1)
    i_det, moved = None, None
    try:
        b.wait(0.5, vmax=a.vmax)
        n0, t0 = b.mem.read_dbg()["hall_count"], time.time()
        i = 0.9 * i_tc
        while i < min(1.6 * i_tc, a.imax) and time.time() - t0 < 22:
            i = 0.9 * i_tc + r_a * (time.time() - t0)
            b.cmd(f"M{i:.4f}", 0.0)
            n = b.sample(0.03, vmax=a.vmax)[-1]["hall_count"]
            if n != n0 and moved is None:
                moved = (i, time.time())
            elif n == n0:
                moved = None
            if moved and time.time() - moved[1] > 0.1:
                i_det = moved[0]; break
    finally:
        b.cmd("M0", 0.0); b.stop()
    if i_det is None:
        print(f"breakaway: no motion up to {i:.3f} A")
        return dict(breakaway_a=None)
    res = dict(breakaway_a=float(i_det), breakaway_nm=float(kt * i_det))
    print(f"breakaway: {i_det:.3f} A = {kt * i_det:.4f} Nm ({kt * i_det / tc:.2f} x tc)")
    return res


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("step", choices=["deadtime", "fluxzero", "friction", "inertia", "breakaway", "all"])
    p.add_argument("--env", default="gd32f130")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--pp", type=int, default=15, help="pole pairs")
    p.add_argument("--imax", type=float, default=1.5, help="phase current limit of the closed loop routines [A], at most 2")
    p.add_argument("--dt-imax", type=float, default=2.0, help="largest phase current of the static vector [A], at most 2")
    p.add_argument("--dwell", type=float, default=0.6, help="static vector: averaging time per amplitude [s]")
    p.add_argument("--rds", type=float, default=None,
                   help="MOSFET on resistance [Ohm] taken off R (default: 0.008, CS_SHUNT, on the R_ds_on boards)")
    p.add_argument("--umax", type=float, default=2.0, help="static vector amplitude limit [V]")
    p.add_argument("--vmax", type=float, default=12.0, help="velocity limit of the routines [rad/s]")
    p.add_argument("--settle", type=float, default=8.0, help="longest wait for a steady speed [s] (< run timeout)")
    p.add_argument("--coast-speed", type=float, default=9.0, help="speed before each coast [rad/s] (VELOCITY_LIMIT 10)")
    p.add_argument("--coast-stop", type=float, default=1.5, help="end of a coast (id off) [rad/s]")
    p.add_argument("--coasts", type=int, default=2, help="coasts per direction and id sign")
    p.add_argument("--coast-id", type=float, default=1.0, help="d current during the coasts [A] (no torque), within --imax")
    p.add_argument("--ba-rate", type=float, default=0.03, help="breakaway ramp [x tc/Kt per s]")
    p.add_argument("--friction-pi", default="0.2/0.3", help="velocity PI P/I during the velocity mode runs (restored after)")
    p.add_argument("--kt", type=float, help="Kt [Nm/A] if fluxzero is not run")
    p.add_argument("--tc", type=float); p.add_argument("--B", type=float)
    p.add_argument("--setup", default="", help="bench commands before the routines, comma separated (e.g. ST1,SV5)")
    p.add_argument("--apply", action="store_true", help="keep the measured D, DT and zero angle")
    p.add_argument("--out", default="charac_results.json")
    a = p.parse_args()
    if a.imax > 2.0 or a.dt_imax > 2.0: sys.exit("--imax / --dt-imax above 2 A: ask first (CLAUDE.md)")
    if abs(a.coast_id) > a.imax: sys.exit("--coast-id above --imax")
    if a.rds is None and ("gd32" in a.env or "f103" in a.env):
        a.rds = 0.008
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
            steps = ["deadtime", "fluxzero", "friction", "inertia", "breakaway"] if a.step == "all" else [a.step]
            if "deadtime" in steps:
                res["deadtime"] = deadtime(b, a)
            if res.get("deadtime"):
                b.cmd(f"D{res['deadtime']['Ud']:.3f}"); b.cmd(f"DT{res['deadtime']['DT']:.3f}")
            elif d0 == d0:
                b.cmd(f"D{d0}")
            vp, vi = (float(x) for x in a.friction_pi.split("/"))
            b.cmd(f"MVP{vp}"); b.cmd(f"MVI{vi}")   # steady speeds need a soft PI (the default one cycles at 2 rad/s)
            runs = None
            if "fluxzero" in steps:
                res["fluxzero"], runs = fluxzero(b, a)
                b.cmd(f"MSE{res['fluxzero']['zero_suggested']:.4f}")
            kt = res.get("fluxzero", {}).get("kt") or a.kt
            if any(s_ in steps for s_ in ("friction", "inertia", "breakaway")) and not kt:
                raise RuntimeError("Kt needed: run fluxzero or give --kt")
            if "friction" in steps:
                res["friction"] = friction(b, a, kt)
            fr = res.get("friction") or dict(tc=a.tc, B=a.B)
            if "inertia" in steps:
                if fr["tc"] is None or fr["B"] is None: raise RuntimeError("tc, B needed: run friction or give --tc --B")
                res["inertia"] = inertia(b, a, kt, fr["tc"], fr["B"], runs)
            if "breakaway" in steps:
                if fr["tc"] is None: raise RuntimeError("tc needed: run friction or give --tc")
                if "hall_count" not in mem.read_dbg(): raise RuntimeError("breakaway needs the hall counter")
                res["breakaway"] = breakaway(b, a, kt, fr["tc"])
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
    print_summary(res)
    with open(a.out, "w") as f:
        json.dump(res, f, indent=1)
    print(f"results: {a.out}")


def print_summary(res):
    """one line per motor value"""
    dt, fz, fr, ji, ba = (res.get(k, {}) for k in ("deadtime", "fluxzero", "friction", "inertia", "breakaway"))
    out = []
    if dt: out.append(f"R {dt['R_motor'] if dt.get('R_motor') is not None else dt['R']:.4f} Ohm"
                      + ("" if dt.get("R_motor") is not None else " (with the MOSFET)") + f", D {dt['Ud']:.3f} V, DT {dt['DT']:.3f} A")
    if fz: out.append(f"KV {fz['kv']:.2f}, Kt {fz['kt']:.4f} Nm/A, zero error {fz['zero_error_deg']:+.1f} deg el.")
    if fr: out.append(f"tc {fr['tc']:.4f} Nm, B {fr['B']:.5f} Nm s/rad")
    if ji: out.append(f"J {ji['J']:.5f} kg m^2")
    if ba.get("breakaway_nm"): out.append(f"breakaway {ba['breakaway_nm']:.4f} Nm")
    if out: print("summary: " + "; ".join(out))


if __name__ == "__main__":
    main()
