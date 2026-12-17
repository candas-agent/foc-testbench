#!/usr/bin/env python3
"""
Voltage applied by the inverter in open loop, read on the scope, against the voltage the firmware commands
(Candas1/simplefoc-work#93). THE MOTOR MOVES: only with the owner next to the bench (CLAUDE.md).

Each point: the charac_run.py openloop sequence (current vector MLC turning at an imposed speed, MC3 MT2, dead-time
compensation off), then, once steady, the scope captures the three phase voltages (12 divisions, forced trigger) while
the dbg is read (ud, uq, currents). Motor stopped (ramp down, ME0) before the scope data is read out.

Analysis: line voltages AB, BC, CA from the calibrated channels (tools/rigol_cal.json at the V/div used), their
fundamental at the electrical frequency (least squares, frequency refined around the imposed one), as a phase peak
(V_ll / sqrt(3)) -> compared with
  - |u|          the commanded voltage (|mean of ud + j uq| over the reads, SUPPLY_VOLTAGE scaling of the firmware),
  - |u - loss|   the commanded voltage minus the dead-time loss of the deadtime fit (--dt-json), as charac_run
                 openloop assumes the inverter applies.
applied / |u - loss| = 1 means the inverter model of openloop is right (the KV gap of #93 is then motor side);
below 1 means the inverter applies less than assumed (the gap is inverter side).

Wiring (as bemf_coast.py): probes x10 on phases A, B, C (CH1, CH2, CH3), probe grounds on the supply minus ONLY.
Scope at 5 V/div, offset --offs (default -15 V: 26 V bus within the screen, calibrated setting).

  python tools/ol_scope.py --env dt_f103_6427_cal_cs --elf <elf> --dt-json <charac json with "deadtime"> \
      [--points 8:1.0,-8:1.0,4:1.0] [--ip 169.254.58.173]
  virtual bench: simfw_f103_combo serve=5555 scpi=5556, then
     BENCH_SIM=127.0.0.1:5555 python tools/ol_scope.py --ip 127.0.0.1 --scope-port 5556 --env dt_f103_6427_cal ...
  analysis only: python tools/ol_scope.py --csv <capture.csv> --meta <capture.json>

Safety: current limit = the point's current (<= --imax, max 2 A), heartbeat on (XH1), run timeout and the board
cuts kept, the reads check the phase current and the speed, ME0 at the end of each point and on any error.
"""
import argparse
import json
import math
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bemf_coast import apply_cal, set_vertical, CAL_FILE   # noqa: E402

S3 = math.sqrt(3)


# ------------------------------------------------------------------------------------------------ analysis
def fundamental(t, v, f0, rel=0.01, n=81):
    """amplitude, frequency of the sine at ~f0 that fits v best (least squares with an offset); frequency by a grid
    of +-rel around f0, then a finer one"""
    def fit(f):
        w = 2 * np.pi * f
        A = np.c_[np.cos(w * t), np.sin(w * t), np.ones_like(t)]
        c, res, *_ = np.linalg.lstsq(A, v, rcond=None)
        r = float(res[0]) if len(res) else float(np.sum((A @ c - v) ** 2))
        return r, math.hypot(c[0], c[1])
    best = f0
    for span in (rel, rel / 20):
        grid = np.linspace(best * (1 - span), best * (1 + span), n)
        best = min(grid, key=lambda f: fit(f)[0])
    return fit(best)[1], best


def decimate(t, chs, k):
    """mean over blocks of k samples (the PWM is then averaged over k / fs; the fundamental is unchanged as long as
    k / fs is far below the electrical period)"""
    m = len(t) // k * k
    return t[:m].reshape(-1, k).mean(1), [c[:m].reshape(-1, k).mean(1) for c in chs]


def analyze(t, chs, f_el, pwm_hz=16000.0):
    """phase-peak fundamental of the three line voltages (V_ll peak / sqrt 3) and the fitted frequency"""
    fs = 1 / (t[1] - t[0])
    k = max(1, int(fs / pwm_hz))   # one PWM period per block: the PWM is averaged out
    tt, cc = decimate(t, chs, k)
    lines = {"AB": cc[0] - cc[1], "BC": cc[1] - cc[2], "CA": cc[2] - cc[0]}
    out = {}
    for name, v in lines.items():
        amp, f = fundamental(tt, v, f_el)
        out[name] = dict(phase_peak=amp / S3, f=f)
    out["mean"] = float(np.mean([out[k_]["phase_peak"] for k_ in ("AB", "BC", "CA")]))
    out["cycles"] = float((t[-1] - t[0]) * f_el)
    return out


def commanded(rows, dt):
    """mean |u| and mean |u - loss| (the dead-time loss of the deadtime fit, per read, as charac_run.ol_point)"""
    from charac_run import g_loss
    th = np.array([r["electrical_angle"] for r in rows])
    ia, ib, ic = (np.array([r[k] for r in rows]) for k in ("ia", "ib", "ic"))
    if not np.any(ic):
        ic = -ia - ib
    v = np.array([r["ud"] for r in rows]) + 1j * np.array([r["uq"] for r in rows])
    c, s = np.cos(th), np.sin(th)
    g = g_loss(np.c_[ia, ib, ic], dt["i0"]) * dt["Ud"]
    l_al, l_be = (2 * g[:, 0] - g[:, 1] - g[:, 2]) / 3, (g[:, 1] - g[:, 2]) / S3
    loss = (l_al * c + l_be * s) + 1j * (-l_al * s + l_be * c)
    i_al, i_be = (2 * ia - ib - ic) / 3, (ib - ic) / S3
    i = (i_al * c + i_be * s) + 1j * (-i_al * s + i_be * c)
    # |mean| (not mean ||): the scope fits one sinusoid at a fixed frequency, the mean phasor in the open-loop frame
    return dict(u=float(np.abs(np.mean(v))), u_loss=float(np.abs(np.mean(v - loss))),
                loss=float(np.abs(np.mean(loss))), i_d=float(np.mean(i).real), i_q=float(np.mean(i).imag),
                vbus_rt=float(np.mean([r["vbus_rt"] for r in rows])) if "vbus_rt" in rows[0] else None, n=len(rows))


def report(meta, res):
    c = meta["cmd"]
    print(f"{meta['w']:+5.1f} rad/s {meta['I']:.2f} A: applied (scope) {res['mean']:.4f} V phase peak "
          f"(AB {res['AB']['phase_peak']:.4f} BC {res['BC']['phase_peak']:.4f} CA {res['CA']['phase_peak']:.4f}, "
          f"f {res['AB']['f']:.3f} Hz, {res['cycles']:.1f} cycles)", flush=True)
    print(f"      commanded |u| {c['u']:.4f} V, minus dead-time loss {c['u_loss']:.4f} V (loss {c['loss']:.3f} V); "
          f"applied / |u| {res['mean'] / c['u']:.4f}, applied / |u - loss| {res['mean'] / c['u_loss']:.4f}"
          + (f", Vbus {c['vbus_rt']:.2f} V" if c.get("vbus_rt") else "") + f" ({c['n']} reads)", flush=True)


# ------------------------------------------------------------------------------------------------ bench
def run_point(b, sc, a, w, I, nch, folder, dt):
    from bemf_capture import read_channel
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    b.cmd("P", 0.3)
    for c in ("D0", "M0", "MT2", "MC3", "MLC0.05", "ME1"):
        b.cmd(c, 0.05)
    rows = []
    try:
        for k in range(1, 6):   # pull the rotor in at standstill, then the speed ramp (as charac_run openloop)
            b.cmd(f"MLC{I * k / 5:.3f}", 0.0); b.wait(0.15)
        b.wait(0.8)
        n = max(1, int(round(abs(w) / a.accel / 0.1)))
        for k in range(1, n + 1):
            b.cmd(f"M{w * k / n:.4f}", 0.0); b.wait(0.1)
        b.wait(a.settle)
        # arm, let the 12 divisions before the trigger fill (the Rigol ignores :TFOR until then: bench 17/12),
        # reading dbg meanwhile (fault / current / speed checks of Bench.sample), then force the trigger until STOP
        sc.write(":SING")
        rows = b.sample(12 * a.tdiv + 0.5, vmax=a.vmax)
        t0 = time.perf_counter()
        sc.write(":TFOR")
        while sc.query(":TRIG:STAT?") != "STOP":
            if time.perf_counter() - t0 > 2.0: raise RuntimeError("scope not stopped 2 s after :TFOR")
            b.sample(0.1, vmax=a.vmax)
            sc.write(":TFOR")
        for k in range(n - 1, -1, -1):   # back to standstill with the vector on
            b.cmd(f"M{w * k / n:.4f}", 0.0); b.wait(0.1)
        b.wait(0.5)
    finally:
        b.cmd("M0", 0.05); b.stop()
    # read the scope with the motor off
    npts = int(float(sc.query(":ACQ:MDEP?")))
    chs = []
    for ch in range(1, nch + 1):
        t, vc, _ = read_channel(sc, ch, npts)
        chs.append(vc)
    m = min(len(c) for c in chs)
    t, chs = t[:m], [c[:m] for c in chs]
    k = 1
    while os.path.exists(os.path.join(folder, f"ol_scope_{k}.csv")): k += 1
    path = os.path.join(folder, f"ol_scope_{k}.csv")
    np.savetxt(path, np.column_stack([t] + chs), delimiter=",", comments="",
               header=",".join(["t"] + [f"ch{c}_V" for c in range(1, nch + 1)]), fmt=["%.9g"] + ["%.4g"] * nch)
    meta = dict(w=w, I=I, pp=a.pp, dt=dt, vdiv=a.vdiv, offs=a.offs, pwm_hz=a.pwm, cmd=commanded(rows, dt), file=path,
                reads={k_: [float(r.get(k_, np.nan)) for r in rows] for k_ in
                       ("t", "ia", "ib", "ic", "ud", "uq", "electrical_angle", "velocity", "vbus_rt")})
    with open(path[:-4] + ".json", "w") as f:
        json.dump(meta, f)
    return t, chs, meta


def run_bench(a):
    from bemf_capture import Scope
    from board_mem import BoardMemory
    from charac_run import Bench
    pts = [(float(p.split(":")[0]), float(p.split(":")[1])) for p in a.points.split(",") if p]
    if max(I for _, I in pts) > a.imax or a.imax > 2.0: sys.exit("point current above --imax, or --imax above 2 A")
    if max(abs(w) for w, _ in pts) > a.vmax - 2: sys.exit("point speed too close to --vmax")
    with open(a.dt_json) as f: dt = json.load(f)["deadtime"]
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    folder = a.outdir or os.path.join("C:/Dev/data", time.strftime("%Y-%m-%d"))
    os.makedirs(folder, exist_ok=True)
    nch = 3
    sc = Scope(a.ip, a.scope_port)
    print(sc.query("*IDN?"))
    sc.write(":RUN")
    set_vertical(sc, nch, a.vdiv, a.offs)
    sc.write(":CHAN4:DISP ON")   # trigger on the unused CH4: only :TFOR triggers (bemf_coast.py, Rigol trap)
    for c in (":CHAN4:SCAL 1", ":CHAN4:OFFS 0", f":ACQ:MDEP {a.mdep}", ":TIM:MODE MAIN", f":TIM:MAIN:SCAL {a.tdiv:g}",
              f":TIM:MAIN:OFFS {-6 * a.tdiv:g}", ":TRIG:MODE EDGE", ":TRIG:EDG:SOUR CHAN4", ":TRIG:EDG:SLOP POS",
              ":TRIG:EDG:LEV 4", ":TRIG:SWE SING"):
        sc.write(c)
    src = sc.query(":TRIG:EDG:SOUR?")
    if src.upper() not in ("CHAN4", "CHANNEL4"):
        sc.close(); sys.exit(f"trigger source {src}, not CHAN4")
    print(f"scope: 3 channels, {a.vdiv:g} V/div offset {a.offs:g} V, {a.tdiv:g} s/div, memory {a.mdep}", flush=True)
    results, err = [], None
    with BoardMemory(elf) as mem:
        b = Bench(mem, a.imax, a.port)
        time.sleep(0.2); b.port.reset_input_buffer()
        lc0 = b.value("MLC", r"curr: (-?[\d.]+)")
        d0 = b.value("D", r"comp \[V\]: (-?[\d.]+)")
        try:
            if not lc0 == lc0: raise RuntimeError("current limit not read")
            for c in ("ME0", "VO", "XF0", "XC", "XH1"):
                b.cmd(c, 0.1)
            for w, I in pts:
                t, chs, meta = run_point(b, sc, a, w, I, nch, folder, dt)
                chs, cal = apply_cal(chs, a.vdiv, None if a.no_cal else CAL_FILE)
                res = analyze(t, chs, abs(w) * a.pp / (2 * np.pi), a.pwm)
                res.update(scope_cal=cal is not None)
                report(meta, res)
                results.append(dict(meta={k: v for k, v in meta.items() if k != "reads"}, res=res))
        except RuntimeError as e:
            err = e; print(f"ABORT: {e}", flush=True)
        finally:
            b.cmd("ME0", 0.2); b.cmd("M0")
            if lc0 == lc0: b.cmd(f"MLC{lc0:.3f}")
            if d0 == d0: b.cmd(f"D{d0}")
            for c in ("MT2", "MC1", "XH0"):
                b.cmd(c, 0.1)
    sc.close()
    return results, err


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="dt_f103_6427_cal")
    p.add_argument("--elf"); p.add_argument("--port", default="rtt")
    p.add_argument("--ip", default="169.254.58.173"); p.add_argument("--scope-port", type=int, default=5555)
    p.add_argument("--dt-json", help="results file with the deadtime fit (charac_run.py deadtime / all)")
    p.add_argument("--points", default="8:1.0,-8:1.0,4:1.0", help="speed[rad/s]:current[A], comma separated")
    p.add_argument("--imax", type=float, default=1.5)
    p.add_argument("--vmax", type=float, default=12.0)
    p.add_argument("--accel", type=float, default=2.0, help="speed ramp [rad/s^2]")
    p.add_argument("--settle", type=float, default=2.0, help="wait at speed before the capture [s]")
    p.add_argument("--vdiv", type=float, default=5.0); p.add_argument("--offs", type=float, default=-15.0)
    p.add_argument("--tdiv", type=float, default=0.02, help="s/div (12 div: 0.24 s = 4.6 cycles at 8 rad/s)")
    p.add_argument("--mdep", default="3000000", help="memory depth (3 channels + CH4 on)")
    p.add_argument("--pwm", type=float, default=16000.0, help="PWM frequency [Hz] (F103 16 kHz, ESC1 25 kHz)")
    p.add_argument("--pp", type=int, default=15)
    p.add_argument("--no-cal", action="store_true", help="scope voltages as read")
    p.add_argument("--outdir"); p.add_argument("--out", help="JSON of the results")
    p.add_argument("--csv", help="analysis only: a saved capture (with its .json next to it, or --meta)")
    p.add_argument("--meta")
    a = p.parse_args()
    if a.csv:
        d = np.loadtxt(a.csv, delimiter=",", skiprows=1)
        with open(a.meta or a.csv[:-4] + ".json") as f: meta = json.load(f)
        dt = meta.get("dt")
        if a.dt_json:
            with open(a.dt_json) as f: dt = json.load(f)["deadtime"]
        if dt and "reads" in meta:   # recompute the commanded side from the saved reads
            rd = meta["reads"]
            meta["cmd"] = commanded([dict(zip(rd, vals)) for vals in zip(*rd.values())], dt)
        chs, cal = apply_cal([d[:, 1], d[:, 2], d[:, 3]], meta["vdiv"], None if a.no_cal else CAL_FILE)
        res = analyze(d[:, 0], chs, abs(meta["w"]) * meta["pp"] / (2 * np.pi), meta.get("pwm_hz", a.pwm))
        report(meta, res)
        return
    if not a.dt_json: sys.exit("--dt-json needed (the dead-time loss to compare with)")
    results, err = run_bench(a)
    if a.out:
        with open(a.out, "w") as f: json.dump(results, f, indent=1)
    if results:
        r_u = [r["res"]["mean"] / r["meta"]["cmd"]["u"] for r in results]
        r_l = [r["res"]["mean"] / r["meta"]["cmd"]["u_loss"] for r in results]
        print(f"summary: applied / |u| {np.mean(r_u):.4f} ({min(r_u):.4f}..{max(r_u):.4f}), "
              f"applied / |u - loss| {np.mean(r_l):.4f} ({min(r_l):.4f}..{max(r_l):.4f}), {len(results)} points")
    if err: sys.exit(1)


if __name__ == "__main__":
    main()
