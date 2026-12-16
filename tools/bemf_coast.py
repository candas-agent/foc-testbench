#!/usr/bin/env python3
"""
KV from the back-EMF of a free coast, board + Rigol scope: THE MOTOR MOVES (owner next to the bench, CLAUDE.md).

Each run: the wheel is brought to --speed in velocity mode (soft PI, current limit --imax); the scope is armed
(single, trigger on CH4, unused, so that it never fires; all the window before the trigger), the motor is disabled
(ME0: all MOSFETs off, the phases float: no current below the rectification speed, ~46 rad/s on the hoverboard
motor) and the trigger is forced (:TFOR) --coast s later. The 12 divisions hold the end of the drive (PWM) and the
whole coast from its start: CH1 = phase A - C, CH2 = phase B - C (probe grounds on C), A - B = CH1 - CH2. The board's
hall edges (board time) are logged meanwhile, for the speed cross-check. A free coast is short on the hub motor
(dry friction): ~2 electrical cycles from 8 rad/s, ~3 from 10 (the turns grow with the square of the speed).

Analysis (also offline on saved captures, --csv, and on bemf_capture.py hand-turned captures):
  - start of the coast: the last PWM edge (a step of more than 10 % of the capture's range between two points),
    + --guard s;
  - zero crossings of the three line voltages (one every 60 deg el.) -> electrical angle theta(t) and speed we(t)
    (local quadratic over 7 crossings, no coast model);
  - per window of --cycles electrical cycles, least squares v = we (a1 cos th + b1 sin th + a5 cos 5th + b5 sin 5th
    + a7 cos 7th + b7 sin 7th) + c: K = |a1, b1| [V peak line-line per rad_el/s], KV = 60 / (2 pi pp K) [rpm/V]
    (= 4 f / V_peak_ll for 15 pole pairs, fundamental only: the 5th / 7th harmonics do not bias it), h5 and h7 in %;
  - KV per line (AC, BC, AB) over the windows above --fmin Hz: median, spread, and the slope against the frequency
    (a KV that moves with the speed points at the scope or the probes, not the motor);
  - halls: we / pp from the scope against the hall speed (best time offset): ratio ~1 checks the scope timebase and
    the crossing logic.
The scope's voltage scale is not checked here: bemf_capture.py --auto against a multimeter, at the same V/div.

  python tools/bemf_coast.py --env dt_f103_6427_cal --elf <elf> [--speed 8] [--dirs 1,-1] [--repeat 3]
  python tools/bemf_coast.py --csv C:/Dev/data/<date>/bemf_coast_1.csv [--edges ..._edges.csv]   (analysis only)
  virtual bench: simfw_f103_combo serve=5555 scpi=5556, then
     BENCH_SIM=127.0.0.1:5555 python tools/bemf_coast.py --ip 127.0.0.1 --scope-port 5556 ...

Safety: current limit lowered to --imax during the spin-up (restored at the end), heartbeat on (XH1), run timeout
and the board cuts kept, phase current and speed checked while driven, ME0 at the end and on any error. Speeds
above 10 rad/s (VELOCITY_LIMIT) refused.
"""
import argparse
import json
import math
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

KV_REF = 16.9  # rpm/V, openloop F103 + ESC1 (2026-12-14): only to pick the V/div


# ------------------------------------------------------------------------------------------------ analysis
def crossings(t, v, hyst):
    """zero crossings of v with hysteresis +-hyst: (time, +1 rising / -1 falling); time linearly interpolated at the
    last sign change before the signal leaves the band"""
    out, state, last = [], 0, None
    s = np.sign(v)
    up, dn = v > hyst, v < -hyst
    idx = np.flatnonzero(up | dn)
    if len(idx) == 0:
        return out
    state = 1 if up[idx[0]] else -1
    for i in idx[1:]:
        st = 1 if up[i] else -1
        if st == state:
            continue
        # last sign change before i
        j = i
        while j > 0 and s[j - 1] == st:
            j -= 1
        j = max(j, 1)
        tz = t[j - 1] + (t[j] - t[j - 1]) * (0 - v[j - 1]) / (v[j] - v[j - 1]) if v[j] != v[j - 1] else t[j]
        out.append((tz, st))
        state = st
    return out


def smooth(v, n):
    if n <= 1:
        return v
    k = np.ones(n) / n
    return np.convolve(v, k, mode="same")


def angle_speed(t, lines, pp, fmin):
    """electrical angle and speed from the zero crossings of the line voltages (60 deg apart in turn).
    Returns crossing times tk, angle thk (rad el, from 0), speed wk (rad_el/s) at the crossings."""
    tc = []
    for v in lines:
        amp = np.percentile(np.abs(v), 99)
        tc += [c[0] for c in crossings(t, v, max(0.08 * amp, 0.02))]
    tk = np.sort(np.array(tc))
    if len(tk) < 8:
        raise ValueError(f"{len(tk)} zero crossings: no coast in the capture (trigger, V/div, wiring)")
    # drop crossings closer than 1/4 of their neighbours' spacing (noise doubles), stop when the spacing gets
    # longer than the slowest frequency used (1 / (6 fmin))
    keep = [0]
    for k in range(1, len(tk)):
        if len(keep) > 1 and tk[k] - tk[keep[-1]] < 0.25 * (tk[keep[-1]] - tk[keep[-2]]):
            continue
        if tk[k] - tk[keep[-1]] > 1 / (6 * max(fmin, 0.2)) * 1.5:
            break
        keep.append(k)
    tk = tk[keep]
    thk = np.arange(len(tk)) * math.pi / 3
    wk = np.empty(len(tk))
    for k in range(len(tk)):
        a, b = max(0, k - 3), min(len(tk), k + 4)
        if b - a < 4:
            a, b = max(0, b - 4), min(len(tk), a + 4)
        x = tk[a:b] - tk[k]
        c = np.polyfit(x, thk[a:b], 2)
        wk[k] = c[1]
    return tk, thk, wk


def hermite(tk, thk, wk, t):
    """angle and speed at the times t (inside tk) from the crossings: cubic Hermite on (theta, we)"""
    i = np.clip(np.searchsorted(tk, t) - 1, 0, len(tk) - 2)
    h = tk[i + 1] - tk[i]
    s = (t - tk[i]) / h
    h00, h10, h01, h11 = 2 * s ** 3 - 3 * s ** 2 + 1, s ** 3 - 2 * s ** 2 + s, -2 * s ** 3 + 3 * s ** 2, s ** 3 - s ** 2
    th = h00 * thk[i] + h10 * h * wk[i] + h01 * thk[i + 1] + h11 * h * wk[i + 1]
    w = wk[i] + s * (wk[i + 1] - wk[i])
    return th, w


def fit_window(th, w, v):
    X = np.c_[w * np.cos(th), w * np.sin(th), w * np.cos(5 * th), w * np.sin(5 * th),
              w * np.cos(7 * th), w * np.sin(7 * th), np.ones(len(th))]
    c, *_ = np.linalg.lstsq(X, v, rcond=None)
    k1 = math.hypot(c[0], c[1])
    res = v - X @ c
    return dict(K=k1, h5=math.hypot(c[2], c[3]) / k1, h7=math.hypot(c[4], c[5]) / k1,
                rms=float(np.sqrt(np.mean(res ** 2))))


def coast_start(t, lines):
    """time of the last PWM edge (step > 10 % of the range between two points), None without any"""
    last = None
    for v in lines:
        j = np.flatnonzero(np.abs(np.diff(v)) > 0.1 * np.ptp(v))
        if len(j) and (last is None or t[j[-1] + 1] > last):
            last = t[j[-1] + 1]
    return last


def analyze(t, v1, v2, pp=15, fmin=4.0, cycles=1, edges=None, guard=0.005, smooth_s=1e-4):
    """t [s], v1 = A - C, v2 = B - C [V]: from the last PWM edge + guard on (all if none). Returns a dict (per line
    KV, windows, hall check)."""
    t0 = coast_start(t, (v1, v2))
    sel = t >= (t0 + guard if t0 is not None else t[0])
    t, v1, v2 = t[sel], v1[sel], v2[sel]
    dt = float(np.median(np.diff(t)))
    n = max(1, int(round(smooth_s / dt)) | 1)
    lines = {"AC": v1, "BC": v2, "AB": v1 - v2}
    sm = {k: smooth(v, n) for k, v in lines.items()}
    tk, thk, wk = angle_speed(t, list(sm.values()), pp, fmin)
    fk = np.abs(wk) / (2 * math.pi)
    use = fk >= fmin
    if use.sum() < 6 * cycles + 1:
        raise ValueError(f"fewer than {cycles} electrical cycle(s) above {fmin} Hz")
    last = int(np.flatnonzero(use)[-1])
    win = []
    for k0 in range(0, last - 6 * cycles + 1, 6 * cycles):
        a, b = tk[k0], tk[k0 + 6 * cycles]
        m = (t >= a) & (t < b)
        th, w = hermite(tk, thk, wk, t[m])
        row = dict(t0=float(a), t1=float(b), f=float(np.mean(np.abs(w)) / (2 * math.pi)))
        for name, v in lines.items():
            r = fit_window(th, np.abs(w), v[m])
            row[name] = dict(kv=60 / (2 * math.pi * pp * r["K"]), h5=r["h5"], h7=r["h7"], rms=r["rms"])
        win.append(row)
    res = dict(coast_start=t0, points=int(len(t)), dt=dt, crossings=int(len(tk)), f_start=float(fk[0]), f_end=float(fk[last]),
               windows=win, lines={})
    for name in lines:
        kv = np.array([w_[name]["kv"] for w_ in win])
        f = np.array([w_["f"] for w_ in win])
        slope = float(np.polyfit(f, kv, 1)[0] / np.median(kv) * 100) if len(win) > 2 and np.ptp(f) > 1 else float("nan")
        res["lines"][name] = dict(kv=float(np.median(kv)), kv_mean=float(kv.mean()), kv_sd=float(kv.std()),
                                  h5=float(np.median([w_[name]["h5"] for w_ in win])),
                                  h7=float(np.median([w_[name]["h7"] for w_ in win])),
                                  slope_pct_per_hz=slope)
    if edges is not None and len(edges[0]) > 6:
        res["halls"] = hall_check(tk, wk, edges, pp)
    return res


def hall_check(tk, wk, edges, pp):
    """scope speed against the hall speed: edges = (t_s board, count); best time offset, then the scale ratio"""
    te = np.asarray(edges[0], float)
    ce = np.asarray(edges[1], float)
    th = np.abs(ce - ce[0]) * 2 * math.pi / 6     # 6 edges per electrical turn
    mono = np.r_[True, np.diff(th) > 0]
    keep = np.cumprod(mono).astype(bool)
    te, th = te[keep], th[keep]
    if len(te) < 8:
        return dict(error="too few hall edges")
    wh = np.empty(len(te))
    for k in range(len(te)):
        a, b = max(0, k - 3), min(len(te), k + 4)
        wh[k] = np.polyfit(te[a:b] - te[k], th[a:b], 2)[1]
    ws = np.abs(wk)
    best = None
    for off in np.arange(te[0] - tk[0] - 0.5, te[-1] - tk[0], 1e-3):
        x = tk + off
        m = (x >= te[0]) & (x <= te[-1])
        if m.sum() < 6:
            continue
        h = np.interp(x[m], te, wh)
        ratio = float(np.sum(ws[m] * h) / np.sum(h * h))
        r = float(np.sqrt(np.mean((ws[m] - ratio * h) ** 2)) / np.mean(ws[m]))
        if best is None or r < best[0]:
            best = (r, off, ratio, int(m.sum()))
    if best is None:
        return dict(error="no overlap between the scope and the hall edges")
    return dict(ratio=best[2], rms_pct=best[0] * 100, offset_s=best[1], n=best[3], hall_edges=int(len(te)))


def report(res, label=""):
    L = res["lines"]
    print(f"{label}{res['crossings']} crossings, {len(res['windows'])} windows, f {res['f_start']:.1f} -> "
          f"{res['f_end']:.1f} Hz el.: KV AC {L['AC']['kv']:.3f} (sd {L['AC']['kv_sd']:.3f}), BC {L['BC']['kv']:.3f} "
          f"(sd {L['BC']['kv_sd']:.3f}), AB {L['AB']['kv']:.3f}; h5 {L['AC']['h5'] * 100:.1f} %, "
          f"h7 {L['AC']['h7'] * 100:.1f} %; slope AC {L['AC']['slope_pct_per_hz']:+.3f} %/Hz", flush=True)
    h = res.get("halls")
    if h:
        print("   halls: " + (h["error"] if "error" in h else
                              f"scope / hall speed {h['ratio']:.4f} (rms {h['rms_pct']:.2f} %, {h['n']} crossings, "
                              f"offset {h['offset_s'] * 1e3:.0f} ms)"), flush=True)


def load_csv(path):
    d = np.genfromtxt(path, delimiter=",", names=True)
    return d["t"], d["ch1_V"], d["ch2_V"]


def load_edges(path):
    d = np.genfromtxt(path, delimiter=",", names=True)
    return d["t_s"], d["hall_count"]


def summary(results):
    out = {}
    for name in ("AC", "BC", "AB"):
        kv = np.array([r["lines"][name]["kv"] for r in results])
        out[name] = dict(kv=float(kv.mean()), sd=float(kv.std()), n=int(len(kv)))
    allkv = np.array([out["AC"]["kv"], out["BC"]["kv"], out["AB"]["kv"]])
    print(f"summary ({len(results)} coasts): KV AC {out['AC']['kv']:.3f} (sd {out['AC']['sd']:.3f}), "
          f"BC {out['BC']['kv']:.3f} (sd {out['BC']['sd']:.3f}), AB {out['AB']['kv']:.3f} (sd {out['AB']['sd']:.3f})"
          f" -> {allkv.mean():.3f} rpm/V")
    r = [x["halls"]["ratio"] for x in results if "halls" in x and "ratio" in x["halls"]]
    if r:
        print(f"   scope / hall speed: {np.mean(r):.4f} (sd {np.std(r):.4f}, n {len(r)})")
        out["hall_ratio"] = float(np.mean(r))
    out["kv"] = float(allkv.mean())
    return out


# ------------------------------------------------------------------------------------------------ bench
def pick_vdiv(speed):
    vpk = abs(speed) * 60 / (2 * math.pi) / KV_REF * 1.05
    for v in (0.2, 0.5, 1, 2, 5, 10):
        if vpk <= 3.6 * v:
            return v
    return 10


def run_bench(a):
    from bemf_capture import Scope, read_channel
    from board_mem import BoardMemory
    from charac_run import Bench

    if a.imax > 2.0:
        sys.exit("--imax above 2 A: ask first (CLAUDE.md)")
    speeds = [abs(a.speed) * float(s) for s in a.dirs.split(",") if s]
    if max(abs(s) for s in speeds) > 10 or max(abs(s) for s in speeds) >= a.vmax:
        sys.exit("speed above 10 rad/s (VELOCITY_LIMIT) or above --vmax")
    vdiv = a.vdiv or pick_vdiv(a.speed)
    if a.coast > 12 * a.tdiv - 0.05:
        sys.exit("--coast longer than the window (12 --tdiv) minus 50 ms of drive")
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    folder = a.outdir or os.path.join("C:/Dev/data", time.strftime("%Y-%m-%d"))
    os.makedirs(folder, exist_ok=True)

    sc = Scope(a.ip, a.scope_port)
    print(sc.query("*IDN?"))
    sc.write(":RUN")
    for ch in (1, 2):
        for c in (f":CHAN{ch}:DISP ON", f":CHAN{ch}:COUP DC", f":CHAN{ch}:SCAL {vdiv:g}", f":CHAN{ch}:OFFS 0"):
            sc.write(c)
    for ch in (3, 4):
        sc.write(f":CHAN{ch}:DISP OFF")
    # trigger on CH4 (nothing connected, 1 V/div) at 4 V: only :TFOR triggers; trigger at the right edge
    for c in (":CHAN4:SCAL 1", ":CHAN4:OFFS 0", f":ACQ:MDEP {a.mdep}", ":TIM:MODE MAIN", f":TIM:MAIN:SCAL {a.tdiv:g}",
              f":TIM:MAIN:OFFS {-6 * a.tdiv:g}", ":TRIG:MODE EDGE", ":TRIG:EDG:SOUR CHAN4", ":TRIG:EDG:SLOP POS",
              ":TRIG:EDG:LEV 4", ":TRIG:SWE SING"):
        sc.write(c)
    print(f"scope: {vdiv:g} V/div, {a.tdiv:g} s/div, forced trigger {a.coast:g} s after ME0, probes "
          + ", ".join(sc.query(f":CHAN{ch}:PROB?") for ch in (1, 2)), flush=True)

    results, files = [], []
    with BoardMemory(elf) as mem:
        b = Bench(mem, a.imax, a.port)
        time.sleep(0.2)
        b.port.reset_input_buffer()
        lc0 = b.value("MLC", r"curr: (-?[\d.]+)")
        p0, i0 = b.value("MVP", r"P: (-?[\d.]+)"), b.value("MVI", r"I: (-?[\d.]+)")
        vp, vi = a.pi.split("/")
        err = None
        try:
            if not lc0 == lc0:
                raise RuntimeError("current limit not read")
            mem.read_hall_edges()
            for c in ["ME0", f"MLC{min(a.imax, lc0):.3f}", "XH1", f"MVP{vp}", f"MVI{vi}", "MT2", "MC1", "M0"] + \
                    [c for c in a.setup.split(",") if c]:
                b.cmd(c, 0.1)
            for k in range(a.repeat):
                for v in speeds:
                    b.standstill()
                    b.cmd(f"M{v:g}", 0.05)
                    b.cmd("ME1", 0.05)
                    b.wait(max(0.0, a.spinup - 12 * a.tdiv - 0.3), vmax=a.vmax)
                    sc.write(":SING")   # armed > 12 div before the trigger: the pre-trigger memory is full
                    b.wait(12 * a.tdiv + 0.3, vmax=a.vmax)
                    mem.read_hall_edges()  # drop the driven edges
                    b.cmd("ME0", 0.0)
                    t_off = time.time()
                    edges, still, trig = [], time.time(), False
                    while time.time() - t_off < 5:
                        new = mem.read_hall_edges()
                        if new:
                            edges += new
                            still = time.time()
                        if not trig and time.time() - t_off >= a.coast:
                            sc.write(":TFOR")
                            trig = True
                        if trig and time.time() - still > 0.5:
                            break
                        b.ping()
                        time.sleep(0.005)
                    b.cmd("M0", 0.05)
                    t_wait = time.time()
                    while sc.query(":TRIG:STAT?") != "STOP":
                        if time.time() - t_wait > 3:
                            raise RuntimeError("scope not stopped 3 s after :TFOR")
                        time.sleep(0.05)
                    npts = int(float(sc.query(":ACQ:MDEP?")))
                    t, v1, _ = read_channel(sc, 1, npts)
                    _, v2, _ = read_channel(sc, 2, npts)
                    n = 1
                    while os.path.exists(os.path.join(folder, f"bemf_coast_{n}.csv")):
                        n += 1
                    path = os.path.join(folder, f"bemf_coast_{n}.csv")
                    m = min(len(v1), len(v2))
                    np.savetxt(path, np.column_stack([t[:m], v1[:m], v2[:m]]), delimiter=",", header="t,ch1_V,ch2_V",
                               comments="", fmt=["%.9g", "%.5g", "%.5g"])
                    te = (np.array([e[0] for e in edges], float) - (edges[0][0] if edges else 0)) % 2 ** 32 * 1e-6
                    ce = np.array([e[1] for e in edges], float)
                    np.savetxt(path[:-4] + "_edges.csv", np.column_stack([te, ce]), delimiter=",",
                               header="t_s,hall_count", comments="", fmt=["%.6f", "%.0f"])
                    files.append(path)
                    try:
                        r = analyze(t[:m], v1[:m], v2[:m], a.pp, a.fmin, a.cycles, (te, ce) if len(te) else None,
                                    a.guard)
                    except ValueError as e:
                        print(f"{v:+5.1f} rad/s #{k + 1}: {e} ({path})", flush=True)
                        continue
                    r.update(speed=v, run=k + 1, file=path)
                    results.append(r)
                    report(r, f"{v:+5.1f} rad/s #{k + 1}: ")
        except RuntimeError as e:   # abort (board fault, current, speed): keep the coasts already analysed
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
    sc.close()
    return results, err


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--csv", nargs="*", help="analyse saved captures only (no board, no scope)")
    p.add_argument("--edges", nargs="*", help="hall edges of the --csv captures (default <csv>_edges.csv if present)")
    p.add_argument("--env", default="dt_f103_6427_cal")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--port", default=None, help="command port (default RTT)")
    p.add_argument("--pp", type=int, default=15, help="pole pairs")
    p.add_argument("--speed", type=float, default=10.0, help="speed before the cut [rad/s], at most 10")
    p.add_argument("--dirs", default="1,-1", help="directions, comma separated")
    p.add_argument("--repeat", type=int, default=3)
    p.add_argument("--spinup", type=float, default=3.0, help="time at the speed before ME0 [s]")
    p.add_argument("--imax", type=float, default=1.5, help="current limit during the spin-up [A], at most 2")
    p.add_argument("--vmax", type=float, default=14.0, help="abort above this speed [rad/s]")
    p.add_argument("--pi", default="0.2/0.3", help="velocity PI P/I during the spin-up (restored after)")
    p.add_argument("--setup", default="", help="bench commands before the runs, comma separated")
    p.add_argument("--ip", default="169.254.58.172")
    p.add_argument("--scope-port", type=int, default=5555)
    p.add_argument("--vdiv", type=float, help="V/div (default from --speed and KV 16.9: peak within 3.6 div)")
    p.add_argument("--tdiv", type=float, default=0.05, help="s/div (12 div: --coast + ~0.1 s of drive)")
    p.add_argument("--coast", type=float, default=0.45, help="ME0 to the forced trigger [s]")
    p.add_argument("--mdep", default="600000")
    p.add_argument("--guard", type=float, default=0.005, help="skipped after the last PWM edge [s]")
    p.add_argument("--fmin", type=float, default=4.0, help="lowest electrical frequency analysed [Hz]")
    p.add_argument("--cycles", type=int, default=1, help="electrical cycles per fit window")
    p.add_argument("--outdir", help="capture folder (default C:/Dev/data/<date>)")
    p.add_argument("--out", default="bemf_coast", help="results JSON (<out>.json)")
    a = p.parse_args()

    if a.csv:
        results = []
        for k, path in enumerate(a.csv):
            t, v1, v2 = load_csv(path)
            ep = a.edges[k] if a.edges and k < len(a.edges) else path[:-4] + "_edges.csv"
            edges = load_edges(ep) if os.path.exists(ep) else None
            r = analyze(t, v1, v2, a.pp, a.fmin, a.cycles, edges, a.guard)
            r["file"] = path
            results.append(r)
            report(r, os.path.basename(path) + ": ")
        err = None
    else:
        results, err = run_bench(a)
    if results:
        s = summary(results)
        with open(a.out + ".json", "w") as f:
            json.dump(dict(args=vars(a), summary=s, runs=results), f, indent=1)
        print(f"results: {a.out}.json")
    if err or not results:
        sys.exit(1)


if __name__ == "__main__":
    main()
