#!/usr/bin/env python3
"""
Gains calculated from the measured constants (src/motorid/tune.c, Candas1/simplefoc-work#139) against the ones set by hand on the bench,
on the F103 bench firmware and the model of the 6427 wheel (no board). Build the firmware as said in compensate_all.py (OBJTAG=all).

  ./autotune.py                 all cases;  --only 'wheel'; --friction 0.7;  --slowest 1 2 5: lowest speed given to the calculation;  --err 0.1: constants wrong by +-10 %

current step on d (0.5 -> 1.2 A, true current): overshoot [%], settling within 10 % [ms]
speed: load step of half the dry friction at 2 rad/s: dip [rad/s], back within 10 % [s]; start 0 -> 1 rad/s: time to 0.9 [s], overshoot;
reversal +2 -> -2: time to -1.8 [s]; ripple of the true speed at 2 and 5 rad/s [mrad/s]
"""
import argparse, ctypes, os, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
import adrc_compare as A
import charac_check as C

HERE = os.path.dirname(os.path.abspath(__file__)); FW = os.path.join(HERE, "simfw_f103_all")
WHEEL = dict(R=.155, Ld=.358e-3, Lq=.430e-3, kv=17.17, J=.0057, tc=.177)


class In(ctypes.Structure): _fields_ = [(k, ctypes.c_float) for k in "r l flux pole_pairs inertia loop outer steps slowest".split()]
class Loop(ctypes.Structure): _fields_ = [(k, ctypes.c_float) for k in "p i tf".split()]
class Out(ctypes.Structure): _fields_ = [("current", Loop), ("velocity", Loop), ("wc", ctypes.c_float), ("wv", ctypes.c_float)]


def lib():
    so = os.path.join(tempfile.gettempdir(), "tune.so")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-shared", "-fPIC", "-o", so, os.path.join(HERE, "../../src/motorid/tune.c")], check=True); return ctypes.CDLL(so)


def gains(T, m, slowest, loop=536e-6, steps=90):
    psi = 60 / (2 * np.pi) / np.sqrt(3) / 15 / m["kv"]; o = Out()
    T.tune(ctypes.byref(In(m["R"] + .008, min(m["Ld"], m["Lq"]), psi, 15, m["J"], loop, loop, steps, slowest)), ctypes.byref(o)); return o


def cmds(o):
    c, v = o.current, o.velocity
    return [f"M{q}{k}{x:.5g}" for q in "QD" for k, x in (("P", c.p), ("I", c.i), ("F", c.tf))] + [f"MVP{v.p:.5g}", f"MVI{v.i:.5g}", f"MVF{v.tf:.5g}"]


COMP = ["ST0", "D0.4277", "DT0.1315", "MLU12", "MLC2.5"]
PRE = ["ME0", "VO", "XF0", "XH0", "XT0", "XS0", "XI0", "MT2", "M0"]
def params(m, seed): return dict(m, seed=seed, gaina=.0108 / .008 - 1, gainb=.0114 / .008 - 1)


def step(m, g, seed):
    with tempfile.TemporaryDirectory() as d:
        rec, s = os.path.join(d, "r"), os.path.join(d, "s")
        open(s, "w").write("\n".join(PRE + COMP + g + ["MC0", "ME1", "XJ0.5", "@1.5", f"rec {rec} 62.5"] + ["@1", "XJ1.2", "@1", "XJ0.5"] * 4 + ["rec off", "quit"]) + "\n")
        subprocess.run([FW, "echo=0", "stamp=0", "script=" + s] + [f"{k}={v}" for k, v in params(m, seed).items()], capture_output=True)
        y = np.fromfile(rec, np.float32).reshape(-1, 4)[:, 1]
    k = lambda t: int(t * 16000); st = np.mean([y[k(1 + 2 * j) - 160:k(1 + 2 * j) + 3200] for j in range(4)], 0)
    y0, y1 = st[:140].mean(), st[-1600:].mean(); z = np.convolve((st - y0) / (y1 - y0), np.ones(8) / 8, "same")[:-8]
    return 100 * (z.max() - 1), (np.nonzero(abs(z - 1) > .1)[0][-1] - np.nonzero(z > .1)[0][0]) / 16


def speed(m, g, seed):
    s0, prm = PRE + COMP + g + ["MC1"], params(m, seed); A_, = C.run(FW, s0 + ["M2", "ME1", "@5", "TRACE", "@2", f"set tl={.5 * m['tc']}", "@3", "TRACEOFF", "ME0"], prm, trace_ms=1)[1]
    t, w = A_["t"], A.smooth(A_["t"], A_["tw"], 200); t0 = t[0] + 2; ok = (t >= t0) & (t < t[-1] - .1); dip = 2 - w[ok].min(); bad = np.where(ok & (abs(w - 2) > .2))[0]; rip = 1e3 * A_["tw"][t < t0 - .1].std()
    B, = C.run(FW, s0 + ["M0", "ME1", "@1", "TRACE", "M1", "@3", "TRACEOFF", "ME0"], prm, trace_ms=1)[1]; tb, wb = B["t"] - B["t"][0], A.smooth(B["t"], B["tw"], 100); i = np.where(wb > .9)[0]
    D, = C.run(FW, s0 + ["M2", "ME1", "@5", "TRACE", "M-2", "@3", "TRACEOFF", "ME0"], prm, trace_ms=1)[1]; td, wd = D["t"] - D["t"][0], A.smooth(D["t"], D["tw"], 100); j = np.where(wd <= -1.8)[0]
    E, = C.run(FW, s0 + ["M5", "ME1", "@4", "TRACE", "@2", "TRACEOFF", "ME0"], prm, trace_ms=1)[1]
    return dip, t[bad[-1]] - t0 if len(bad) else 0, tb[i[0]] if len(i) else 9, wb.max() - 1, td[j[0]] if len(j) else 9, rip, 1e3 * E["tw"].std()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument("--slowest", nargs="+", type=float, default=[4]); ap.add_argument("--err", type=float, default=0); ap.add_argument("--friction", type=float, default=0, help="also with this part of the dry friction given in advance (firmware command XF)"); ap.add_argument("--only"); a = ap.parse_args(); T = lib()
    hand = lambda m: []                     # as the bench: current PI of the board file (100 Hz from the R and L of the wheel, filter 2 ms), speed PI set by hand
    w0 = 628.3; H = [f"M{q}{k}{x:.5g}" for q in "QD" for k, x in (("P", .37e-3 * w0), ("I", .18 * w0), ("F", .002))] + ["MVP0.2", "MVI0.3", "MVF0.01"]
    motors = {"wheel": WHEEL, "wheel, inertia x4": dict(WHEEL, J=.0228), "wheel, inertia x20": dict(WHEEL, J=.114), "inertia x0.3": dict(WHEEL, J=.0017), "R x3, L x3": dict(WHEEL, R=.465, Ld=1.07e-3, Lq=1.29e-3), "KV x3": dict(WHEEL, kv=51.5, tc=.059, J=.0019)}
    jobs = []
    for n, m in motors.items():
        if a.only and a.only != n: continue
        jobs.append((n, "hand", H, m))
        for s in a.slowest:
            for e in ((0,) if not a.err else (a.err, -a.err)):
                x = {k: v * (1 + e * q) for (k, v), q in zip(m.items(), (1, -1, -1, 1, 1, 0))}; o = gains(T, x, s); jobs.append((n, f"calculated {s:g} rad/s" + (f" {e:+.0%}" if e else ""), cmds(o), m))
                if a.friction: jobs.append((n, f"  same + friction", cmds(o) + [f"XF{a.friction * m['tc'] / (60 / (2 * np.pi) / np.sqrt(3) * 1.5 / m['kv']):.3f}"], m))
    print(f"{'motor':20s} {'gains':22s} | {'current P I':14s} step: over settle | {'speed P I':12s} | load: dip  back | start over  | reversal | ripple 2, 5 rad/s")
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        F = [([ex.submit(step, m, g, s) for s in (1, 2)], [ex.submit(speed, m, g, s) for s in (1, 2)]) for _, _, g, m in jobs]
        for (n, w, g, m), (p, q) in zip(jobs, F):
            u, v = np.mean([x.result() for x in p], 0), np.mean([x.result() for x in q], 0)
            print(f"{n:20s} {w:22s} | {g[0][3:]:>7s} {g[1][3:]:>6s} {u[0]:8.0f} % {u[1]:5.1f} ms | {g[6][3:]:>6s} {g[7][3:]:>5s} | {v[0]:7.2f} {v[1]:5.2f} | {v[2]:5.2f} {v[3]:+5.2f} | {v[4]:6.2f}   | {v[5]:5.0f} {v[6]:5.0f}", flush=True)


if __name__ == "__main__":
    main()
