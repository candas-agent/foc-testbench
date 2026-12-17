#!/usr/bin/env python3
"""
Characterisation routines on the board (RTT + dbg reads), checked first on the board model (test_native/benchfw
charac_new.py). THE MOTOR MOVES: only with the owner next to the bench (CLAUDE.md).

  deadtime  current sense offsets re-centred (XO), then a static voltage vector, 6 angles x 2 directions, 6
            amplitudes up to --dt-imax (default 2 A) per phase, --dwell s each: fit u_ab = R i_ab + Clarke(g(ia), g(ib),
            g(ic)), g the dead-time loss of one phase with a finite commutation (Ud (1 - i0 / 2|i|) above i0, linear
            below) -> R (minus --rds, the MOSFET), Ud (plateau, the D value), i0 (knee). The library's linear ramp gets
            DT = 2.2 x i0 (the knee itself over-compensates at low current: the observer integrates the excess,
            test_native/benchfw/obs_floor.py, 2026-12-10). The rotor aligns on each vector.
  fluxzero  coasts from +-9 rad/s in torque mode at iq 0 with id +-1 A (bench command XJ, no torque): the integral of
            uq and ud against the angle of the hall edges -> flux (KV, Kt), the sensor zero error (suggested MSE
            value, applied with --apply), L (not checked). Voltage only: no current sense gain in KV. KV biased by a 5th
            back-EMF harmonic h5 through the dead time (F103 model: +2.2 % at h5 +5 %, -1.6 % at -5 %, +2.5 % at 8-10 %;
            +3 % at 8 % in all; no bias with h5 0, with or without dead time, nor from a mismatched D). openloop with the 3 default
            currents stays within 0.5 % with h5 -5 ... +5 % (2 currents, --imax 1.1: -1.3 % at h5 0, -2.4 % at 8 %).
            The coasts are saved to <--out>_coasts.npz.
  friction  velocity mode at +-2, 4, 6, 8 rad/s: mean iq at a steady speed -> tc, B (needs Kt).
  openloop  boards without a rotor sensor (ESC1): a current vector of --ol-currents A (MC3 MT2, compensation off)
            turns at imposed speeds +-(--ol-speeds); |V - loss - (R + j we L) i| = psi we at every point -> KV, Kt, L;
            the read delay (voltage applied after its currents were sampled) makes the torque of a speed independent
            of the current; the current along the back-EMF -> tc, B. Needs deadtime (same run or --dt-json).
  inertia   free coasts (ME0, no current) from +-9 rad/s, hall edges -> tc/J with B/J = (B/tc)(tc/J) -> J.
  breakaway torque ramps at standstill from 0.9 x tc until the first hall edge, median of --ba-repeat.
  all       the five in this order (each one uses the results of the previous ones); ESC1 (no halls): deadtime, openloop.
Checked on the virtual bench against the true values of the model (2026-12-14, Candas1/simplefoc-work#69): within
3 % on the F103 6427 and GD32F130 profiles (breakaway: within ~10 %, set by the noise of the current loop).
The amps are those of the firmware: on a board whose current sense gain is wrong (6427: x1.39) R, tc, B, J and the
breakaway follow it; use the calibrated env (dt_f103_6427_cal). KV and the zero do not depend on it.

Safety: current limit lowered to --imax during the routines (MLC, restored at the end), heartbeat on (XH1, the board disables the motor if this script stops), run timeout kept (each run < 25 s,
the motor is disabled between runs), overcurrent / overspeed cuts kept, the script stops a run above --imax or
--vmax, ME0 at the end and on any error. Compensation D / DT and the zero angle are restored unless --apply.
Results: printed and written to --out (JSON).

  python tools/charac_run.py --env gd32f130 all [--imax 1.5] [--dt-imax 2] [--apply]
  python tools/charac_run.py --env esc1 --port COM8 all     (SWD reads through the ST-Link, commands on its COM port)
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
    def __init__(self, mem, imax, port=None):
        """port: serial port of the commands (ESC1: ST-Link virtual COM port), default RTT"""
        if port and port.lower() != "rtt" and not os.environ.get("BENCH_SIM"):
            import serial
            self.port = serial.Serial(port, 115200, timeout=0.1)
        else:
            self.port = RttPort(mem, timeout=0.1)
        self.mem, self.imax = mem, imax
        self.last_ping = 0
        self.grace_until = 0   # a run briefly disabled on purpose (ME0 ... ME1) until this time
        self.torn = 0          # reads still torn after the retries (firmware v7: seq_head != seq_tail)

    def cmd(self, c, t=0.3):
        self.port.write((c + "\n").encode())
        self.last_ping = time.perf_counter()
        end, out = time.perf_counter() + t, ""
        while time.perf_counter() < end:
            out += self.port.read(4096).decode(errors="replace")
            time.sleep(0.02)
        return out

    def ping(self):
        if time.perf_counter() - self.last_ping > 0.5:
            self.port.write(b"P\n")
            self.last_ping = time.perf_counter()

    def wait(self, s, vmax=None):
        """waits s seconds, pinging, and checks the run (fault, enabled, current, speed)"""
        self.sample(s, vmax=vmax)

    def sample(self, s, vmax=None, dv_stop=None):
        """reads dbg for s seconds (or until the speed changed by dv_stop rad/s), checks the run"""
        rows, end = [], time.perf_counter() + s
        while time.perf_counter() < end:
            # one dbg read spans ~22 loops on the ESC1 (32 us per word at 4 MHz SWD, loop 32 us, dbg_tear.py) and
            # ~1.4 on the F103: firmwares with dbg_snap give one consistent copy per request (3 probe accesses);
            # older ones the plain read (openloop then fits the lag between the currents and the voltage / angle)
            d = (self.mem.read_dbg_snapshot() if self.mem.has_snapshot else None) or self.mem.read_dbg()
            self.torn += d["torn"]
            vb = self.mem.read_vbus_rt()
            if vb is not None: d["vbus_rt"] = vb
            d["t"] = time.perf_counter()   # not time.time(): 15.6 ms steps on Windows (fluxzero KV +4 %, #92)
            if d["fault"] or (not d["enabled"] and time.perf_counter() > self.grace_until):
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
        end, last, still = time.perf_counter() + tmax, None, time.perf_counter()
        while time.perf_counter() < end:
            n = self.mem.read_dbg()["hall_count"]
            if n != last: last, still = n, time.perf_counter()
            if time.perf_counter() - still > 1.0: return True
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


# ---- inductance ----------------------------------------------------------------------------------------------------
def step_cut(t, y, n_fit=20):
    """one recorded step: the levels before / after (the first 1/8, the last 1/4 of the recording) and the samples
    from the last one before the jump (the first that moved more than half the step), n_fit loops. -> (t from that
    sample, y, level before, level after) or None"""
    n = len(y)
    lo, hi = np.mean(y[:max(3, n // 8)]), np.mean(y[-max(3, n // 4):])
    k = np.nonzero((y - (lo + hi) / 2) * np.sign(hi - lo) > 0)[0]
    k = k[k > 2]
    if len(k) == 0 or k[0] > 0.6 * n: return None
    k0 = k[0] - 1
    return t[k0:k0 + n_fit + 1] - t[k0], y[k0:k0 + n_fit + 1], lo, hi


def steps_tau(cuts):
    """common tau of all the steps, each with its own final level and amplitude (y = y_inf + A exp(-t/tau), the jump
    sample left out: the step falls inside its loop); a single 4-loop step with the F103 noise gave tau +45 %"""
    best = None
    for tau in np.geomspace(5e-5, 2e-2, 500):
        r = 0.0
        for tt, yy, _, _ in cuts:
            X = np.c_[np.exp(-tt / tau), np.ones(len(tt))][1:]
            sol = np.linalg.lstsq(X, yy[1:], rcond=None)[0]
            r += float(np.sum((X @ sol - yy[1:]) ** 2))
        if best is None or r < best[0]: best = (r, tau)
    return best[1]


def inductance(b, a):
    """voltage steps of the static vector along alpha (rotor aligned on it, so the d axis) between the amplitudes
    of ~0.5 and ~0.9 x --dt-imax, recorded at the loop rate (RN0: ia and the board time each loop): u = R_inc i + L
    di/dt along alpha, tau = L / R_inc with R_inc = du / di between the two steady levels (it includes the slope of
    the dead-time loss, so no model is needed). One step per recording (GD32F130: 100 samples, 22 ms), --l-steps
    steps up and down, one common tau. EXPERIMENTAL (not in all): on the F103 model L +10 % (tau up 2.7 / down 1.8 ms:
    the dead-time slope differs between the two levels), on the GD32F130 model unusable (tau ~3 loops, noise 0.2 A)."""
    print("inductance: voltage steps of the static vector, recorded each loop", flush=True)
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    imax0, b.imax = b.imax, a.dt_imax
    cuts, lv, ups = [], [], []
    b.cmd("P", 0.3)
    for c in ("D0", "DB0", "MC4", "MT0", f"M{math.radians(270) / a.pp:.5f}", "ME1"):
        b.cmd(c, 0.1)
    try:
        u_lo = ramp_until(b, 0.05, 0.5 * a.dt_imax, umax=a.umax)
        b.wait(1.0)
        u_hi = ramp_until(b, u_lo, 0.9 * a.dt_imax, umax=a.umax)
        b.cmd(f"DB{u_lo:.3f}", 0.05); b.wait(0.3)
        loop_s = mean(b.sample(0.1), "loop_us") * 1e-6
        dur = b.mem.rec_capacity * loop_s
        print(f"  steps {u_lo:.3f} <-> {u_hi:.3f} V, loop {loop_s * 1e6:.0f} us, recording {dur * 1e3:.0f} ms", flush=True)
        for k in range(2 * a.l_steps):
            u_from, u_to = (u_lo, u_hi) if k % 2 == 0 else (u_hi, u_lo)
            b.cmd("RN0", 0.0)
            time.sleep(0.2 * dur)
            b.cmd(f"DB{u_to:.3f}", 0.0)
            t_end = time.perf_counter() + max(2 * dur, 0.3)
            while time.perf_counter() < t_end and not b.mem.recording_done():
                b.ping(); time.sleep(0.01)
            rec = b.mem.read_recording()
            b.wait(max(0.1, 10 * dur / 50))
            if len(rec) < 20: continue
            t = (np.array([x["t_us"] for x in rec], float) - rec[0]["t_us"]) % 2 ** 32 * 1e-6
            r = step_cut(t, np.array([x["ia"] for x in rec]))
            if r is None:
                print("  step outside the recording, not used"); continue
            cuts.append(r); lv.append((u_from, u_to)); ups.append(k % 2 == 0)
    finally:
        b.cmd("DB0", 0.05); b.stop(); b.imax = imax0
    if len(cuts) < 2: raise RuntimeError("no usable step")
    r_inc = float(np.median([(u1 - u0) / (c[3] - c[2]) for (u0, u1), c in zip(lv, cuts)]))
    tau = steps_tau(cuts)
    tau_up = steps_tau([c for c, u in zip(cuts, ups) if u]); tau_dn = steps_tau([c for c, u in zip(cuts, ups) if not u])
    L = tau * r_inc
    if tau / loop_s < 4 or tau > 0.019:
        print(f"  WARNING: tau {tau * 1e3:.2f} ms = {tau / loop_s:.1f} loops: not resolved, L not usable")
    res = dict(L=L, tau=tau, R_inc=r_inc, tau_up=tau_up, tau_down=tau_dn, steps=len(cuts), loop_us=loop_s * 1e6)
    print(f"inductance: L {L * 1e3:.3f} mH (tau {tau * 1e3:.2f} ms = {tau / loop_s:.1f} loops, up {tau_up * 1e3:.2f} / down "
          f"{tau_dn * 1e3:.2f}; R_inc {r_inc:.3f} Ohm; {len(cuts)} steps)")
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
                    t_end = time.perf_counter() + a.settle
                    while time.perf_counter() < t_end and abs(mean(b.sample(0.3, vmax=a.vmax), "velocity") - v) > 0.1 * abs(v):
                        pass
                    b.wait(0.5, vmax=a.vmax)
                    # torque mode at iq = 0 without disabling: ME0 / ME1 at speed restarts the current PI from 0 V
                    # against the back-EMF (2.4 / 2.7 A peaks on the model, ~20 A possible on the board). The velocity
                    # PI is frozen first (P = I = 0: its output stays at the friction current), so that M0 and MC0 do
                    # not brake (M0 alone: a 1.5 A step, 2.2 A on one phase on the model) nor push (MC0 alone: the
                    # 9 rad/s target read as amps). id rises at the steady speed
                    b.cmd(f"XJ{idv:g}", 0.0); b.wait(0.3, vmax=a.vmax)
                    log = bool(b.mem.hall_edge_capacity) and not a.no_edge_log
                    if log: b.mem.read_hall_edges()   # starting point of the board's edge log
                    for c in ("MVP0", "MVI0", "M0", "MC0"):
                        b.cmd(c, 0.0)
                    rows, ev, t_end = [], [], time.perf_counter() + 10
                    while time.perf_counter() < t_end:
                        r = b.sample(0.02, vmax=a.vmax)
                        rows += r
                        if log: ev += b.mem.read_hall_edges()
                        if abs(mean(r, "velocity")) < a.coast_stop: break
                    # id off before the stop: near standstill the interpolated hall angle runs ahead of the rotor, id
                    # then pulls the rotor like a static vector (the GD32 model swung back to 1.4 rad/s, 2.2 A)
                    b.cmd("XJ0", 0.0)
                finally:
                    b.cmd("XJ0", 0.0); b.cmd("ME0", 0.05); b.cmd("M0", 0.05)
                    vp, vi = a.friction_pi.split("/"); b.cmd(f"MVP{vp}", 0.05); b.cmd(f"MVI{vi}", 0.05)
                t = np.array([x["t"] for x in rows]); t -= t[0]
                run = {k_: np.array([x[k_] for x in rows], float) for k_ in ("velocity", "iq", "id", "uq", "ud", "hall_count", "electrical_angle", "ia", "ib", "vbus_rt") if k_ in rows[0]}
                run.update(t=t, sign=sgn, id_target=idv, t_pc0=rows[0]["t"])
                if ev:   # board time of each hall edge [s, from its first edge] and its counter
                    run.update(edge_t=((np.array([e[0] for e in ev], float) - ev[0][0]) % 2 ** 32) * 1e-6,
                               edge_n=np.array([e[1] for e in ev], float))
                runs.append(run)
                te, th, _ = edges(run, a)
                print(f"  coast {v:+g} rad/s, id {idv:+g} A: {len(t)} reads, {len(te)} hall edges in {te[-1] if len(te) else 0:.2f} s, "
                      f"iq {np.mean(run['iq']):+.3f} A (sd {np.std(run['iq']):.3f}), id {np.mean(run['id']):+.3f} A"
                      + (f", Vbus {np.mean(run['vbus_rt']):.2f} V ({np.min(run['vbus_rt']):.2f}-{np.max(run['vbus_rt']):.2f})" if "vbus_rt" in run else ""), flush=True)
    return runs


def edges(r, a):
    """hall edges of one coast: time, mechanical angle [rad], and the reads up to that edge. The hall counter is
    exact (no lag), the velocity estimate is not: it lags by half an edge period or more while the wheel slows down
    (0.4 to 0.8 rad/s on the F103 model, KV -16 %). Edge time: from the board's edge log when the coast has one
    (time stamped in the interrupt, put on the PC time axis of the reads by edge_offset), else between the two reads
    around the change of the counter (reads ~4 ms apart on the F103 for edges ~8 ms apart at 9 rad/s)."""
    n, t = r["hall_count"], r["t"]
    k = np.nonzero(np.diff(n))[0] + 1
    d = np.diff(n)[k - 1]
    k = k[np.cumprod(np.sign(d) == np.sign(d[0])).astype(bool)] if len(k) else k   # up to the first step back
    te = (t[k - 1] + t[k]) / 2
    th = np.abs(n[k] - n[0]) * 2 * math.pi / (6 * a.pp) * r["sign"]   # (the counter may count backwards)
    if "edge_t" in r and len(r["edge_t"]) and len(k):
        off = edge_offset(r)
        if off is not None:   # the same edges (counter values) with their board times
            tb = {}   # first edge of each counter value (near standstill the counter steps back and forth)
            for c, t_ in zip(r["edge_n"].astype(int), r["edge_t"] + off): tb.setdefault(c, t_)
            keep = np.array([int(n[j]) in tb for j in k], bool)
            k, th = k[keep], th[keep]
            te = np.array([tb[int(n[j])] for j in k])
    return te, th, k


def edge_offset(r):
    """offset from the board's edge times to the PC times of the reads: each edge happened after the last read that
    did not see its counter value and before the first read that did, which bounds the offset (to ~1 ms on the F103).
    The median of these bounds' middles: the read latency jitters by ~0.5 ms, so the bounds of all edges do not
    always overlap, and a stray edge (bounce, step back) can be 100 ms off (board 6427, 16/12). None if no edge is
    bounded."""
    n, t = r["hall_count"], r["t"]
    s = np.sign(r["edge_n"][-1] - r["edge_n"][0]) or 1
    mid = []
    for tb, c in zip(r["edge_t"], r["edge_n"]):
        seen = np.nonzero(s * (n - c) >= 0)[0]
        if len(seen) and seen[0] > 0:
            mid.append((t[seen[0] - 1] + t[seen[0]]) / 2 - tb)
    return float(np.median(mid)) if mid else None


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
    directions cancel the current offsets). B is small (B x 8 rad/s ~ 0.1 tc): one mean iq of 2.5 s per speed scattered
    by ~+-0.005 A (the current loop, the hall angle), B by +-10 % on the GD32 model. Now --fr-time s per speed,
    --fr-repeat times, two speeds per run (run timeout)."""
    print("friction: steady speeds in velocity mode", flush=True)
    w, iq = [], []
    for rep in range(a.fr_repeat):
        for sgn in (1, -1):
            for pair in ((2, 4), (6, 8)) if rep % 2 == 0 else ((8, 6), (4, 2)):
                b.cmd("P", 0.5)
                for c in ("MT2", "MC1", f"M{pair[0] * sgn}", "ME1"):
                    b.cmd(c, 0.1)
                try:
                    for v in pair:
                        b.cmd(f"M{v * sgn}", 0.05)
                        b.wait(2.0, vmax=a.vmax)
                        r = b.sample(a.fr_time, vmax=a.vmax)
                        m, sd = abs(mean(r, "velocity")), float(np.std([x["velocity"] for x in r]))
                        ok = sd < 0.25 * m
                        print(f"  {v * sgn:+d} rad/s: {m:.2f} rad/s (sd {sd:.2f}), iq {mean(r, 'iq'):+.4f} A"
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
def free_coasts(b, a):
    """velocity mode up to --coast-speed, then ME0 (all MOSFETs off: no current below the rectification speed, ~46
    rad/s on the hoverboard motor): the wheel slows down on its friction alone. Hall edges time-stamped by the board
    (BoardMemory.read_hall_edges), or the counter polled where the firmware has no edge log. --coasts per direction."""
    runs = []
    log = bool(b.mem.hall_edge_capacity)
    for k in range(a.coasts):
        for sgn in (1, -1):
            if not b.standstill(): raise RuntimeError("the wheel does not stop")
            b.cmd("P", 0.3)
            v = sgn * a.coast_speed
            for c in ("MT2", "MC1", f"M{v:g}", "ME1"):
                b.cmd(c, 0.1)
            try:
                b.wait(1.0, vmax=a.vmax)
                t_end = time.perf_counter() + a.settle
                while time.perf_counter() < t_end and abs(mean(b.sample(0.3, vmax=a.vmax), "velocity") - v) > 0.1 * abs(v):
                    pass
                b.wait(0.5, vmax=a.vmax)
                if log: b.mem.read_hall_edges()    # drop the driven edges
                b.cmd("ME0", 0.0)
            finally:
                b.cmd("ME0", 0.02); b.cmd("M0", 0.02)
            edges_, still, t_off = [], time.perf_counter(), time.perf_counter()
            last = (time.perf_counter(), b.mem.read_dbg()["hall_count"])
            while time.perf_counter() - still < 0.5 and time.perf_counter() - t_off < 8:
                if log:
                    new = b.mem.read_hall_edges()
                    time.sleep(0.01)
                else:   # no edge log (GD32F130: no RAM for it): poll the counter, edge between the two reads
                    now, n = time.perf_counter(), b.mem.read_dbg()["hall_count"]
                    new = [(int(((now + last[0]) / 2 - t_off) * 1e6), n)] if n != last[1] else []
                    last = (now, n)
                if new: edges_ += new; still = time.perf_counter()
                b.ping()
            if len(edges_) < 6:
                print(f"  free coast {v:+g} rad/s: {len(edges_)} edges, not used"); continue
            t = (np.array([x[0] for x in edges_], float) - edges_[0][0]) % 2 ** 32 * 1e-6
            th = np.abs(np.array([x[1] for x in edges_], float) - edges_[0][1]) * 2 * math.pi / (6 * a.pp)
            keep = np.cumprod(np.r_[True, np.diff(th) > 0]).astype(bool)   # up to the first step back
            runs.append(dict(t=t[keep], th=th[keep], v=v))
            print(f"  free coast {v:+g} rad/s: {keep.sum()} edges in {t[keep][-1]:.2f} s", flush=True)
    return runs


def free_coast_fit(runs, beta):
    """J dw/dt = -tc - B w, b = B/J = beta a, a = tc/J: theta(t) = (w0 + 1/beta)(1 - e^-bt)/b - t/beta + theta0 (the
    first edge is at t = 0 but theta0 is free: the edge times are exact, not the first angle). Grid on a, w0 and
    theta0 per coast by least squares -> a"""
    best = None
    for aa in np.geomspace(0.3, 300, 2000):
        bb = beta * aa
        r = 0.0
        for c in runs:
            t, th = c["t"], c["th"]
            e = (1 - np.exp(-bb * t)) / bb
            X = np.c_[e, np.ones(len(t))]
            y = th + (t - e) / beta     # th = w0 e + e/beta - t/beta + th0
            sol = np.linalg.lstsq(X, y, rcond=None)[0]
            r += float(np.sum((X @ sol - y) ** 2))
        if best is None or r < best[0]: best = (r, aa)
    return best[1]


def free_coast_fit2(runs):
    """same model, a = tc/J and b = B/J both free (grid): -> a, b"""
    best = None
    for bb in np.linspace(0.005, 3.0, 300):
        for aa in np.geomspace(0.3, 300, 300):
            r = 0.0
            for c in runs:
                t, th = c["t"], c["th"]
                e = (1 - np.exp(-bb * t)) / bb
                X = np.c_[e, np.ones(len(t))]
                y = th + aa * (t - e) / bb
                sol = np.linalg.lstsq(X, y, rcond=None)[0]
                r += float(np.sum((X @ sol - y) ** 2))
            if best is None or r < best[0]: best = (r, aa, bb)
    return best[1], best[2]


def inertia(b, a, kt, tc, B):
    """free coasts (no current: no current sense error, no current loop in the torque; the coasts at iq 0 + id of
    fluxzero gave J within +-7 % on the models), with tc and B from the friction step: J = tc / (tc/J)"""
    print(f"inertia: free coasts (ME0) from +-{a.coast_speed:g} rad/s", flush=True)
    runs = free_coasts(b, a)
    if not runs: raise RuntimeError("no usable coast")
    aa = free_coast_fit(runs, B / tc)
    per = [tc / free_coast_fit([r], B / tc) for r in runs]
    a2, b2 = free_coast_fit2(runs)
    print(f"  (a, b free: tc/J {a2:.2f}, B/J {b2:.3f} -> J {tc / a2:.5f}, B {b2 * tc / a2:.5f})")
    res = dict(J=float(tc / aa), tc_over_J=float(aa), J_per_coast=[float(x) for x in per], B_coast=float(b2 * tc / a2))
    print(f"inertia: tc/J {aa:.2f} 1/s^2 -> J {tc / aa:.5f} kg m^2 (per coast {', '.join(f'{x:.5f}' for x in per)})")
    return res


# ---- breakaway -----------------------------------------------------------------------------------------------------
def ba_ramp(b, a, kt, tc, sgn):
    """torque mode at standstill, current ramp from 0.9 x tc / Kt at --ba-rate x tc / Kt per second until the hall
    counter moves by one edge and stays there 0.1 s (not a rotor rocking on an edge). -> current at that moment"""
    i_tc = tc / kt
    r_a = a.ba_rate * i_tc                          # A/s
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    b.cmd("P", 0.3)
    for c in ("MT2", "MC0", f"M{sgn * 0.9 * i_tc:.4f}", "ME1"):
        b.cmd(c, 0.1)
    i_det, moved = None, None
    try:
        b.wait(0.5, vmax=a.vmax)
        n0, t0 = b.mem.read_dbg()["hall_count"], time.perf_counter()
        i = 0.9 * i_tc
        while i < min(1.6 * i_tc, a.imax) and time.perf_counter() - t0 < 22:
            i = 0.9 * i_tc + r_a * (time.perf_counter() - t0)
            b.cmd(f"M{sgn * i:.4f}", 0.0)
            n = b.sample(0.03, vmax=a.vmax)[-1]["hall_count"]
            if n != n0 and moved is None:
                moved = (i, time.perf_counter())
            elif n == n0:
                moved = None
            if moved and time.perf_counter() - moved[1] > 0.1:
                i_det = moved[0]; break
    finally:
        b.cmd("M0", 0.0); b.stop()
    return i_det, i


def breakaway(b, a, kt, tc):
    """--ba-repeat ramps, alternately in each direction; median and spread. On the model a static friction 1.3 x tc
    was found within -6 ... +14 % per ramp (F103) and -4 ... +6 % (GD32): the noise of the current loop decides when
    the friction gives way. A breakaway within ~10 % of tc means no static friction above tc was seen."""
    print(f"breakaway: torque ramps at standstill (x{a.ba_repeat})", flush=True)
    found = []
    for k in range(a.ba_repeat):
        sgn = 1 if k % 2 == 0 else -1
        i_det, i_last = ba_ramp(b, a, kt, tc, sgn)
        print(f"  {'+' if sgn > 0 else '-'}: " + (f"{i_det:.3f} A" if i_det else f"no motion up to {i_last:.3f} A"), flush=True)
        if i_det: found.append(i_det)
    if not found:
        return dict(breakaway_a=None)
    m = float(np.median(found))
    res = dict(breakaway_a=m, breakaway_nm=float(kt * m), ramps_a=found)
    print(f"breakaway: {m:.3f} A = {kt * m:.4f} Nm ({kt * m / tc:.2f} x tc; ramps {min(found):.3f} ... {max(found):.3f} A)")
    return res


# R_ds_on [Ohm] of the low side MOSFETs on the R_ds_on boards: the sense resistance of the env (CS_SHUNT 0.008 by
# default; the 6427 calibrated env: the measured per phase values, A 0.0108, B 0.0114)

# ---- open loop (boards without a rotor sensor: ESC1) ---------------------------------------------------------------
def ol_point(rows, a, dt, I, w):
    """one steady open loop point: per read, E0 = V - loss(i) - R i in the frame of the open loop angle (complex
    d + jq), V the controllers' output (ud, uq), the dead-time loss from the deadtime fit (compensation off); ol_fit
    takes off the j we L i term for each trial L."""
    th = np.array([r["electrical_angle"] for r in rows])
    ia, ib, ic = (np.array([r[k] for r in rows]) for k in ("ia", "ib", "ic"))
    if not np.any(ic):   # two shunt boards (F103: CS_PINS C _NC) report ic 0: rebuild it (a 0 ic gives 2/3 of i)
        ic = -ia - ib
    v = np.array([r["ud"] for r in rows]) + 1j * np.array([r["uq"] for r in rows])
    i_al, i_be = (2 * ia - ib - ic) / 3, (ib - ic) / S3      # amplitude invariant, 3 shunts
    c, s = np.cos(th), np.sin(th)
    i = (i_al * c + i_be * s) + 1j * (-i_al * s + i_be * c)
    g = g_loss(np.c_[ia, ib, ic], dt["i0"]) * dt["Ud"]
    l_al, l_be = (2 * g[:, 0] - g[:, 1] - g[:, 2]) / 3, (g[:, 1] - g[:, 2]) / S3
    loss = (l_al * c + l_be * s) + 1j * (-l_al * s + l_be * c)
    return dict(I=I, w=w, we=w * a.pp, e0=v - loss - dt["R"] * i, v=v, i=i, i_mean=complex(np.mean(i)),
                v_mean=complex(np.mean(v)), n=len(rows))


def ol_fit(pts, a, L_fixed=None, D_fixed=None):
    """psi, L and the read delay. The back-EMF magnitude |E| = |V e^(-j we D) - loss - (R + j we L) i| (mean over the
    reads of a point) equals psi |we| at every speed and current, whatever the load angle: L by a grid, psi by least
    squares. D: the voltage of a read is applied after its currents were sampled (loop + PWM, ~80 us on the ESC1
    model), which turns V by we D against i; it leaves |E| almost unchanged but tilts the torque current at the high
    currents (B -18 % with D = 0 on the model). D is the one that makes the torque at each speed independent of the
    current amplitude. Torque current: the part of i along E, Kt iq = tc + B w at the imposed speed (the speed swings
    around it in open loop, the means hold)."""
    x = np.array([abs(p["we"]) for p in pts])
    ws = np.array([p["w"] for p in pts])

    def emf(p, L, D):
        return p["e0"] + p["v"] * (np.exp(-1j * p["we"] * D) - 1) - 1j * p["we"] * L * p["i"]

    def fit_L(D):
        if L_fixed is not None: return L_fixed
        def resid(L):
            m = np.array([np.mean(np.abs(emf(p, L, D))) for p in pts])
            return float(np.sum((m - (m @ x / (x @ x)) * x) ** 2))
        L = min(np.linspace(0, 2e-3, 201), key=resid)
        return min(np.linspace(max(0, L - 1e-5), L + 1e-5, 21), key=resid)

    def torque(L, D):
        m = np.array([np.mean(np.abs(emf(p, L, D))) for p in pts])
        psi = float(m @ x / (x @ x))
        iq = np.array([np.mean(np.real(p["i"] * np.conj(e)) / np.abs(e)) for p in pts for e in [emf(p, L, D)]])
        tq = 1.5 * a.pp * psi * iq * np.sign(ws) ** 2   # E and the torque change sign together with the speed
        spread = float(np.sqrt(np.mean([np.var(tq[ws == w]) for w in set(ws)])))
        return spread, psi, m, tq

    cands = []
    for D in ([D_fixed] if D_fixed is not None else np.arange(0, 400e-6, 10e-6)):
        L = fit_L(D)
        cands.append((torque(L, D)[0], D, L))
    _, D, L = min(cands)
    spread, psi, m, tq = torque(L, D)
    kt = 1.5 * a.pp * psi
    B, tc = np.polyfit(np.abs(ws), tq, 1)
    return dict(psi=psi, L=float(L), delay_us=float(D * 1e6), kv=1 / (psi * a.pp * S3 * 0.104719755), kt=kt,
                tc=float(tc), B=float(B), torque_spread=spread, emf_rel_resid=float(np.std(m / (psi * x) - 1)),
                speeds=ws.tolist(), currents=[p["I"] for p in pts], torque=tq.tolist())


OL_RAW = ("t", "ia", "ib", "ic", "ud", "uq", "electrical_angle", "velocity", "vbus_rt")


def openloop(b, a, dt):
    """sensorless boards (ESC1): open loop with the current controllers (MC3 MT2, compensation off): a current vector
    of amplitude MLC turns at imposed speeds +-(--ol-speeds), for each amplitude of --ol-currents. The rotor follows
    at the imposed speed (no sensor needed), with the load angle its friction needs. KV and L from the back-EMF
    magnitude (ol_fit), then tc and B from the torque current. Needs R and the dead-time loss (deadtime step).
    Voltage mode was tried first: with R ~0.18 Ohm the current is set by the small difference between the voltage and
    the back-EMF (0.1 V error = 0.5 A), the model lost step or hit the overcurrent cut."""
    speeds = [float(x) for x in a.ol_speeds.split(",")]
    currents = [float(x) for x in a.ol_currents.split(",")]
    if max(currents) > a.imax: raise RuntimeError("--ol-currents above --imax")
    print(f"openloop: current vector {currents} A at imposed speeds +-{speeds} rad/s", flush=True)
    pts = []
    for sgn in (1, -1):
        for v in speeds:
            w = sgn * v
            if not b.standstill(): raise RuntimeError("the wheel does not stop")
            b.cmd("P", 0.3)
            for c in ("D0", "M0", "MT2", "MC3", "MLC0.05", "ME1"):
                b.cmd(c, 0.05)
            try:
                # pull the rotor in at standstill, then the speed ramp at --ol-accel
                for k in range(1, 6):
                    b.cmd(f"MLC{currents[0] * k / 5:.3f}", 0.0); b.wait(0.15)
                b.wait(0.8)
                n = max(1, int(round(abs(w) / a.ol_accel / 0.1)))
                for k in range(1, n + 1):
                    b.cmd(f"M{w * k / n:.4f}", 0.0); b.wait(0.1)
                for I in currents:
                    b.cmd(f"MLC{I:.3f}", 0.05)
                    b.wait(a.ol_settle)
                    rows_ = b.sample(a.ol_dwell)
                    p = ol_point(rows_, a, dt, I, w)
                    p["raw"] = {k: np.array([r.get(k, np.nan) for r in rows_]) for k in OL_RAW}
                    if "vbus_rt" in rows_[0]: p["vbus_rt"] = float(np.mean([x["vbus_rt"] for x in rows_]))
                    pts.append(p)
                    e = np.abs(p["e0"])
                    print(f"  {w:+.1f} rad/s, {I:.2f} A: i d {p['i_mean'].real:+.3f} q {p['i_mean'].imag:+.3f} A, "
                          f"u d {p['v_mean'].real:+.3f} q {p['v_mean'].imag:+.3f} V, |E| (L 0) {np.mean(e):.3f} V "
                          f"sd {np.std(e):.3f} ({p['n']} reads)" + (f", Vbus {p['vbus_rt']:.2f} V" if "vbus_rt" in p else ""), flush=True)
                # back to standstill with the vector on (a disable at speed would let the wheel coast)
                b.cmd(f"MLC{currents[0]:.3f}", 0.05)
                for k in range(n - 1, -1, -1):
                    b.cmd(f"M{w * k / n:.4f}", 0.0); b.wait(0.1)
                b.wait(0.5)
            finally:
                b.cmd("M0", 0.05); b.stop()
    res = ol_fit(pts, a, L_fixed=getattr(a, "ol_L", None))
    res["_raw"] = dict(dt=dt, pts=[dict(I=p["I"], w=p["w"], **p["raw"]) for p in pts])
    print(f"openloop: KV {res['kv']:.2f}, Kt {res['kt']:.4f} Nm/A, L {res['L'] * 1e3:.3f} mH, tc {res['tc']:.4f} Nm, "
          f"B {res['B']:.5f} Nm s/rad, read delay {res['delay_us']:.0f} us (|E| / psi we residual sd {res['emf_rel_resid'] * 100:.2f} %, {len(pts)} points)")
    return res

RDS_BY_ENV = {"dt_f103_6427_cal": 0.0111}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("step", choices=["deadtime", "openloop", "inductance", "fluxzero", "friction", "inertia", "breakaway", "all"])
    p.add_argument("--env", default="gd32f130")
    p.add_argument("--port", default="rtt", help='commands: "rtt" (GD32, F103) or the serial port (ESC1, e.g. COM8)')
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
    p.add_argument("--no-edge-log", action="store_true", help="fluxzero: edge times from the reads, not the board's edge log")
    p.add_argument("--coast-id", type=float, default=1.0, help="d current during the coasts [A] (no torque), within --imax")
    p.add_argument("--l-steps", type=int, default=8, help="inductance: steps up and down")
    p.add_argument("--fr-time", type=float, default=4.0, help="friction: averaging time per speed [s]")
    p.add_argument("--fr-repeat", type=int, default=2, help="friction: passes over the speeds")
    p.add_argument("--ba-rate", type=float, default=0.03, help="breakaway ramp [x tc/Kt per s]")
    p.add_argument("--ba-repeat", type=int, default=4, help="breakaway ramps (alternate directions)")
    p.add_argument("--friction-pi", default="0.2/0.3", help="velocity PI P/I during the velocity mode runs (restored after)")
    p.add_argument("--kt", type=float, help="Kt [Nm/A] if fluxzero is not run")
    p.add_argument("--tc", type=float); p.add_argument("--B", type=float)
    p.add_argument("--setup", default="", help="bench commands before the routines, comma separated (e.g. ST1,SV5)")
    p.add_argument("--apply", action="store_true", help="keep the measured D, DT and zero angle")
    p.add_argument("--ol-speeds", default="2,4,6,8", help="openloop: imposed speeds, both directions [rad/s]")
    p.add_argument("--ol-currents", default="0.7,1.0,1.3", help="openloop: current vector amplitudes [A], within --imax")
    p.add_argument("--ol-accel", type=float, default=2.0, help="openloop: speed ramp [rad/s^2]")
    p.add_argument("--ol-settle", type=float, default=1.5, help="openloop: wait after each voltage step [s]")
    p.add_argument("--ol-dwell", type=float, default=2.0, help="openloop: averaging time per point [s]")
    p.add_argument("--ol-L", type=float, help="openloop: phase inductance fixed [H] (e.g. Ld of an LCR meter) instead of fitted")
    p.add_argument("--dt-json", help="openloop without deadtime: results file of an earlier deadtime run")
    p.add_argument("--out", default="charac_results.json")
    a = p.parse_args()
    if a.imax > 2.0 or a.dt_imax > 2.0: sys.exit("--imax / --dt-imax above 2 A: ask first (CLAUDE.md)")
    if abs(a.coast_id) > a.imax: sys.exit("--coast-id above --imax")
    if a.rds is None and a.env in RDS_BY_ENV:
        a.rds = RDS_BY_ENV[a.env]
    elif a.rds is None and ("gd32" in a.env or "f103" in a.env):
        a.rds = 0.008
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    res, runs = {}, None
    with BoardMemory(elf) as mem:
        b = Bench(mem, a.imax, a.port)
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
            # inductance: experimental, not in all (F103 model +10 %, GD32F130 model unusable: tau ~3 loops)
            # all: sensorless boards (no hall counter, ESC1) take the open loop step in place of the hall based ones
            if a.step != "all": steps = [a.step]
            elif "hall_count" in mem.read_dbg() and not a.env.startswith("esc1"):
                steps = ["deadtime", "fluxzero", "friction", "inertia", "breakaway"]
            else: steps = ["deadtime", "openloop"]
            if "deadtime" in steps:
                res["deadtime"] = deadtime(b, a)
            if "openloop" in steps:
                dtr = res.get("deadtime")
                if dtr is None:
                    if not a.dt_json: raise RuntimeError("openloop needs R and the dead-time loss: run deadtime or give --dt-json")
                    with open(a.dt_json) as f: dtr = json.load(f)["deadtime"]
                res["openloop"] = openloop(b, a, dtr)
            if "inductance" in steps:
                res["inductance"] = inductance(b, a)
            if res.get("deadtime"):
                b.cmd(f"D{res['deadtime']['Ud']:.3f}"); b.cmd(f"DT{res['deadtime']['DT']:.3f}")
            elif d0 == d0:
                b.cmd(f"D{d0}")
            vp, vi = (float(x) for x in a.friction_pi.split("/"))
            b.cmd(f"MVP{vp}"); b.cmd(f"MVI{vi}")   # steady speeds need a soft PI (the default one cycles at 2 rad/s)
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
                res["inertia"] = inertia(b, a, kt, fr["tc"], fr["B"])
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
    ol_raw = res.get("openloop", {}).pop("_raw", None)
    print_summary(res)
    if b.torn: print(f"note: {b.torn} dbg reads torn (the read overlapped firmware updates: currents, voltage and angle "
                     "of different loops; openloop fits the lag)")
    with open(a.out, "w") as f:
        json.dump(res, f, indent=1)
    if ol_raw:   # raw reads of each openloop point, to refit a board run offline
        np.savez(os.path.splitext(a.out)[0] + "_ol.npz", dt=json.dumps(ol_raw["dt"]),
                 **{f"{k}{j}": v for j, r in enumerate(ol_raw["pts"]) for k, v in r.items()})
    if runs:   # raw coasts of fluxzero, for a later look at the fit (one key per signal and coast)
        np.savez(os.path.splitext(a.out)[0] + "_coasts.npz",
                 **{f"{k}{j}": r[k] for j, r in enumerate(runs) for k in ("t", "velocity", "iq", "id", "uq", "ud", "hall_count",
                                                                          "electrical_angle", "ia", "ib", "vbus_rt", "edge_t", "edge_n") if k in r},
                 sign=[r["sign"] for r in runs], id_target=[r["id_target"] for r in runs])
    print(f"results: {a.out}")


def print_summary(res):
    """one line per motor value"""
    dt, fz, fr, ji, ba, ol = (res.get(k, {}) for k in ("deadtime", "fluxzero", "friction", "inertia", "breakaway", "openloop"))
    out = []
    if dt: out.append(f"R {dt['R_motor'] if dt.get('R_motor') is not None else dt['R']:.4f} Ohm"
                      + ("" if dt.get("R_motor") is not None else " (with the MOSFET)") + f", D {dt['Ud']:.3f} V, DT {dt['DT']:.3f} A")
    if fz: out.append(f"KV {fz['kv']:.2f}, Kt {fz['kt']:.4f} Nm/A, zero error {fz['zero_error_deg']:+.1f} deg el. (hall coasts)")
    if ol: out.append(f"KV {ol['kv']:.2f}, Kt {ol['kt']:.4f} Nm/A, L {ol['L'] * 1e3:.3f} mH, tc {ol['tc']:.4f} Nm, "
                      f"B {ol['B']:.5f} Nm s/rad (open loop)")
    if fr: out.append(f"tc {fr['tc']:.4f} Nm, B {fr['B']:.5f} Nm s/rad")
    if ji: out.append(f"J {ji['J']:.5f} kg m^2")
    if ba.get("breakaway_nm"): out.append(f"breakaway {ba['breakaway_nm']:.4f} Nm")
    if out: print("summary: " + "; ".join(out))


if __name__ == "__main__":
    main()
