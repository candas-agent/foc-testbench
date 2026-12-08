#!/usr/bin/env python3
"""
tools/lowspeed_campaign.py on the native firmware (no hardware): same protocol (velocity mode, foc_current, PI
P 0.4 I 1 Tf 0.01 unless --pi, each target a separate enable, 2 s settling excluded) and the same metrics, computed
from the dbg hall state, iq and velocity read at random times, intervals uniform in [0.5, 1.5] x --read-ms (pyOCD
reads on the bench, ~4 ms; their real distribution is not known: exponential intervals would give the 40 % interval
cv measured at 5 rad/s, but also skipped hall states and a low edge count that the bench did not show):
signed hall edges, stalls (intervals in the direction of motion > 3x nominal), interval cv, iq sd, true speed from
the net edge count. One simfw process per run, the passes differ by the noise seed.

  ./sim_lowspeed.py --fw ./simfw_f103-dev_dev --targets 2:10,-2:10,5:8 --passes 3 [--pi 0.2/0.3/0.01]
                    [--setup D0.38,DT0.2] [key=value model parameters...]
"""
import argparse, math, os, random, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

POLE_PAIRS = 15
FWD_SEQ = [2, 6, 4, 5, 1, 3]
FWD_NEXT = {FWD_SEQ[k]: FWD_SEQ[(k + 1) % 6] for k in range(6)}
SECTOR_MECH = 2 * math.pi / (6 * POLE_PAIRS)
SETTLE = 2.0
STATES = [1, 5, 4, 6, 2, 3]  # order of the stall_sectors.py table


def st(v):
    n = len(v)
    m = sum(v) / n
    return m, math.sqrt(sum((x - m) ** 2 for x in v) / n)


def run(fw, target, dur, seed, setup, params, read_ms):
    fd, tr = tempfile.mkstemp(suffix=".csv")
    os.close(fd)
    cmds = ["ME0", "VO", "MVP0.4", "MVI1", "MVF0.01", "MLC2", "MT2", "XF0"] + setup + ["MC1", f"M{target}", "ME1",
            "trace " + tr + " 0.5", f"@{dur}", "trace off", "ME0", "X"]
    p = subprocess.run([fw, f"seed={seed}"] + params, input="\n".join(cmds) + "\n", capture_output=True, text=True)
    rows = []
    with open(tr) as f:
        next(f)
        for l in f:
            x = l.split(",")
            rows.append((float(x[0]), float(x[6]), float(x[11]), int(x[13]), float(x[18]), int(x[2])))
    os.remove(tr)
    if read_ms > 0:  # PC reads at random times
        rng, keep, nxt = random.Random(seed), [], rows[0][0]
        for r in rows:
            if r[0] >= nxt:
                keep.append(r)
                nxt += rng.uniform(0.5, 1.5) * read_ms * 1e-3
        rows = keep
    t0 = rows[0][0]
    v, iq, edges, last_h, tw = [], [], [], None, []
    sect_time = {s: [] for s in STATES}
    for t, q, vel, h, w, fault in rows:
        if fault:
            return dict(fault=fault)
        if t - t0 > SETTLE:
            v.append(vel); iq.append(q); tw.append(w)
            if last_h is not None and h != last_h:
                sign = 1 if FWD_NEXT.get(last_h) == h else (-1 if FWD_NEXT.get(h) == last_h else 0)
                edges.append((t, sign, h, last_h))
        last_h = h
    tot = sum(e[1] for e in edges)
    want = (1 if tot > 0 else -1) if tot else (1 if target > 0 else -1)
    nominal = SECTOR_MECH / abs(target)
    fwd = [(t, h, lh) for t, sg, h, lh in edges if sg == want]
    back = sum(1 for e in edges if e[1] == -want)
    net = tot * want
    win = dur - SETTLE
    iv = [b[0] - c[0] for c, b in zip(fwd, fwd[1:])]
    # time spent in each hall state between two edges in the direction of motion (stall_sectors.py: per state)
    for (ta, ha, _), (tb, hb, lhb) in zip(fwd, fwd[1:]):
        if lhb == ha:
            sect_time[ha].append(tb - ta)
    mv, sv = st(v)
    mq, si = st(iq)
    mi, sdi = st(iv) if len(iv) >= 3 else (float("nan"), float("nan"))
    stalls = sum(1 for x in iv if x > 3 * nominal) if len(iv) >= 3 else -1
    return dict(fault=0, true_v=net * SECTOR_MECH / win, model_v=sum(tw) / len(tw), back=back, net=net,
                cv=sdi / mi if mi == mi else float("nan"), stalls=stalls, iq_sd=si, iq_mean=mq, vel_mean=mv, vel_sd=sv,
                sect={s: (sum(x) / len(x) / nominal if x else float("nan")) for s, x in sect_time.items()})


def campaign(fw, targets, passes=3, setup=(), params=(), read_ms=4.0, workers=None):
    """Runs every target `passes` times; returns {target: aggregated metrics (mean, min, max) + faults}."""
    jobs = [(tg, d, s) for tg, d in targets for s in range(1, passes + 1)]
    with ThreadPoolExecutor(workers or os.cpu_count() or 4) as ex:
        res = list(ex.map(lambda j: run(fw, j[0], j[1], j[2], list(setup), list(params), read_ms), jobs))
    out = {}
    for tg, _ in targets:
        rr = [r for (t, _, _), r in zip(jobs, res) if t == tg]
        a = dict(faults=[r["fault"] for r in rr if r["fault"]])
        rr = [r for r in rr if not r["fault"]]
        for k in ("stalls", "cv", "iq_sd", "iq_mean", "vel_sd", "true_v", "back"):
            x = [r[k] for r in rr]
            a[k] = (sum(x) / len(x), min(x), max(x)) if x else (float("nan"),) * 3
        a["sect"] = {s: sum(r["sect"][s] for r in rr) / len(rr) for s in STATES} if rr else {}
        out[tg] = a
    return out


def fmt(tg, a, sectors=False):
    if not a["iq_sd"] or a["iq_sd"][0] != a["iq_sd"][0]:
        return f"{tg:+g}: faults {a['faults']}"
    def g(k, sc=1, f="{:.2f}"):
        m, lo, hi = (x * sc for x in a[k])
        return (f + " ({}-{})").format(m, f.format(lo), f.format(hi))
    s = (f"{tg:+g}: stalls {g('stalls', f='{:.1f}')} cv {g('cv', 100, '{:.0f}')}% iq sd {g('iq_sd')} "
         f"iq mean {g('iq_mean')} est v sd {g('vel_sd')} true v {g('true_v')} back {g('back', f='{:.0f}')}"
         + (f" faults {a['faults']}" if a["faults"] else ""))
    if sectors:
        s += " | sectors " + " ".join(f"{k}:{v:.2f}" for k, v in a["sect"].items())
    return s


def parse_targets(t):
    return [(float(x.split(":")[0]), float(x.split(":")[1])) for x in t.split(",")]


def pi_setup(pi):
    kp, ki, tf = pi.split("/")
    return [f"MVP{kp}", f"MVI{ki}", f"MVF{tf}"]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--fw", required=True)
    a.add_argument("--targets", default="2:10,-2:10,5:8")
    a.add_argument("--passes", type=int, default=3)
    a.add_argument("--pi", default=None, help="P/I/Tf")
    a.add_argument("--setup", default="", help="bench commands after the PI, separated by commas (or by ; when a command has commas), e.g. D0.38,DT0.2")
    a.add_argument("--read-ms", type=float, default=4, help="mean interval of the PC reads [ms], 0: every 0.5 ms")
    a.add_argument("--sectors", action="store_true", help="also print the mean time per hall state / nominal")
    a.add_argument("--label", default="")
    a.add_argument("params", nargs="*", help="model key=value")
    o = a.parse_args()
    targets = parse_targets(o.targets)
    setup = (pi_setup(o.pi) if o.pi else []) + [c for c in o.setup.split(";" if ";" in o.setup else ",") if c]
    res = campaign(o.fw, targets, o.passes, setup, o.params, o.read_ms)
    print(f"{o.label} " + " || ".join(fmt(tg, res[tg], o.sectors) for tg, _ in targets), flush=True)


if __name__ == "__main__":
    main()
