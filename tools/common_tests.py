#!/usr/bin/env python3
"""
Same tests on the bench and on the virtual bench, same criteria (Candas1/simplefoc-work#135). The tests are in
common_tests.yaml: speed step, current limit, stop. On the board THE MOTOR MOVES: only after the owner's go (CLAUDE.md).

  virtual bench: test_native/benchfw/simfw_f103 serve=5555 &
                 BENCH_SIM=127.0.0.1:5555 python tools/common_tests.py --out sim.json
  board:         python tools/common_tests.py --elf <flashed elf> --go --out board.json
  both:          python tools/common_tests.py --compare sim.json board.json
  Phoque2:       add --file tools/common_tests_phoque2.yaml --vbus <supply voltage> (USB, encoder, no --elf:
                 common_tests_usb.py); virtual bench: simfw_phoque2_fast vbus=<supply voltage> tx_us=4 serve=5555

common_tests.yaml needs hall sensors read by the bench firmware (F103, GD32F130; not the ESC1 as wired today). The sequence stops at the
first test that fails. Every measure uses only what the board can read, so both sides are judged alike.
Safety: heartbeat, run timeout and the cuts of the firmware stay on, the current limit of each test is at most 1.4 A (Phoque2: 2 A),
the script stops a run above it or above vmax, ME0 at the end and on any error, settings restored.
Exit code: 0 all passed (or alike), 1 a criterion failed, 2 a run was stopped or could not start.
"""
import argparse
import json
import math
import os
import sys
import time

import numpy as np
import yaml

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory  # noqa: E402
from charac_run import Bench  # noqa: E402
from speech import Speaker  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SIM = bool(os.environ.get("BENCH_SIM"))
MAX_LIMIT = 1.4   # [A]


def smooth(t, x, width=0.02):
    """mean over the last `width` seconds at each sample"""
    c = np.r_[0, np.cumsum(x)]
    k = np.searchsorted(t, t - width, side="right")
    n = np.arange(1, len(t) + 1)
    return (c[n] - c[k]) / (n - k)


def measure(rows, target, before, sector, sign):
    """rows: dbg reads of one phase, t from its start. target None: motor off"""
    t = np.array([r["t"] for r in rows])
    count = np.array([r["hall_count"] for r in rows], float) * sign
    half = t > t[-1] / 2
    moved = np.nonzero(np.diff(count))[0]
    m = dict(edges_end=int(np.abs(np.diff(count[half])).sum()),
             speed=float((count[half][-1] - count[half][0]) * sector / (t[half][-1] - t[half][0])))
    if target is None:
        m["coast"] = float(t[moved[-1] + 1]) if len(moved) else 0.0
        m["off_diff"] = float(abs(np.mean([r["ia"] - r["ib"] for r in rows if r["t"] > t[-1] / 2])))
        return m
    v = np.array([r["velocity"] for r in rows])
    vs = smooth(t, v)
    step = target - before
    away = np.nonzero(np.abs(vs - target) > 0.15 * abs(step))[0]
    amp = np.hypot(smooth(t, np.array([r["id"] for r in rows])), smooth(t, np.array([r["iq"] for r in rows])))
    m.update(speed_sd=float(v[half].std()), overshoot=float(max(0, ((vs - target) * np.sign(step)).max())),
             settle=float(t[away[-1]]) if len(away) else 0.0, i_peak=float(amp.max()),
             iq=float(np.mean([r["iq"] for r in rows if r["t"] > t[-1] / 2])))
    return m


def read_off(b, s):
    """the motor is off: Bench.sample would take it for a cut"""
    rows, end = [], time.perf_counter() + s
    while time.perf_counter() < end:
        d = b.mem.read_dbg(consistent=True)
        d["t"] = time.perf_counter()
        if d["enabled"] or d["fault"]:
            raise RuntimeError(f"motor off expected (fault {d['fault']}, enabled {d['enabled']})")
        rows.append(d)
        b.ping()
    return rows


def play(b, test, setup, vmax, sector, sign, traces):
    if test["limit"] > MAX_LIMIT: raise RuntimeError(f"current limit {test['limit']} A above {MAX_LIMIT} A")
    if not b.standstill(): raise RuntimeError("the wheel does not stop")
    b.imax = test["limit"]
    for c in setup + [f"MLC{test['limit']}"]:
        b.cmd(c, 0.1)
    res, before = {}, 0.0
    b.cmd("ME1", 0.1)
    try:
        for ph in test["phases"]:
            t0 = time.perf_counter()
            if ph.get("motor_off"):
                b.cmd("ME0", 0.05)
                rows = read_off(b, ph["s"])
            else:
                for c in ph["send"]: b.cmd(c, 0)
                rows = b.sample(ph["s"], vmax=vmax)
            for r in rows: r["t"] -= t0
            target = None if ph.get("motor_off") else float(ph["target"])
            res[ph["name"]] = measure(rows, target, before, sector, sign)
            traces[ph["name"]] = {k: [r[k] for r in rows] for k in ("t", "velocity", "iq", "id", "ia", "ib", "hall_count")}
            before = target or 0.0
    finally:
        b.stop()
    return res


def judge(test, res):
    out = []
    for phase, what, lo, hi in test["criteria"]:
        x = res[phase][what]
        out.append(dict(phase=phase, measure=what, value=x, low=lo, high=hi, ok=bool(lo <= x <= hi)))  # NaN: not ok
    return out


def compare(a, spec, path_a, path_b):
    ra, rb = (json.load(open(p)) for p in (path_a, path_b))
    print(f"A: {path_a} ({ra['where']}), B: {path_b} ({rb['where']})")
    bad = 0
    for name, test in spec["tests"].items():
        if name not in ra["tests"] or name not in rb["tests"]:
            print(f"{name}: not in both files"); bad += 1; continue
        for phase, what, tol in test["compare"]:
            x, y = (r["tests"][name]["measures"][phase][what] for r in (ra, rb))
            ok = abs(x - y) <= tol
            bad += not ok
            print(f"{'alike    ' if ok else 'DIFFERENT'} {name}/{phase} {what}: A {x:.3g}, B {y:.3g}, allowed {tol:g}")
    return 1 if bad else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--compare", nargs=2, metavar=("A", "B"), help="compare two result files, no run")
    p.add_argument("--tests", nargs="+", help="names (default: all, in the order of the file)")
    p.add_argument("--file", default=os.path.join(HERE, "common_tests.yaml"))
    p.add_argument("--elf", default="", help="ELF of the flashed firmware (board)")
    p.add_argument("--port", default="rtt")
    p.add_argument("--pp", type=int, default=15, help="pole pairs")
    p.add_argument("--hall-sign", type=int, choices=(-1, 1), default=-1,
                   help="direction of the hall counter for a positive speed (SENSOR_DIRECTION CCW: -1)")
    p.add_argument("--vbus", type=float, help="link usb: supply voltage [V], checked against the board")
    p.add_argument("--go", action="store_true", help="board only: the owner is at the bench and gave the go")
    p.add_argument("--out", default="common_tests.json")
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    with open(a.file, encoding="utf-8") as f:
        spec = yaml.safe_load(f)
    if a.compare: return compare(a, spec, *a.compare)
    names = a.tests or list(spec["tests"])
    unknown = set(names) - set(spec["tests"])
    if unknown: p.error(f"unknown tests: {sorted(unknown)}")
    usb = spec.get("link") == "usb"
    if usb and not a.vbus: p.error("--vbus: the supply voltage")
    if not SIM and not (a.go and (a.elf or usb)):
        p.error("on the board: --elf (not with link usb), and --go once the owner gave the go (BENCH_SIM not set: this is NOT the simulator)")
    speak = Speaker(enabled=not a.no_voice and not SIM)
    ok_text, stop_text, end_text = "réussi", "problème, le banc s'arrête", "séance terminée, moteur coupé"
    speak.prepare([*(spec["tests"][n]["say"] for n in names), ok_text, stop_text, end_text])
    report, traces, code = dict(where="virtual bench" if SIM else "board", tests={}), {}, 0

    def sequence(play_one, stop):
        """plays the tests in order, stops at the first failure -> exit code"""
        try:
            for n in names:
                test = spec["tests"][n]
                speak(test["say"])
                res = play_one(test, traces.setdefault(n, {}))
                checks = judge(test, res)
                passed = all(c["ok"] for c in checks)
                report["tests"][n] = dict(passed=passed, measures=res, checks=checks)
                print(f"{'PASS' if passed else 'FAIL'} {n}")
                for c in checks:
                    print(f"  {'ok  ' if c['ok'] else 'FAIL'} {c['phase']} {c['measure']}: {c['value']:.3g} ({c['low']:g} to {c['high']:g})", flush=True)
                if not passed:
                    speak(stop_text); print("stopped at the first failure"); return 1
                speak(ok_text)
        except (RuntimeError, KeyboardInterrupt) as e:
            report["stopped"] = str(e) or "interrupted"
            stop(); speak(stop_text); print(f"STOPPED: {report['stopped']}"); return 2
        return 0

    if usb:
        from common_tests_usb import UsbBench
        b = UsbBench(spec, a.port, a.vbus)
        report["vbus"] = a.vbus
        print(f"supply {a.vbus:g} V, session voltage {b.voltage:.2f} V, current limit at most {spec['max_limit']} A", flush=True)
        try:
            b.start()
            code = sequence(b.play, b.stop)
        except RuntimeError as e:
            code = 2; report["stopped"] = str(e); print(f"STOPPED: {e}")
        finally:
            b.finish()
    else:
        sector = 2 * math.pi / (6 * a.pp)
        with BoardMemory(a.elf) as mem:
            if mem.read_dbg()["enabled"]: raise SystemExit("the motor is already enabled")
            b = Bench(mem, MAX_LIMIT, a.port)
            old = {c: b.value(c, r":\s*(-?[\d.]+)") for c in ("MVP", "MVI", "MVF", "MLC")}
            b.cmd("XC", 0.1); b.cmd("XH1", 0.1)
            try:
                code = sequence(lambda test, tr: play(b, test, spec["setup"], spec["vmax"], sector, a.hall_sign, tr), b.stop)
            finally:
                b.cmd("ME0", 0.2); b.cmd("M0", 0.1)
                for c, v in old.items():
                    if v == v: b.cmd(f"{c}{v:g}", 0.1)
                b.cmd("XH0", 0.1)
    with open(a.out, "w") as f:
        json.dump(report, f, indent=1)
    np.savez_compressed(os.path.splitext(a.out)[0] + "_traces.npz",
                        **{f"{n}/{ph}/{k}": v for n, phs in traces.items() for ph, d in phs.items() for k, v in d.items()})
    if code == 0: speak(end_text)
    print(f"results: {a.out}")
    return code


if __name__ == "__main__":
    sys.exit(main())
