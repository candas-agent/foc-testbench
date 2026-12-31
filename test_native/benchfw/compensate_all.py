#!/usr/bin/env python3
"""
All the compensations together on F103 6427 boards with random defects (model only, Candas1/simplefoc-work#139): each
board measures itself (../motorid/selfcal: current gains and loss of each leg, then R, KV, dead time, halls), then the
bench firmware runs on the same board with the MEASURED values.

  git -C <Arduino-FOC> worktree add --detach /tmp/lib 195329a && git -C /tmp/lib apply $PWD/patches/deadtime-per-leg.patch
  OBJTAG=all EXTRA_DEFS="-DBENCH_BOARD_6427 -DBENCH_6427_CS_CAL -DBENCH_LEG_COMP" ./build.sh /tmp/lib <drivers 1f67e02> f103
  ../motorid/build.sh
  ./compensate_all.py run --boards 0 16 --tests 2 5 10 still obs --out r.jsonl     (one line per run, appended)
  ./compensate_all.py table r.jsonl

Remaining cases (2026-12-29): start.py for the start from standstill without halls. Other bus voltages: --vbus V (true voltage of
the runs) --vmeas V (during the self measurement) --vfw V (what the firmware assumes, default vbus) --scale (formula and leg
values x vbus / vmeas). Case all_sign (2026-12-31): one loss shape per current sign, fitted on that curve (sign_fit), and the
speed from the measured sector widths (SV2); all_sign5: only 5 of the 11 currents;
all_board: the same formula, measured and calculated by the board code alone (src/motorid/leg_loss, selfcal loss=1). Case all_curve: the whole loss curve of each leg, measured by the board (selfcal curve=); true_curve:
the exact curve and the exact gains (stage cir).

Tests: a speed [rad/s], on the halls (ripple of the true current and of the speed, audible torque); still: resistance
seen by the current loop and its step response; obs: MXLEMMING observer driving, slowed down step by step to its floor.
Second power stage: --stage ng --legtab <table> --root <checkout whose plant.cpp has patches/plant-legtab.patch>.
all_noleg: one voltage for the three legs; all_shift: only their constant offset corrected. The case `true` uses the defects themselves instead of the measurement, with the formula fitted on the stage of the simulator
(ng: without the shift that the gap between the legs adds to its table, so it is not a lower bound there).
Every 4th board has one MOSFET replaced under phase A or B (its current reads 1.55 times too high).
"""
import argparse
import json
import os
import subprocess
import tempfile
from concurrent.futures import ProcessPoolExecutor, as_completed

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
STAGE = {"cir": dict(keys=dict(R=.172, tsw=.34e-6, tasym=.305e-6, coss=2.8e-9, qboot=.09e-6, vf=.33), best=(.4277, .1315)),
         "ng": dict(keys=dict(R=.155, tsw=-.625e-6, tasym=0, coss=0, qboot=0, vf=.8), best=(.4502, .1203))}
LADDER = (2, 1.5, 1, .8, .65, .5, .4, .3)
VTS = 26 * 16000                       # [V per s of dead time]
CASES = ["none", "gains", "formula", "halls", "lpf1", "all", "all_lpf1", "all_noleg", "all_nohall", "true", "all_shift"]   # on request: all_curve, true_curve, all_sign, all_sign5, all_board


def board(n):
    """defects of board n; -1: a board without defects (the profile of the simulator)"""
    r = np.random.default_rng(1000 + n)
    b = dict(dt=r.uniform(-.2, .2, 3) * 1e-6, ds=r.uniform(-.1, .1, 3) * 1e-6, he=r.normal(0, 1, 3), off=r.uniform(-.015, .015, 2), dR=r.uniform(-.01, .02))
    c, x = 1 + r.uniform(-.05, .05), r.uniform(-.03, .03)
    b["g"] = np.array([c * (1 + x), c * (1 - x)])
    if n % 4 == 3:
        k = (n // 4) % 2; b["g"][k] *= 1.55; b["dt"][k] += .1e-6
    if n < 0:
        b = dict(dt=np.zeros(3), ds=np.zeros(3), he=np.array([.5, -.4, -.4]), off=np.full(2, -.0074), dR=0, g=np.ones(2))
    return b


def loss(stage, I, dt, legtab, V=26.):
    """mean voltage lost by a leg [V] at the currents I, extra dead time dt [s]: what the compensation has to give back"""
    if stage == "ng":
        t = np.loadtxt(legtab); return -np.interp(I, t[:, 0], t[:, 1]) * (1 + dt / .97e-6)
    k = STAGE["cir"]["keys"]; T, C, vf = .625e-6 + k["tsw"] + dt, k["coss"], k["vf"]

    def ramp(v0, vc, sl, t):           # integral of the node over t, from v0 to the clamp vc at slope sl
        tr = (vc - v0) / sl; return (v0 + vc) / 2 * tr + vc * (t - tr) if tr < t else v0 * t + sl * t * t / 2
    r = []
    for i in I:                        # same switching steps as plant.cpp, duty 50 %
        up, dn = T - k["tasym"], T + k["tasym"]
        if i > 0:
            a = ramp(0, -vf, -i / C, up) + ramp(V, -vf, -i / C, dn)
        else:
            h = min(up, k["qboot"] / -i); a = ramp(0, V + vf, -i / C, up - h) + ramp(V, V + vf, -i / C, dn)
        r.append((V * up - a) * 16000)
    return np.array(r)


def left(x, legtab):
    """voltage error [mV rms over the electrical turn] of the measured formula at a
    current of 0.38 A (free wheel) and 1 A, and the loss itself: the part common to the three legs does nothing"""
    out = []
    for amp in (.38, 1.0):
        th = np.radians(np.arange(3, 360, 6)); e, l = [], []
        for k, c in enumerate("abc"):
            i = amp * np.cos(th - k * 2 * np.pi / 3); L = loss(x["stage"], i, x["dt"][k], legtab) + x["ds"][k] * VTS
            m = x["m"]; e.append(L - (m["U"] + m["L" + c]) * i / (abs(i) + m["a"]) - m["S" + c]); l.append(L)
        for q in (e, l):
            q = np.array(q); q -= q.mean(0); al, be = (2 * q[0] - q[1] - q[2]) / 3, (q[1] - q[2]) / 3**.5
            out.append(1e3 * np.sqrt((al**2 + be**2).mean()))
    return out


def leg_file(b, a, d):
    """loss table of each leg of this board (stage ng): the dead time gap scales the loss"""
    t = np.loadtxt(a.legtab); f = os.path.join(d, "leg.tab")
    np.savetxt(f, np.c_[t[:, 0], t[:, 1:4] * (1 + b["dt"] / .97e-6)]); return f


def keys(n, a, b):
    k = dict(STAGE[a.stage]["keys"]); k["R"] += b["dR"]; k.update(h5=.0055, h7=-.0014)
    for x, i in zip("abc", range(3)):
        k["dt" + x] = 0 if a.stage == "ng" else b["dt"][i]; k["ds" + x] = b["ds"][i]; k["he" + x] = b["he"][i]
    return k


def measure(n, a, raw):
    b = board(n)
    with tempfile.TemporaryDirectory() as d:
        env = dict(os.environ, LEGTAB=leg_file(b, a, d)) if a.stage == "ng" else None
        o = subprocess.run([os.path.join(a.root, "test_native/motorid/selfcal"), "curve=" + os.path.join(d, "c") if a.curve and not raw else "raw=0", f"vbus={a.vmeas}", f"ga={b['g'][0]}", f"gb={b['g'][1]}", f"seed={n + 50}", f"th={1 + n % 6}", f"raw={raw}", f"loss={int(a.loss and not raw)}"]
                           + [f"{k}={v}" for k, v in keys(n, a, b).items()], capture_output=True, text=True, env=env).stdout
        curve = np.loadtxt(os.path.join(d, "c")).tolist() if a.curve and not raw else None
    m = {k: float(v) for k, v in (x.split("=") for x in o.split())}
    if m.get("failed", 1):
        raise RuntimeError(f"board {n}: self measurement failed {o}")
    if curve:
        m["curve"] = curve
    return m


def sign_fit(curve, js=range(11)):
    """loss of leg x = U_x i / (i + i1) for i > 0, r U_x i / (|i| + i2) for i < 0, + shift_x: i1 i2, then U, r U, shift of each leg [A, V] (command DG).
    js: which of the 11 currents (0: 3 A, 10: 0.09 A). The smallest one has to be there: without it the fit goes wrong."""
    from scipy.optimize import least_squares
    t = np.array(curve)[sorted([*js, *(21 - j for j in js)])]; I = t[:, 0]; w = np.where(abs(I) <= 1.3, 1, .3)

    def res(q):
        s = np.where(I > 0, 1, q[2]) * I / (abs(I) + np.where(I > 0, q[0], q[1])); return np.concatenate([w * (q[3 + x] * s + q[6 + x] - t[:, 1 + x]) for x in range(3)])
    q = least_squares(res, [.03, .16, 1] + [.4] * 3 + [0] * 3, x_scale=[.05] * 3 + [.4] * 3 + [.05] * 3, bounds=([.001, .001, .5] + [0] * 3 + [-1] * 3, [1, 1, 2] + [2] * 3 + [1] * 3)).x
    return np.r_[q[:2], np.array([[q[3 + x], q[3 + x] * q[2], q[6 + x] - q[6:].mean()] for x in range(3)]).ravel()]


def setup(case, n, a, m, mraw):
    """(true gains left after the correction, firmware commands)"""
    q = a.vbus / a.vmeas if a.scale else 1; b = board(n); g = b["g"].copy()
    m, mraw = ({k: v * q if k in ("U", "La", "Lb", "Lc", "Sa", "Sb", "Sc") else v for k, v in x.items()} for x in (m, mraw))
    R = STAGE[a.stage]["keys"]["R"] + b["dR"] + .008
    know = [f"MR{R:.4f}", "MK17.17"]; c = []; full = case.startswith("all") or case == "true_curve"
    if case == "gains" or full:
        g = g / [m["ga"], m["gb"]]
    if case == "formula":
        c = [f"D{mraw['U']:.4f}", f"DT{mraw['a']:.4f}"]; know = [f"MR{mraw['R']:.4f}", f"MK{mraw['KV']:.3f}"]
    if full:
        c = [f"D{m['U']:.4f}", f"DT{m['a']:.4f}"]; know = [f"MR{m['R']:.4f}", f"MK{m['KV']:.3f}"]
        if case != "all_noleg":
            c += ["DL" + ",".join(f"{1e3 * m['L' + x] * (case != 'all_shift'):.0f}" for x in "abc"), "DS" + ",".join(f"{1e3 * m['S' + x]:.0f}" for x in "abc")]
    if case == "true":
        g = np.ones(2); U, i0 = STAGE[a.stage]["best"]; dt = b["dt"] * VTS; ds = b["ds"] * VTS
        c = [f"D{U + dt.mean():.4f}", f"DT{i0}"] + [q + ",".join(f"{1e3 * v:.0f}" for v in w - w.mean()) for q, w in (("DL", dt), ("DS", ds))]
    if case == "halls" or (full and case != "all_nohall") or case == "true":
        h = b["he"] - b["he"].mean() if case == "true" else [m["h" + x] for x in "abc"]
        c += ["SE" + ",".join(f"{v:.2f}" for v in h), "ST1"]
    if case in ("all_curve", "true_curve"):
        if case == "all_curve":
            t = np.array(m["curve"])
        else:
            I = np.r_[-3, -2.2, -1.6, -1.2, -.8, -.6, -.45, np.arange(-.35, .36, .025), .45, .6, .8, 1.2, 1.6, 2.2, 3]; g = np.ones(2)
            t = np.c_[I, np.array([loss(a.stage, I, b["dt"][x], a.legtab, a.vmeas) + b["ds"][x] * a.vmeas * 16000 for x in range(3)]).T]
        c.append(("curve", np.c_[t[:, 0], (t[:, 1:] - t[:, 1:].mean()) * q]))
    if case in ("all_sign", "all_sign5"):
        v = sign_fit(m["curve"], (3, 5, 7, 9, 10) if case == "all_sign5" else range(11)); v[2:] *= q; c += [("curve", v), "SV2"]
    if case == "all_board":
        v = np.array([m[f"V{i}"] for i in range(11)]); v[2:] *= q; c += [("curve", v), "SV2"]
    if "lpf1" in case:
        c.append("XL0.001")
    return g, know + c


def fw(n, a, g, script, seed, d):
    b = board(n); k = keys(n, a, b)
    k.update(gaina=g[0] * .0108 / .008 - 1, gainb=g[1] * .0114 / .008 - 1, offa=b["off"][0] / .74, offb=b["off"][1] / .70, seed=seed); k["vbus"] = a.vbus; k.update((x, float(v)) for x, v in (q.split("=") for q in a.set))
    env = dict(os.environ, LEGTAB=leg_file(b, a, d)) if a.stage == "ng" else None
    script = list(script)
    for i, x in enumerate(script):
        if isinstance(x, tuple):           # file in the folder of the run: the command line of the firmware is short
            np.savetxt(os.path.join(d, "c"), x[1]); script[i] = "DGc" if np.size(x[1]) == 11 else "DFc"
    if a.vfw != 26:
        script.insert(1, f"DV{a.vfw:g}")
    s = os.path.join(d, "s.txt"); open(s, "w").write("\n".join(script) + "\nquit\n")
    o = subprocess.run([os.path.join(a.root, "test_native/benchfw/simfw_f103_" + a.tag), "echo=0", "stamp=0", "script=" + s] + [f"{x}={v}" for x, v in k.items()],
                          capture_output=True, text=True, env=env, cwd=d).stdout
    if "curve rows 0" in o:
        raise RuntimeError("loss curve not read")
    return o


START = ["ME0", "VO", "XF0", "XH0", "XT0", "XS0", "MT2", "M0", "ST0", "DM0", "D0", "MVP0.2", "MVI0.3", "MVF0.01"]


def aweight(f):
    f2 = np.maximum(f, 1e-3) ** 2
    return 1.2589 * 12194**2 * f2**2 / ((f2 + 20.6**2) * np.sqrt((f2 + 107.7**2) * (f2 + 737.9**2)) * (f2 + 12194**2))


def t_speed(n, a, g, cmds, w, d):
    from scipy.signal import welch
    tr, rec = os.path.join(d, "t.csv"), os.path.join(d, "r.bin"); T = max(4, 2 * 2 * np.pi / w)
    fw(n, a, g, START + ["MLU12", "MLV40", "MLC2.5", "XI0", "MC1"] + cmds + [f"M{w:g}", "ME1", "@3", f"trace {tr} 1", f"rec {rec} 15.625", f"@{T:.2f}", "rec off", "trace off"], 345 + 1000 * n, d)
    x = np.genfromtxt(tr, delimiter=",", names=True); q = np.fromfile(rec, np.float32).reshape(-1, 4)
    if x["enabled"].min() < 1 or abs(x["true_w"].mean() / w - 1) > .1:
        return dict(bad=1)
    N = 60; b = ((x["true_angle"] % (2 * np.pi)) / (2 * np.pi) * N).astype(int) % N; cnt = np.bincount(b, minlength=N)
    F = lambda y: np.fft.fft(np.bincount(b, y, N) / cnt) / N
    c = F(x["true_id"]) + 1j * F(x["true_iq"]); v = F(x["true_w"])
    f, P = welch(q[:, 0].astype(float), 64000, nperseg=1 << 15); s = (f > 20) & (f < 1e4)
    return dict(cur=1e3 * np.sqrt(sum(abs(c[h])**2 + abs(c[-h])**2 for h in range(1, 9))), cur28=1e3 * np.sqrt(sum(abs(c[h])**2 + abs(c[-h])**2 for h in range(2, 9))),
                curall=1e3 * np.hypot(x["true_id"].std(), x["true_iq"].std()),
                spd=1e3 * np.sqrt(sum(2 * abs(v[h])**2 for h in range(1, 13))), spdsd=1e3 * x["true_w"].std(), A=10 * np.log10((P[s] * aweight(f[s])**2).sum() * f[1]) + 60)


def t_still(n, a, g, cmds, d):
    tr, rec = os.path.join(d, "t.csv"), os.path.join(d, "r.bin")
    s = START + ["MC0", "MLU12", "XI0"] + cmds + ["ME1", "XJ0.5", "@1.5", f"trace {tr} 0.5", f"rec {rec} 62.5"] + ["@1", "XJ1.2", "@1", "XJ0.5"] * 4 + ["rec off", "trace off"]
    fw(n, a, g, s, 77 + 1000 * n, d); x = np.genfromtxt(tr, delimiter=",", names=True); q = np.fromfile(rec, np.float32).reshape(-1, 4)
    t = x["t"] - x["t"][0]; ph = t % 2; lo, hi = (ph > .4) & (ph < .98), (ph > 1.4) & (ph < 1.98)
    R = (x["ud"][hi].mean() - x["ud"][lo].mean()) / (x["id"][hi].mean() - x["id"][lo].mean())
    y = q[:, 1]; k = lambda s_: int(s_ * 16000); st = np.mean([y[k(1 + 2 * j) - 160:k(1 + 2 * j) + 3200] for j in range(4)], 0)
    y0, y1 = st[:140].mean(), st[-1600:].mean(); z = (st - y0) / (y1 - y0); z = np.convolve(z, np.ones(8) / 8, "same")
    late = np.nonzero(abs(z[:-8] - 1) > .1)[0]
    return dict(R=float(R), over=100 * float(z[:-8].max() - 1), under=100 * float(1 - z[np.argmax(z[:-8]):-8].min()), settle=float(late[-1] - np.nonzero(z > .1)[0][0]) / 16)


def t_obs(n, a, g, cmds, d):
    tr = [os.path.join(d, f"o{i}.csv") for i in range(len(LADDER))]
    halls = [c for c in cmds if c[0][:2] in ("SE", "ST")]
    s = START + ["MC1", "MLC1.1", "DO1"] + [c for c in cmds if c not in halls] + ["M3", "ME1", "@3", "DO2", "@2"]
    last = 3
    for w, f in zip(LADDER, tr):
        for v in np.linspace(last, w, 4)[1:]:
            s += [f"M{v:.3f}", "@0.3"]
        s += [f"@{max(2, 2 * np.pi / w / 15 * 2):.2f}", f"trace {f} 2", "@8", "trace off"]; last = w
    fw(n, a, g, s, 345 + 1000 * n, d); r = dict(floor=9.0, p95={})
    for w, f in zip(LADDER, tr):
        x = np.genfromtxt(f, delimiter=",", names=True); tw = x["true_w"]
        if x["enabled"].min() < 1 or abs(tw.mean() / w - 1) > .1 or (tw <= .02 * w).mean() > .02:
            break
        r["floor"] = w; e = np.angle(np.exp(1j * (x["obs_angle"] - x["true_angle"]))); r["p95"][f"{w:g}"] = float(np.degrees(np.percentile(abs(e), 95)))
    return r


def one(job):
    n, case, test, m, mraw, a = job; g, cmds = setup(case, n, a, m, mraw)
    try:
        with tempfile.TemporaryDirectory(dir=a.tmp) as d:
            r = t_still(n, a, g, cmds, d) if test == "still" else t_obs(n, a, g, cmds, d) if test == "obs" else t_speed(n, a, g, cmds, float(test), d)
    except Exception as e:
        r = dict(bad=2, err=repr(e)[:200])
    return dict(board=n, case=case, test=test, stage=a.stage, **{k: (float(v) if not isinstance(v, (dict, str)) else v) for k, v in r.items()})


def run(a):
    B = range(*a.boards)
    with ProcessPoolExecutor(a.jobs) as ex:
        M = list(ex.map(measure, *zip(*[(n, a, r) for n in B for r in (0, 1)])))
        with open(a.out, "a") as f:
            for i, n in enumerate(B):
                b = board(n); f.write(json.dumps(dict(board=n, case="measured", stage=a.stage, m=M[2 * i], raw=M[2 * i + 1], g=list(b["g"]), dt=list(b["dt"]), ds=list(b["ds"]), he=list(b["he"]), Rtrue=STAGE[a.stage]["keys"]["R"] + b["dR"] + .008)) + "\n")
            jobs = [(n, c, t, M[2 * i], M[2 * i + 1], a) for t in a.tests for i, n in enumerate(B) for c in a.cases]
            for q in as_completed([ex.submit(one, j) for j in jobs]):
                f.write(json.dumps(q.result()) + "\n"); f.flush()


def table(a):
    L = [json.loads(x) for f in a.files for x in open(f)]
    for stage in sorted({x["stage"] for x in L}):
        S = [x for x in L if x["stage"] == stage]; M = {x["board"]: x for x in S if x["case"] == "measured"}
        for name, ok in (("ordinary boards", lambda n: n >= 0 and n % 4 != 3), ("one MOSFET replaced", lambda n: n >= 0 and n % 4 == 3), ("no defect", lambda n: n < 0)):
            B = [n for n in M if ok(n)]
            if not B:
                continue
            print(f"\n=== {stage}, {name}, {len(B)} boards: median (worst)")
            if ok(0) or ok(3):
                e = lambda f: "%.2f (%.2f)" % (np.median(q := [abs(f(M[n])) for n in B]), max(q))
                print("self measurement, error: A/B gain ratio %", e(lambda x: 100 * (x["m"]["ga"] / x["m"]["gb"] / (x["g"][0] / x["g"][1]) - 1)),
                      "| R % (common scale of the sensors taken out)", e(lambda x: 100 * (x["m"]["R"] * np.mean(x["g"]) / x["Rtrue"] - 1)), "| R % as given", e(lambda x: 100 * (x["m"]["R"] / x["Rtrue"] - 1)), "| R % without gains", e(lambda x: 100 * (x["raw"]["R"] / x["Rtrue"] - 1)),
                      "| KV %", e(lambda x: 100 * (x["m"]["KV"] / 17.17 - 1)), "| halls deg", e(lambda x: max(abs(x["m"]["h" + c] - (x["he"][i] - np.mean(x["he"]))) for i, c in enumerate("abc"))),
                      *(() if stage == "ng" else ("| loss of a leg mV", e(lambda x: max(abs(x["m"]["L" + c] - (x["dt"][i] - np.mean(x["dt"])) * VTS) * 1e3 for i, c in enumerate("abc"))), "| shift mV", e(lambda x: max(abs(x["m"]["S" + c] - (x["ds"][i] - np.mean(x["ds"])) * VTS) * 1e3 for i, c in enumerate("abc"))))),   # ng: the gap scales the table, whose part common to both signs then moves too
                      "| U %", e(lambda x: 100 * (x["m"]["U"] / (STAGE[stage]["best"][0] + np.mean(x["dt"]) * VTS) - 1)))
                v = np.array([left(M[n], a.legtab) for n in B]) if stage == "cir" or a.legtab else None
                if v is not None:
                    print("voltage lost by the legs -> left after the measured formula, median (worst): " + ", ".join(f"at {A} A {np.median(v[:, j + 1]):.0f} -> {np.median(v[:, j]):.0f} ({v[:, j].max():.0f}) mV" for j, A in ((0, .38), (2, 1))))
            for t in sorted({x["test"] for x in S if "test" in x}):
                R = [x for x in S if x.get("test") == t and x["board"] in B]
                col = ["R", "over", "under", "settle"] if t == "still" else ["floor"] if t == "obs" else ["cur", "cur28", "curall", "spd", "spdsd", "A"]
                print(f"{t:>6s}      " + "".join(f"{c:>17s}" for c in col))
                for c in CASES + ["all_curve", "true_curve", "all_sign", "all_sign5", "all_board"]:
                    r = [x for x in R if x["case"] == c]
                    if r:
                        good = [x for x in r if "bad" not in x]; s = ""
                        for q in col:
                            v = [100 * (x["R"] / M[x["board"]]["Rtrue"] - 1) if q == "R" else x[q] for x in good]
                            s += "%9.4g (%5.4g)" % (np.median(v), max(v, key=abs)) if v else " " * 17
                        if t == "obs":
                            s += "  floors " + " ".join(f"{f:g}:{sum(x['floor'] == f for x in good)}" for f in (9.0, *LADDER) if any(x["floor"] == f for x in good))
                            s += "  p95 at 1.5 / 1: " + " / ".join("%.0f" % np.median(v) if (v := [x["p95"][k] for x in good if k in x["p95"]]) else "-" for k in ("1.5", "1"))
                        print(f"{c:12s}" + s + (f"  FAILED {len(r) - len(good)}/{len(r)}" if len(good) < len(r) else ""))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); s = p.add_subparsers(dest="cmd", required=True)
    r = s.add_parser("run"); r.add_argument("--boards", type=int, nargs=2, default=[0, 4]); r.add_argument("--tests", nargs="+", default=["2"]); r.add_argument("--cases", nargs="+", default=CASES)
    r.add_argument("--stage", choices=STAGE, default="cir"); r.add_argument("--legtab"); r.add_argument("--root", default=os.path.join(HERE, "../..")); r.add_argument("--out", required=True)
    r.add_argument("--set", nargs="*", default=[], help="model keys of the runs, after the self measurement (Lq=0.3e-3: wrong motor data)")
    r.add_argument("--tag", default="all", help="OBJTAG of the bench firmware")
    r.add_argument("--vbus", type=float, default=26); r.add_argument("--vmeas", type=float, default=26); r.add_argument("--vfw", type=float); r.add_argument("--scale", action="store_true")
    r.add_argument("--jobs", type=int, default=os.cpu_count()); r.add_argument("--tmp", help="scratch directory")
    t = s.add_parser("table"); t.add_argument("files", nargs="+"); t.add_argument("--legtab")
    a = p.parse_args()
    if a.cmd == "run":
        a.vfw, a.curve, a.loss, a.root = a.vfw or a.vbus, bool({"all_curve", "all_sign", "all_sign5"} & set(a.cases)), "all_board" in a.cases, os.path.abspath(a.root)
    run(a) if a.cmd == "run" else table(a)
