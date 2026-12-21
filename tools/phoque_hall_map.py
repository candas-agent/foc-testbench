#!/usr/bin/env python3
"""Hall edges against the SC60228 encoder on the Phoque2 (Candas1/simplefoc-work#124). No motor: turn the can by hand.

Reads the `E t_us from to raw pos` lines of the phoque2 firmware (`H1` command, src/phoque2/main.cpp), from the serial
port or from a saved log, and prints:
  - the pole pairs (hall edges per mechanical turn / 6),
  - the electrical angle of each of the 6 hall boundaries in the encoder frame, per direction (hysteresis),
  - the hall/encoder offset (best 60 deg grid) and the error of each boundary against that grid,
  - the spread of each boundary over the pole pairs (magnet / sensor placement per pole).

    python tools/phoque_hall_map.py --port COM9 --seconds 60 --log hall.txt   # turn the can slowly, both directions
    python tools/phoque_hall_map.py --file hall.txt [--pp 7]
    python tools/phoque_hall_map.py --selftest

Angles in electrical degrees. The firmware polls the halls and the encoder in the same pass (no interrupt): by hand
the timing error is far below a degree.
"""
import argparse
import math
import random
import sys
import time

CPR = 4096  # SC60228 counts per mechanical turn


def parse(lines):
    edges = []
    for ln in lines:
        p = ln.split()
        if len(p) == 6 and p[0] == "E":
            t, a, b, raw, pos = (int(x) for x in p[1:])
            edges.append((t, a, b, raw, pos))
    return edges


def read_serial(port, seconds, log):
    import serial  # pyserial
    out = []
    with serial.Serial(port, 115200, timeout=0.2) as s:
        s.write(b"H1\n")
        t_end = time.time() + seconds
        print(f"turn the can slowly by hand, both directions, for {seconds} s ...", file=sys.stderr)
        while time.time() < t_end:
            ln = s.readline().decode(errors="replace").strip()
            if ln:
                out.append(ln)
        s.write(b"H0\nL\n")
        time.sleep(0.3)
        out += [x.decode(errors="replace").strip() for x in s.readlines()]
    if log:
        with open(log, "w") as f:
            f.write("\n".join(out) + "\n")
    return out


def cmean(deg):
    """circular mean [deg] and circular spread (sd-like, deg)"""
    if not deg:
        return float("nan"), float("nan")
    c = sum(math.cos(math.radians(d)) for d in deg) / len(deg)
    s = sum(math.sin(math.radians(d)) for d in deg) / len(deg)
    r = min(1.0, math.hypot(c, s))
    sd = math.degrees(math.sqrt(-2 * math.log(r))) if r > 0 else 180.0
    return math.degrees(math.atan2(s, c)) % 360, sd


def wrap180(d):
    return (d + 180) % 360 - 180


def pole_pairs(edges):
    """edges per mechanical turn over the longest run in one direction (no turning back) / 6"""
    best = (0, 0.0)
    i = 0
    while i < len(edges) - 1:
        j = i
        sgn = 0
        while j + 1 < len(edges):
            d = edges[j + 1][4] - edges[j][4]
            if d == 0 or (sgn and (d > 0) != (sgn > 0)) or edges[j + 1][1] == edges[j][2] and edges[j + 1][2] == edges[j][1]:
                break  # standstill, turned back, or bounce (A->B then B->A)
            sgn = sgn or (1 if d > 0 else -1)
            j += 1
        n = j - i
        turns = abs(edges[j][4] - edges[i][4]) / CPR
        if n > best[0]:
            best = (n, turns)
        i = j + 1 if j > i else i + 1
    n, turns = best
    if turns < 0.9:
        return None, n, turns
    return n / (6 * turns), n, turns


def analyse(edges, pp=None):
    if len(edges) < 12:
        print("not enough edges (turn at least one full turn)")
        return None
    pp_est, n, turns = pole_pairs(edges)
    if pp_est is None:
        print(f"no run of a full turn in one direction (best {turns:.2f} turn, {n} edges): give --pp")
    else:
        print(f"pole pairs: {pp_est:.2f} ({n} edges over {turns:.2f} turn in one direction)")
    if pp is None:
        if pp_est is None:
            return None
        pp = round(pp_est)
    print(f"using pp = {pp}")

    # direction of each edge from the encoder movement since the previous edge
    groups = {}  # (boundary, direction) -> [(elec deg, pole index)]
    prev = None
    for e in edges:
        t, a, b, raw, pos = e
        if a == b or a in (0, 7) or b in (0, 7):
            prev = e
            continue
        d = (pos - prev[4]) if prev else 0
        prev = e
        if d == 0:
            continue
        elec = (pp * pos * 360.0 / CPR) % 360
        pole = int((pos % CPR) * pp // CPR)
        key = (min(a, b), max(a, b))
        groups.setdefault((key, 1 if d > 0 else -1), []).append((elec, pole))
    bounds = sorted({k for k, _ in groups})
    if len(bounds) != 6:
        print(f"warning: {len(bounds)} hall boundaries seen instead of 6: {bounds}")

    rows = []
    for k in bounds:
        up = [g[0] for g in groups.get((k, 1), [])]
        dn = [g[0] for g in groups.get((k, -1), [])]
        m_up, sd_up = cmean(up)
        m_dn, sd_dn = cmean(dn)
        m_all, _ = cmean(up + dn) if not (up and dn) else cmean([m_up, m_dn])
        rows.append((k, m_all, m_up, m_dn, sd_up, sd_dn, len(up), len(dn)))
    rows.sort(key=lambda r: r[1])
    # best 60 deg grid: offset = circular mean of (angle - 60 k), k in the sorted order
    off, _ = cmean([(r[1] - 60 * i) % 360 for i, r in enumerate(rows)])
    print(f"hall/encoder offset (first boundary, grid fit): {off:.1f} deg el.")
    print("boundary   angle  error | +dir    -dir  hyst | sd+   sd-  | n+  n-")
    errs = []
    for i, (k, m, mu, md, su, sdn, nu, nd) in enumerate(rows):
        err = wrap180(m - off - 60 * i)
        errs.append(err)
        hyst = wrap180(mu - md) if nu and nd else float("nan")
        print(f"  {k[0]}-{k[1]}    {m:6.1f} {err:+6.2f} | {mu:6.1f} {md:6.1f} {hyst:+5.2f} | {su:4.2f} {sdn:5.2f} | {nu:3d} {nd:3d}")
    print(f"max |edge error| {max(abs(x) for x in errs):.2f} deg el., sd {math.sqrt(sum(x * x for x in errs) / len(errs)):.2f}")

    # spread over the pole pairs: the same boundary at each pole, both directions pooled after removing the hysteresis
    worst = 0.0
    for k, m, mu, md, *_ in rows:
        per_pole = {}
        for sgn, mm in ((1, mu), (-1, md)):
            for elec, pole in groups.get((k, sgn), []):
                if not math.isnan(mm):
                    per_pole.setdefault(pole, []).append(wrap180(elec - mm))
        means = [sum(v) / len(v) for v in per_pole.values()]
        if means:
            worst = max(worst, max(means) - min(means))
    print(f"spread of a boundary between poles (max - min over poles, worst boundary): {worst:.2f} deg el.")
    return {"pp": pp, "offset": off, "errors": errs}


def selftest():
    random.seed(1)
    pp, off = 7, 23.0
    err_true = [0.0, 2.0, -1.5, 0.5, -2.5, 1.0]   # boundary errors, in order of the grid
    hyst = 1.2                                     # deg el., + direction later than - direction
    seq = [1, 3, 2, 6, 4, 5]                       # hall states in the + direction
    # boundary i is between seq[i-1] and seq[i] at elec = off + 60 i + err_true[i]
    edges, pos, t, state = [], 0.0, 0, None
    path = [0.0, 1.5 * CPR, -0.2 * CPR, 1.2 * CPR]  # by hand: 1.5 turn forward, back 1.7, forward again
    for a, b in zip(path, path[1:]):
        step = 1.0 if b > a else -1.0
        x = a
        while (x - b) * step < 0:
            x += step * random.uniform(0.2, 1.0)
            pole_jit = 0.6 * math.sin(2 * math.pi * int((x % CPR) * pp // CPR) / pp)  # per-pole placement
            elec = (pp * x * 360.0 / CPR) % 360
            shift = (hyst / 2 if step > 0 else -hyst / 2) + pole_jit
            # state: boundary i at off + 60 i + err_true[i] (+ shift), measured from boundary 0
            rel0 = (elec - shift - off - err_true[0]) % 360
            idx = max(i for i in range(6) if rel0 >= 60 * i + err_true[i] - err_true[0])
            s = seq[idx]
            if state is None:
                state = s
            elif s != state:
                raw = int(round(x)) % CPR
                edges.append((t, state, s, raw, int(round(x))))
                state = s
            t += 100
    r = analyse(edges)
    ok = r and r["pp"] == pp and max(abs(a - b) for a, b in zip(r["errors"], [e - sum(err_true) / 6 for e in err_true])) < 0.6
    print("selftest", "OK" if ok else "FAILED")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--log", help="save the raw lines (with --port)")
    ap.add_argument("--file", help="analyse a saved log")
    ap.add_argument("--pp", type=int, help="pole pairs (else estimated)")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.file:
        lines = open(a.file).read().splitlines()
    elif a.port:
        lines = read_serial(a.port, a.seconds, a.log)
    else:
        ap.error("--port, --file or --selftest")
    for ln in lines:
        if ln.startswith("edges="):
            print(ln)
    analyse(parse(lines), a.pp)
    return 0


if __name__ == "__main__":
    sys.exit(main())
