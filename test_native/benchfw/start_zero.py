#!/usr/bin/env python3
"""
Zero of the current sensors measured again before each start (firmware command XZS, Candas1/simplefoc-work#98), on the
random F103 6427 boards of compensate_all.py (model only; build the firmware as said there).

  ./start_zero.py left  --boards 0 20                zero error left on each board, per duration and method, in real mA
  ./start_zero.py run   --boards 0 20 --tests 2 5 --out r.jsonl      speed and current ripple, with and without it
  ./start_zero.py table r.jsonl
  ./start_zero.py push                               wheel pushed by hand while the zero is measured

Methods: mode 0 the three phases at 50 % (our F103 start-up calibration, driver enabled), 1 low sides always on, 2 50 % corrected by
the measured leg offsets.
"""
import argparse
import json
import os
import re
import tempfile
from concurrent.futures import ProcessPoolExecutor, as_completed

import numpy as np

import compensate_all as ca

FOUND = re.compile(r"error found \[A\]: a (\S+) b (\S+) (\w+)")
K = np.array([.74, .70])                 # read amps of the uncalibrated sense -> real amps, as compensate_all.fw


def found(out):
    return [(1e3 * float(a), 1e3 * float(b), w) for a, b, w in FOUND.findall(out)]


def job_left(j):
    n, T, mode, m, mraw, a = j
    g, cmds = ca.setup("all", n, a, m, mraw)
    with tempfile.TemporaryDirectory() as d:
        s = ca.START + cmds + ["MC0"]
        for k in range(a.repeat):         # one zero of the method under test, then the truth: 5 s without any switching (0.9 mA of noise)
            s += [f"XZS{T},500,{mode}", "ME1", "ME0", "@0.2", "XZS5,500,1", "ME1", "ME0", "@0.2"]
        f = np.array([x[:2] for x in found(ca.fw(n, a, g, s, 91 + 1000 * n, d))]).reshape(-1, 2, 2)
    return n, T, mode, f[:, 1]


def left(a):
    B = range(*a.boards)
    with ProcessPoolExecutor(a.jobs) as ex:
        M = list(ex.map(ca.measure, *zip(*[(n, a, r) for n in B for r in (0, 1)])))
        J = [(n, T, mode, M[2 * i], M[2 * i + 1], a) for i, n in enumerate(B) for T, mode in a.methods]
        R = list(ex.map(job_left, J))
    print("zero error left [mA], a and b together: rms over the repeats and boards | mean per board: rms (worst) | scatter of one board")
    for T, mode in a.methods:
        r = np.array([x[3] for x in R if x[1:3] == (T, mode)])      # boards, repeats, phases
        mb = r.mean(1)
        print(f"{T:5g} s mode {mode}: {np.sqrt((r**2).mean()):5.1f} | {np.sqrt((mb**2).mean()):5.1f} ({abs(mb).max():.1f}) | {np.sqrt(r.var(1, ddof=1).mean()) if a.repeat > 1 else 0:.1f}")


# name: (case of compensate_all, commands added, model keys)
VAR = {"none": ("none", [], None), "none_z": ("none", ["XZS1"], None), "all": ("all", [], None), "all_z": ("all", ["XZS1"], None),
       "all_z02": ("all", ["XZS0.2"], None), "all_z1": ("all", ["XZS1,50,1"], None), "all_z2": ("all", ["XZS1,50,2"], None), "all_gone": ("all", [], (0, 0))}
for mA in (3, 5, 10, 15, 20):               # error common to both sensors (warm-up) / opposite, real mA, after a perfect zero
    VAR[f"all_c{mA}"] = ("all", ["XZS5,50,1"], (-mA, -mA)); VAR[f"all_o{mA}"] = ("all", ["XZS5,50,1"], (mA, -mA))
VAR["all_c0"] = ("all", ["XZS5,50,1"], (0, 0))


def job_run(j):
    n, name, t, m, mraw, a = j
    case, add, off = VAR[name]
    g, cmds = ca.setup(case, n, a, m, mraw)
    a = argparse.Namespace(**vars(a)); a.set = []
    try:
        with tempfile.TemporaryDirectory(dir=a.tmp) as d:
            if name[:5] in ("all_c", "all_o"):       # the error appears after the zero, as a drift: shift of the reading
                o = np.array(off) / 1e3
                cmds = cmds + add + ["MC0", "ME1", "ME0", "@0.2", "XZS0", f"XO{o[0]:.4f},{o[1]:.4f}", "MC1"]
            else:
                cmds = cmds + add
                if off is not None:
                    a.set = [f"offa={off[0]}", f"offb={off[1]}"]
            r = ca.t_obs(n, a, g, cmds, d) if t == "obs" else ca.t_speed(n, a, g, cmds, float(t), d)
    except Exception as e:
        r = dict(bad=2, err=repr(e)[:200])
    return dict(board=n, case=name, test=t, stage=a.stage, **{k: (float(v) if not isinstance(v, (dict, str)) else v) for k, v in r.items()})


def run(a):
    B = range(*a.boards)
    with ProcessPoolExecutor(a.jobs) as ex, open(a.out, "a") as f:
        M = list(ex.map(ca.measure, *zip(*[(n, a, r) for n in B for r in (0, 1)])))
        for q in as_completed([ex.submit(job_run, (n, c, t, M[2 * i], M[2 * i + 1], a)) for t in a.tests for i, n in enumerate(B) for c in a.cases]):
            f.write(json.dumps(q.result()) + "\n"); f.flush()


def table(a):
    L = [json.loads(x) for p in a.files for x in open(p)]
    for stage in sorted({x["stage"] for x in L}):
        for t in sorted({x["test"] for x in L}):
            S = [x for x in L if x["stage"] == stage and x["test"] == t]
            if not S:
                continue
            col = ["floor"] if t == "obs" else ["spd", "cur", "A"]
            print(f"\n{stage}, test {t}: median (worst) " + ", ".join(col))
            for c in VAR:
                r = [x for x in S if x["case"] == c]; ok = [x for x in r if "bad" not in x]
                if r:
                    print(f"{c:10s}" + "".join("%9.3g (%5.3g)" % (np.median(v := [x[q] for x in ok]), max(v)) for q in col if ok) + f"   {len(ok)}/{len(r)}")


def job_push(j):
    w, th, mode, a = j
    a = argparse.Namespace(**vars(a)); a.set = [f"th0={20 + 60 * th / a.repeat}"]      # anywhere between two hall edges
    with tempfile.TemporaryDirectory() as d:
        tr = os.path.join(d, "t.csv")     # speed imposed: no dry friction, a large viscous one and the torque that goes with it
        o = ca.fw(-1, a, np.ones(2), ca.START + ["MC0", f"XZS5,500,{mode}", "ME1", "ME0", f"XZS{a.time},{a.max},{mode}", "set tc=0", "set brake=0", "set B=50", f"set tl={-50 * w}", "@0.3", f"trace {tr} 5", "ME1", "trace off", "ME0"], 7 + th, d)
        x = np.genfromtxt(tr, delimiter=",", names=True); F = found(o)[1]
    return w, mode, x["true_w"].mean(), F


def push(a):
    """wheel turned by hand at a steady speed, motor disabled, then a start: is the zero measured on the way refused, or how wrong?"""
    with ProcessPoolExecutor(a.jobs) as ex:
        R = list(ex.map(job_push, [(w, th, mode, a) for w in a.speed for mode in a.modes for th in range(a.repeat)]))
    print("speed [rad/s], mode: refused | largest error accepted [mA] | largest error seen [mA]")
    for w in a.speed:
        for mode in a.modes:
            r = [x for x in R if x[:2] == (w, mode)]; e = lambda q: max([max(abs(x[3][0]), abs(x[3][1])) for x in q], default=0)
            print(f"{w:6g} (true {np.mean([x[2] for x in r]):.3f}) mode {mode}: {sum(x[3][2] != 'removed' for x in r)}/{len(r)} | {e([x for x in r if x[3][2] == 'removed']):.0f} | {e(r):.0f}")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); s = p.add_subparsers(dest="cmd", required=True)
    for name in ("left", "run", "push"):
        r = s.add_parser(name); r.add_argument("--boards", type=int, nargs=2, default=[0, 4])
        r.add_argument("--stage", choices=ca.STAGE, default="cir"); r.add_argument("--legtab"); r.add_argument("--root", default=os.path.join(ca.HERE, "../..")); r.add_argument("--tag", default="all")
        r.add_argument("--jobs", type=int, default=os.cpu_count()); r.add_argument("--tmp"); r.add_argument("--set", nargs="*", default=[])
        if name == "left":
            r.add_argument("--repeat", type=int, default=4)
            r.add_argument("--methods", type=lambda q: (float(q.split(",")[0]), int(q.split(",")[1])), nargs="+", default=[(.05, 0), (.1, 0), (.2, 0), (.5, 0), (1., 0), (2., 0), (1., 1), (1., 2)])
        if name == "run":
            r.add_argument("--tests", nargs="+", default=["2"]); r.add_argument("--cases", nargs="+", default=["none", "none_z", "all", "all_z", "all_gone"], choices=VAR); r.add_argument("--out", required=True)
        if name == "push":
            r.add_argument("--speed", type=float, nargs="+", default=[0, .02, .05, .1, .3, 1, 3]); r.add_argument("--modes", type=int, nargs="+", default=[0, 1]); r.add_argument("--repeat", type=int, default=6); r.add_argument("--max", type=float, default=50); r.add_argument("--time", type=float, default=1)
    t = s.add_parser("table"); t.add_argument("files", nargs="+")
    a = p.parse_args(); dict(left=left, run=run, table=table, push=push)[a.cmd](a)
