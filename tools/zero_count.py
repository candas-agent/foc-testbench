#!/usr/bin/env python3
"""
Gen 1 mainboard (GD32F103 / STM32F103), env zerocount_f103 (src/zerocount): cost of CurrentSense::getABCurrents() before / after the
CurrentPhases type, and number of current reads that are EXACTLY 0 (one offset calibration of 2 s, then --count new
conversions, repeated --cals times). Does not flash.

  python tools/zero_count.py --elf <elf> --timing                     cycles only
  python tools/zero_count.py --elf <elf> --cals 5 --json off.json     outputs disabled (no go needed)
  python tools/zero_count.py --elf <elf> --cals 150 --pwm --json pwm.json   PWM 50 % on the three phases = 0 V:
        ONLY after the owner's go, motor disconnected. The outputs go off if this tool stops (heartbeat 1 s).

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
        print(f"  sensors {name:6s} before {m[0]:4d} ({n[0]})  after {m[1]:4d} ({n[1]})  after, Auto {m[2]:4d} ({n[2]})"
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


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--elf")
    a.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    a.add_argument("--timing", action="store_true", help="only print the cycles measured at start-up")
    a.add_argument("--cals", type=int, default=5)
    a.add_argument("--count", type=int, default=32000, help="new conversions per calibration (16000 per second)")
    a.add_argument("--pwm", action="store_true", help="outputs on at 0 V: needs the owner's go, motor disconnected")
    a.add_argument("--json")
    a.add_argument("--report", metavar="JSON")
    a = a.parse_args()
    if a.report:
        report(json.load(open(a.report)))
        return
    from board_mem import elf_symbols
    from pyocd.core.helpers import ConnectHelper
    addr, size = elf_symbols(a.elf, ["zc"])["zc"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    out = {"pwm": a.pwm, "records": []}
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
                while t.read32(addr + 32) == runs:  # zc.runs
                    hb += 1
                    t.write32(addr + OFF["heartbeat"], hb)
                    if time.time() > end:
                        sys.exit("no answer from the board")
                    time.sleep(0.1)
                r = read()
                if r["error"]:
                    sys.exit(f"stopped by the board: {ERRORS[r['error']]}")
                out["records"].append({k: r[k] for k in ("n", "overrun", "zero", "can_zero", "offset", "conv",
                                                         "code_min", "code_max", "vbus", "bin0", "hist")})
                if i < 3 or i % 10 == 0:
                    print(f"{i + 1}/{a.cals}: zeros A {r['zero'][0]} B {r['zero'][1]} / {r['n']}, "
                          f"offsets {r['offset'][0] / r['conv']:.3f} {r['offset'][1] / r['conv']:.3f} codes, "
                          f"Vbus {r['vbus']:.1f} V", flush=True)
        finally:
            if a.json and out["records"]:
                with open(a.json, "w") as fh:
                    json.dump(out, fh)
    report(out)


if __name__ == "__main__":
    main()
