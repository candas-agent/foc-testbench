#!/usr/bin/env python3
"""
Gen 1 mainboard (GD32F103 / STM32F103), env zerocount_f103 (src/zerocount): cost of CurrentSense::getABCurrents() before / after the
CurrentPhases type, and number of current reads that are EXACTLY 0 (one offset calibration of 2 s, then --count new
conversions, repeated --cals times). Does not flash.

  python tools/zero_count.py --elf <elf> --timing                     cycles only
  python tools/zero_count.py --elf <elf> --cals 5 --json off.json     outputs disabled (no go needed)
  python tools/zero_count.py --elf <elf> --cals 150 --pwm --json pwm.json   PWM 50 % on the three phases = 0 V:
        ONLY after the owner's go, motor disconnected. The outputs go off if this tool stops (heartbeat 1 s).

  python tools/zero_count.py --elf <elf> --cals 5 --on-code --json oncode.json   outputs disabled: as soon as a
        calibration ends, the two offsets are moved onto the nearest code that the ADC gives, by the probe: the
        case where an exact 0 is possible. Also reads pairs of codes and computes getABCurrents() before / after on
        the PC as if the sensors were on A and C, with 1 A added to the second one. Refused with --pwm.

Several ST-Links: BENCH_PROBE=<serial> or --probe. Then --report <json> recomputes the summary without the board: it
also simulates the calibration with the measured ADC codes (how many calibrations allow an exact 0).
"""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))

MAGIC, PWM_KEY, NB = 0x5E2F0103, 0x0FF50000, 96
FMT = f"<12I 2I2I 2f f 2I2I f 2I{2 * NB}I 12I12I 2I 4I4I 2f".replace(" ", "")
OFF = {"cmd": 16, "key": 20, "heartbeat": 24, "count_n": 28}
ADC1_JDR1 = 0x4001243C  # then JDR2: phases A and B, one injected group per PWM period
ERRORS = ["ok", "init failed", "no key", "heartbeat lost", "overcurrent", "no ADC conversion"]


def parse(raw):
    v = list(struct.unpack(FMT, raw))
    take = lambda n: [v.pop(0) for _ in range(n)]
    r = dict(zip("magic state error cpu_hz cmd key heartbeat count_n runs pwm_on n overrun".split(), take(12)))
    r["zero"], r["can_zero"], r["offset"] = take(2), take(2), take(2)
    r["conv"], r["code_min"], r["code_max"], r["vbus"], r["bin0"] = take(1)[0], take(2), take(2), take(1)[0], take(2)
    r["hist"] = [take(NB), take(NB)]
    r["cyc_mean"], r["cyc_min"] = [take(3) for _ in range(4)], [take(3) for _ in range(4)]
    r["foc_mean"], r["phase_mean"] = take(2)
    r["same_cases"], r["diff"] = take(4), take(4)
    r["wrong"] = take(2)
    assert not v
    return r


def show_timing(r):
    mhz = r["cpu_hz"] / 1e6
    print(f"getABCurrents, cycles at {mhz:.0f} MHz (call included): mean (min)")
    for w, name in enumerate(("A B C", "A B", "A C", "B C")):
        m, n = r["cyc_mean"][w], r["cyc_min"][w]
        print(f"  sensors {name:6s} before {m[0]:4d} ({n[0]})  after {m[1]:4d} ({n[1]})  after, Unknown {m[2]:4d} ({n[2]})"
              f"  gain {m[0] - m[1]:+d} cycles = {(m[0] - m[1]) / mhz:+.2f} us;"
              f"  {r['diff'][w]} of {r['same_cases'][w]} results differ")
    print(f"  library getFOCCurrents (A B) {r['foc_mean']}, of which getPhaseCurrents {r['phase_mean']}")
    print(f"  A C, a = 0, c = 1 A: beta before {r['wrong'][0]:.4f}, after {r['wrong'][1]:.4f} (right: -1.1547)")


def report(d):
    import numpy as np
    recs = d["records"]
    print(f"{'PWM 0 V' if d['pwm'] else 'outputs off'}: {len(recs)} calibrations, "
          f"{sum(r['n'] for r in recs)} new conversions, Vbus {recs[0]['vbus']:.1f} .. {recs[-1]['vbus']:.1f} V, "
          f"{sum(r['overrun'] for r in recs)} skipped")
    f = np.float32
    conv = f(3.3) / f(4096)
    rng = np.random.default_rng(1)
    for p, name in enumerate("AB"):
        tot = {}
        for r in recs:
            for k, c in enumerate(r["hist"][p]):
                if c:
                    tot[r["bin0"][p] + k] = tot.get(r["bin0"][p] + k, 0) + c
        n, inside = sum(r["n"] for r in recs), sum(tot.values())
        zeros, can = sum(r["zero"][p] for r in recs), sum(1 for r in recs if r["can_zero"][p])
        off = [r["offset"][p] / r["conv"] for r in recs]
        print(f" phase {name}: {zeros} exact zeros / {n}; {can} of {len(recs)} calibrations allow an exact 0; offset "
              f"{min(off):.3f} .. {max(off):.3f} codes; codes {min(r['code_min'][p] for r in recs)} .. "
              f"{max(r['code_max'][p] for r in recs)}")
        if not inside:
            print("   no code in the histogram window")
            continue
        codes = np.array(sorted(tot))
        prob = np.array([tot[c] for c in codes]) / inside
        mean = float((codes * prob).sum())
        sd = float(((codes - mean) ** 2 * prob).sum()) ** 0.5
        print(f"   sd {sd:.2f} codes, most frequent code {prob.max() * 100:.1f} % of the reads, "
              f"{100 * (1 - inside / n):.2f} % outside the histogram")
        # calibrations simulated in float as on the board (independent reads with the measured distribution)
        runs, hit, share = 20000, 0, []
        s = np.zeros(runs, dtype=f)
        for _ in range(2000):
            s += rng.choice(codes, size=runs, p=prob).astype(f) * conv
        o = s / f(2000)
        for c, q in zip(codes, prob):
            m = int(np.count_nonzero(f(c) * conv - o == 0))
            hit += m
            share += [q] * m
        print(f"   simulated: {hit} of {runs} calibrations allow an exact 0"
              + (f"; then {100 * sum(share) / len(share):.0f} % of the reads are 0" if hit else ""))


def ab_currents(a, c, by_value):
    """alpha, beta of getABCurrents() (BLDC) with sensors on A C: by_value = dev ae7b3ad (a phase at 0 is taken for the
    one without sensor), else the CurrentPhases type (PhasesAC)."""
    b = 0.0
    if by_value and c == 0:
        pass                    # "A B measured"
    elif by_value and a == 0:
        a = -c - b              # "B C measured"
    else:
        b = -a - c
    return a, (a + 2 * b) / 3 ** 0.5


def read_pairs(t, n):
    return [tuple(v & 0xFFFF for v in t.read_memory_block32(ADC1_JDR1, 2)) for _ in range(n)]


def force_on_code(t, cs, r, seen):
    """Offsets of the current sense moved onto the nearest code that the ADC gives (at least 3 times in the pairs `seen`:
    the GD32F103 board 3946 only gives odd codes). Returns the address, the codes and the floats."""
    import numpy as np
    raw = bytes(t.read_memory_block8(cs[0], cs[1]))
    pair = struct.pack("<2f", *r["offset"])  # offset_ia, offset_ib follow each other
    at = raw.find(pair)
    if at < 0 or raw.find(pair, at + 1) >= 0:
        sys.exit("offsets not found (or found twice) in the current sense object: nothing written")
    codes = []
    for p in range(2):
        got = [x[p] for x in seen]
        codes.append(min((c for c in set(got) if got.count(c) >= 3), key=lambda c: abs(c - r["offset"][p] / r["conv"])))
    new = struct.pack("<2f", *(np.float32(c) * np.float32(r["conv"]) for c in codes))
    t.write_memory_block32(cs[0] + at, list(struct.unpack("<2I", new)))
    return cs[0] + at, codes, new


def show_on_code(recs):
    for p, name in enumerate("AB"):
        n, z = sum(r["n"] for r in recs), sum(r["zero"][p] for r in recs)
        print(f" phase {name}, offset on code {sorted({r['codes'][p] for r in recs})}: {z} exact zeros / {n} = {100 * z / n:.1f} %")
    pairs = [(ca - r["codes"][0], cb - r["codes"][1]) for r in recs for ca, cb in r["pairs"]]
    amps = 3.3 / 4096 / (0.008 * 2.5)  # per code, nominal gain
    wrong, worst = {True: 0, False: 0}, {True: 0.0, False: 0.0}
    for da, db in pairs:
        a, c = da * amps, db * amps + 1.0
        right = (a, (a + 2 * (-a - c)) / 3 ** 0.5)
        for old in (True, False):
            e = max(abs(x - y) for x, y in zip(ab_currents(a, c, old), right))
            wrong[old] += e > 1e-6
            worst[old] = max(worst[old], e)
    for old, name in ((True, "before"), (False, "after")):
        print(f" as if on A and C, 1 A added on C (computed on the PC, {len(pairs)} pairs of codes read): {name} "
              f"{wrong[old]} wrong results = {100 * wrong[old] / len(pairs):.1f} %, largest error {worst[old]:.2f} A")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--elf")
    a.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    a.add_argument("--timing", action="store_true", help="only print the cycles measured at start-up")
    a.add_argument("--cals", type=int, default=5)
    a.add_argument("--count", type=int, default=32000, help="new conversions per calibration (16000 per second)")
    a.add_argument("--pwm", action="store_true", help="outputs on at 0 V: needs the owner's go, motor disconnected")
    a.add_argument("--on-code", action="store_true", help="offsets moved onto an ADC code, outputs disabled only")
    a.add_argument("--json")
    a.add_argument("--report", metavar="JSON")
    a = a.parse_args()
    if a.report:
        d = json.load(open(a.report))
        show_on_code(d["records"]) if d.get("on_code") else report(d)
        return
    if a.on_code and a.pwm:
        sys.exit("--on-code only with the outputs disabled")
    from board_mem import elf_symbols
    from pyocd.core.helpers import ConnectHelper
    syms = elf_symbols(a.elf, ["zc", "cs"])
    addr, size = syms["zc"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    out = {"pwm": a.pwm, "on_code": a.on_code, "records": []}
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        t = s.target
        read = lambda: parse(bytes(t.read_memory_block8(addr, size)))
        for _ in range(60):
            r = read()
            if r["magic"] == MAGIC and r["state"] == 1:
                break
            time.sleep(0.5)
        else:
            sys.exit(f"not ready: magic {r['magic']:#x} state {r['state']} (wrong ELF, or a run in progress)")
        if r["error"]:
            print("last error:", ERRORS[r["error"]])
        print(f"Vbus {r['vbus']:.1f} V (gain not calibrated on every board)")
        show_timing(r)
        out["timing"] = {k: r[k] for k in ("cpu_hz", "cyc_mean", "cyc_min", "foc_mean", "phase_mean", "same_cases",
                                           "diff", "wrong")}
        if a.timing:
            return
        hb = r["heartbeat"]
        try:
            for i in range(a.cals):
                runs = r["runs"]
                t.write32(addr + OFF["count_n"], a.count)
                if a.pwm:
                    t.write32(addr + OFF["key"], PWM_KEY)
                t.write32(addr + OFF["cmd"], 2 if a.pwm else 1)
                end = time.time() + 5 + a.count / 8000
                forced = None
                while t.read32(addr + 32) == runs:  # zc.runs
                    hb += 1
                    t.write32(addr + OFF["heartbeat"], hb)
                    if time.time() > end:
                        sys.exit("no answer from the board")
                    if a.on_code and not forced and t.read32(addr + 4) == 3:  # zc.state COUNT: calibration done
                        forced = force_on_code(t, syms["cs"], read(), read_pairs(t, 200))
                        pairs = read_pairs(t, 1000)
                    time.sleep(0.02 if a.on_code and not forced else 0.1)
                r = read()
                if r["error"]:
                    sys.exit(f"stopped by the board: {ERRORS[r['error']]}")
                out["records"].append({k: r[k] for k in ("n", "overrun", "zero", "can_zero", "offset", "conv",
                                                         "code_min", "code_max", "vbus", "bin0", "hist")})
                if a.on_code:
                    if not forced or bytes(t.read_memory_block8(forced[0], 8)) != forced[2]:
                        sys.exit("the offsets were not on the ADC code during the count")
                    out["records"][-1].update(codes=forced[1], pairs=pairs)
                if i < 3 or i % 10 == 0:
                    print(f"{i + 1}/{a.cals}: zeros A {r['zero'][0]} B {r['zero'][1]} / {r['n']}, "
                          f"offsets {r['offset'][0] / r['conv']:.3f} {r['offset'][1] / r['conv']:.3f} codes, "
                          f"Vbus {r['vbus']:.1f} V", flush=True)
        finally:
            if a.json and out["records"]:
                with open(a.json, "w") as fh:
                    json.dump(out, fh)
    show_on_code(out["records"]) if a.on_code else report(out)


if __name__ == "__main__":
    main()
