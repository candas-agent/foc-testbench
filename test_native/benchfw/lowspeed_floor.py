#!/usr/bin/env python3
"""
Lowest velocity target held without stalling on the native firmware (no board), Candas1/simplefoc-work#67.
sim_lowspeed.py protocol (foc_current, velocity mode, each target a separate run, dbg read every ~4 ms) over a list of
targets in both directions, optionally after a running offset learning (XA source 1, SV5 observer).

A target passes when, in every pass: no fault, no stall (forward edge interval > 3x nominal), no backward edge and the
true speed (net hall edges) within --tol of the target. Floor of a direction: the lowest target from which this one
and every higher target pass.

  ./lowspeed_floor.py --fw ./simfw_f103_6427 [--sensor ST2,SV5] [--pi 0.2/0.3/0.01] [--xa no|learn|keep]
                      [--learn 2] [--speeds 2,1,0.85,0.7,0.5] [--dur 30] [--passes 3] [key=value model parameters...]
--xa learn: XA20,1 for 60 s at --learn rad/s (same sign as the target unless --learn-fixed), then XA0 (shift kept);
keep: tracking left on during the target run.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sim_lowspeed as S  # noqa: E402


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--fw", required=True)
    a.add_argument("--sensor", default="ST2,SV5", help="sensor commands, comma separated")
    a.add_argument("--pi", default="0.2/0.3/0.01")
    a.add_argument("--dt", default="D0.38,DT0.2", help="dead-time compensation commands")
    a.add_argument("--xa", choices=["no", "learn", "keep"], default="no")
    a.add_argument("--learn", type=float, default=2.0, help="[rad/s] learning speed")
    a.add_argument("--learn-fixed", action="store_true", help="learn at +--learn for both directions")
    a.add_argument("--speeds", default="2,1,0.85,0.7,0.5,0.35,0.25")
    a.add_argument("--dur", type=float, default=30.0)
    a.add_argument("--passes", type=int, default=3)
    a.add_argument("--settle", type=float, default=4.0)
    a.add_argument("--tol", type=float, default=0.1)
    a.add_argument("params", nargs="*")
    o = a.parse_args()
    S.SETTLE = o.settle
    speeds = sorted((float(x) for x in o.speeds.split(",")), reverse=True)
    base = S.pi_setup(o.pi) + ["XT0"] + o.dt.split(",") + o.sensor.split(",")
    res = {}
    for sign in (1, -1):
        setup = list(base)
        if o.xa != "no":
            ls = o.learn if o.learn_fixed else sign * o.learn
            setup += [f"M{ls:g}", "MC1", "ME1", "XA20,1", "@60"] + (["XA0"] if o.xa == "learn" else [])
        r = S.campaign(o.fw, [(sign * s, o.dur) for s in speeds], o.passes, setup, o.params, 4.0)
        res.update(r)
    floors = {}
    for sign in (1, -1):
        floor = None
        for s in speeds:
            tg = sign * s
            x = res[tg]
            ok = (not x["faults"] and x["stalls"][2] == 0 and x["back"][2] == 0
                  and all(abs(v / s - 1) <= o.tol for v in x["true_v"][1:]))
            print(("OK  " if ok else "--  ") + S.fmt(tg, x), flush=True)
            if ok and (floor is None or floor == speeds[speeds.index(s) - 1]):
                floor = s
        floors[sign] = floor
    print(f"floor: +{floors[1]} / -{floors[-1]} rad/s ({o.sensor}, PI {o.pi}, XA {o.xa})")


if __name__ == "__main__":
    main()
