#!/usr/bin/env python3
"""
Start from standstill without halls, on the boards of compensate_all.py (model only, Candas1/simplefoc-work#139): the MXLEMMING observer
drives the wheel 6427, 12 start angles.
  direct   observer in charge from the first instant, speed step to W
  openloop current of 1.1 A turned open loop, ramp 0 -> W in 1.5 s, then the observer takes over at W
  ./start.py [--modes direct openloop] [--speeds 1 2 3] [--cases none all] [--boards 0 4] [--jobs 4]
Held: mean speed within 10 % of W over the last 2 s and never stopped then. Back: largest turn the wrong way [electrical deg]. Peak: true current [A].
Build as in compensate_all.py.
"""
import argparse
import os
import tempfile
from concurrent.futures import ProcessPoolExecutor

import numpy as np

import compensate_all as C


def one(job):
    n, case, w, th, mode, m, raw, a = job
    a = argparse.Namespace(**{**vars(a), "set": a.set + [f"th0={th}"]})
    g, c = C.setup(case, n, a, m, raw); c = [x for x in c if x[0][:2] not in ("SE", "ST")]
    s = C.START + [f"MLC{a.current}"] + c + ["DO1"]
    with tempfile.TemporaryDirectory(dir=a.tmp) as d:
        f = os.path.join(d, "t.csv")
        if mode == "direct":
            s += ["MC1", "DO2", "M0", "ME1", "@0.3", f"trace {f} 1", f"M{w:g}", "@5"]; t0 = 0
        else:
            s += ["MC3", "M0", "ME1", "@1", f"trace {f} 1"]
            for v in np.linspace(0, w, 31)[1:]:
                s += [f"M{v:.3f}", "@0.05"]
            s += ["@1", "DO2", "MC1", "@5"]; t0 = 2.5
        C.fw(n, a, g, s + ["trace off"], 345 + 1000 * n + int(th), d)
        x = np.genfromtxt(f, delimiter=",", names=True)
    t = x["t"] - x["t"][0]; tw = x["true_w"]; end = t > t[-1] - 2; pos = np.cumsum(tw) * (t[1] - t[0]) * 15 * 180 / np.pi
    I = np.hypot(x["true_id"], x["true_iq"]); h = t > t0
    ok = x["enabled"].min() == 1 and abs(tw[end].mean() / w - 1) < .1 and tw[end].min() > .02 * w
    return dict(n=n, case=case, w=w, mode=mode, th=th, ok=bool(ok), stop=bool(abs(tw[end].mean()) < .05 * w), back=float((np.maximum.accumulate(pos) - pos).max()), peak=float(I[h].max()),
                cut=bool(x["enabled"].min() < 1), wend=float(tw[end].mean()))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--modes", nargs="+", default=["direct", "openloop"]); p.add_argument("--speeds", type=float, nargs="+", default=[1, 2, 3]); p.add_argument("--cases", nargs="+", default=["none", "all"])
    p.add_argument("--boards", type=int, nargs=2, default=[0, 4]); p.add_argument("--angles", type=int, default=12); p.add_argument("--current", type=float, default=1.1); p.add_argument("--set", nargs="*", default=[])
    p.add_argument("--tag", default="all"); p.add_argument("--jobs", type=int, default=os.cpu_count()); p.add_argument("--tmp")
    a = p.parse_args()
    a.stage, a.legtab, a.root = "cir", None, os.path.abspath(os.path.join(C.HERE, "../..")); a.vbus = a.vmeas = a.vfw = 26; a.scale = False; a.curve = "all_curve" in a.cases
    B = range(*a.boards)
    with ProcessPoolExecutor(a.jobs) as ex:
        M = list(ex.map(C.measure, *zip(*[(n, a, r) for n in B for r in (0, 1)])))
        J = [(n, c, w, 7 + th * 360 / a.angles, o, M[2 * i], M[2 * i + 1], a) for o in a.modes for w in a.speeds for c in a.cases for i, n in enumerate(B) for th in range(a.angles)]
        R = list(ex.map(one, J))
    for o in a.modes:
        for w in a.speeds:
            for c in a.cases:
                r = [x for x in R if (x["mode"], x["w"], x["case"]) == (o, w, c)]; k = [x for x in r if x["ok"]]
                print(f"{o:9s} {w:4g} rad/s {c:10s} held {len(k)}/{len(r)}  stopped {sum(x['stop'] for x in r)}  cut {sum(x['cut'] for x in r)}  back, median (worst) of the held {np.median([x['back'] for x in k] or [0]):.0f} "
                      f"({max([x['back'] for x in k] or [0]):.0f}), of all {max(x['back'] for x in r):.0f} deg  peak {np.median([x['peak'] for x in r]):.1f} ({max(x['peak'] for x in r):.1f}) A  worst boards " + " ".join(f"{n}:{sum(x['ok'] for x in r if x['n'] == n)}" for n in B))
