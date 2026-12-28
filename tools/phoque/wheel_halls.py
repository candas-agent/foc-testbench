#!/usr/bin/env python3
"""
Phoque2 + hoverboard wheel 6427 and its halls (env phoque2_wheel). THE MOTOR TURNS: only after the owner's typed go.

Question (Candas1/simplefoc-work#77, #99): on the F103 board the estimated speed has a ripple at 2x the electrical
frequency (0.038 rad/s at +-2 rad/s) that the model does not give in full (0.024-0.032). Same wheel, same halls, same
velocity loop, another board: ripple still there -> motor or halls; gone -> F103 board.

One named sequence, each step only if the previous one succeeded, ME0 on any stop:
  status    bus voltage, phase currents at rest, hall state (nothing moves)
  wiring    the field turns 4 electrical turns each way, current limited to --amps (cut running): hall edges against the
            commanded angle -> hall zero and direction for the wiring as it is, set in the firmware (EZ), lost at the reset
  deadtime  DC1.5: library dead-time calibration (BLOCKING ~6 s: the cut does not run; 1.5 A)
  runs      +-2, +-5, +-2 rad/s, 24 s each: speed and currents averaged per electrical angle by the board (EH), hall edge
            times (EG), and the phase currents at rest just before and after (does the current zero move?)
Results: printed, <out>.json, raw dumps in <out>_<run>.csv / _edges.csv. The F103 values are those of docs/test-log.md
(2026-12-17), computed in the same way: mean per electrical angle, amplitude of its 2nd harmonic.

  rehearsal   python tools/phoque/wheel_halls.py out --sim ["hea=0 heb=0 ..."]   real firmware on the PC (build.sh phoque2-wheel)
  board       python tools/phoque/wheel_halls.py out --go                        after the go; supply on 12 V, flash done
  again       python tools/phoque/wheel_halls.py out --read                      analysis of a finished run
"""
import argparse
import json
import math
import os
import re
import subprocess
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
SIMFW = os.path.join(HERE, "..", "..", "test_native", "benchfw", "simfw_phoque2-wheel")
STORED = (2.09, -1)       # zero [rad], direction: F103 board, wires colour for colour
RUNS = (("p2", 2), ("m2", -2), ("p5", 5), ("m5", -5), ("p2b", 2), ("m2b", -2))
SETTLE, WINDOW = 3.0, 20.0   # [s]; run timeout of the firmware 30 s
CUTS = r"MOTOR DISABLED[^\n]*|[^\n]*refused[^\n]*|EH stopped[^\n]*|EZ refused[^\n]*|Calibration failed[^\n]*|No aligned sensor[^\n]*"
# F103 board 6427 at +-2 rad/s, 2026-12-16/17 (5 runs), and the simulated F103 board
F103 = dict(v2=(0.0373, 0.0388), v2_model=(0.024, 0.032), edge2=(1.63, 1.68))


SIM_SPEED = 1.0   # rehearsal: model seconds per real second (--sim-speed)


def now():
    return time.perf_counter() * SIM_SPEED


def nap(seconds):
    time.sleep(seconds / SIM_SPEED)


class Stop(RuntimeError):
    pass


class Bench:
    def __init__(self, a):
        from common_tests_usb import SimPort, open_port
        self.proc = None
        self.log = open(a.out + "_console.txt", "w", encoding="utf-8")
        if a.sim is None:
            self.port = open_port(a.port)
            return
        self.proc = subprocess.Popen([SIMFW, f"serve={a.sim_port}", f"vbus={a.vbus}", f"speed={SIM_SPEED:g}", "stamp=0", "tx_us=4", *a.sim.split()],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            try:
                self.port = SimPort(f"127.0.0.1:{a.sim_port}")
                return
            except OSError:
                nap(0.1)
        raise Stop("the simulated firmware does not answer (build.sh ... phoque2-wheel)")

    def close(self):
        if self.proc:
            self.proc.kill()

    def cmd(self, *cs):
        for c in cs:
            self.port.write((c + "\n").encode())
            if c == "ME0":
                self.off_at = now()
            nap(0.06)

    def drain(self):
        """what the board said since the last read: logged, and a cut message in it stops the sequence"""
        text = ""
        while True:
            new = self.port.read(4096).decode(errors="replace")
            self.log.write(new)
            text += new
            if not new:
                break
        bad = re.search(CUTS, text)
        if bad:
            raise Stop(bad[0].strip())

    def read(self, until, timeout):
        text, end = "", now() + timeout
        while now() < end:
            new = self.port.read(4096).decode(errors="replace")
            self.log.write(new)
            text += new
            bad = re.search(CUTS, text)
            if bad:
                raise Stop(bad[0].strip())
            m = re.search(until, text)
            if m:
                return m
        raise Stop(f"no answer to {until!r} in {timeout:g} s: {text.strip()[-150:]!r}")

    def ask(self, c, until, timeout=3.0):
        self.drain()
        self.cmd(c)
        return self.read(until, timeout)

    def enable(self):
        """at least 1 s after the last ME0: within 0.5 s of it the current PIs integrate the whole pause and the 4 A cut
        trips (PIDController::reset() keeps its time stamp, seen in the rehearsal)"""
        nap(max(0.0, self.off_at + 1.0 - now()))
        self.cmd("ME1")

    def current(self, ms=300):
        """mean phase currents [A x3], peak [A], motor enabled"""
        m = self.ask(f"EI{ms}", r"I (\S+) (\S+) (\S+) (\S+) \d+ ([01])\s", ms / 1000 + 1.5)
        return [float(m[k]) for k in (1, 2, 3)], float(m[4]), m[5] == "1"

    def watch(self, seconds, imax):
        """motor on for `seconds`: heartbeat, current, motor still enabled"""
        end, peak = now() + seconds, 0.0
        while end - now() > 0.05:
            _, p, on = self.current(200)
            if not on:
                raise Stop("motor disabled by the board")
            if p > imax:
                raise Stop(f"phase current {p:.2f} A")
            peak = max(peak, p)
        return peak

    def table(self, c, name, columns):
        """a dump of the board; asked again if a line was cut on USB (seen on 23/12)"""
        for k in range(4):
            m = self.ask(c, rf"{name}_BEGIN\s+[^\n]*\n([\s\S]*?){name}_END", 6)
            try:
                d = np.array([x.split(",") for x in m[1].split()], float)
                if d.ndim == 2 and d.shape[1] == columns:
                    return d
            except ValueError:
                pass
        raise Stop(f"{name}: dump not readable")


def steady_edges(d):
    """edge log -> t [s], count of the steady part (the start and the coast after the stop dropped)"""
    t = (d[:, 0] - d[0, 0]) % 2 ** 32 * 1e-6
    c = d[:, 1].astype(int)
    dt = np.diff(t)
    mean6 = np.convolve(dt, np.ones(6) / 6, "same")
    ref = np.median(dt)
    ok = np.r_[np.abs(mean6 / ref - 1) < 0.15, True]
    ok[-9:] = False                      # the last ones may be after the stop
    first = np.nonzero(ok)[0][0]
    return t[first:][ok[first:]], c[first:][ok[first:]]


def edge_spacing(t, c):
    """angle between consecutive edges per sector [deg el.] (time over the mean of 6 around it); harmonics over the 6 sectors"""
    dt, step = np.diff(t), np.diff(c)
    good = np.abs(step) == 1
    mean6 = np.convolve(dt, np.ones(6) / 6, "same")
    k = np.arange(len(dt))
    # both edges of a window in one direction, no gap
    good &= (k >= 3) & (k < len(dt) - 3) & (np.convolve(good, np.ones(7), "same") == 7)
    sp = 60 * dt / mean6
    sector = c[:-1] % 6
    m = np.array([sp[good & (sector == s)].mean() if (good & (sector == s)).any() else np.nan for s in range(6)])
    f = np.fft.fft(m - 60) / 6 * 2
    return m, abs(f[1]), abs(f[2]), int((np.abs(step) != 1).sum() + (step * np.sign(np.median(step)) < 0).sum())


def harmonics(x):
    f = np.fft.rfft(x) / len(x) * 2
    return {h: (float(abs(f[h])), float(np.degrees(np.angle(f[h])))) for h in (1, 2, 3, 6)}


def hall_zero(logs):
    """hall edges of the open loop turns (count, commanded electrical angle) -> zero [deg], direction, spread [deg]"""
    ang = {}
    ups = 0
    for d in logs:
        c, th = d[:, 1].astype(int), d[:, 2] * 1e-4
        for k in range(1, len(c)):
            s = c[k] - c[k - 1]
            if abs(s) != 1:
                continue
            w = np.angle(np.exp(1j * (th[k] - th[k - 1])))
            ups += np.sign(s * w)
            edge = max(c[k], c[k - 1]) % 6                       # the edge between counts edge - 1 and edge
            # q current at the commanded angle: the rotor d axis follows the field, 90 deg ahead; one mean per way
            ang.setdefault(edge, {}).setdefault(int(np.sign(w)), []).append(np.exp(1j * (th[k] + np.pi / 2)))
    if len(ang) != 6 or any(set(v) != {1, -1} for v in ang.values()):
        raise Stop("wiring: not all 6 hall edges seen both ways (hall wire missing, or the wheel does not follow)")
    direction = 1 if ups > 0 else -1
    e = {s: np.angle(sum(np.exp(1j * np.angle(np.sum(x))) for x in v.values())) for s, v in ang.items()}
    z = []
    for s in range(6):   # sensor angle of sector s: 60 s; its true centre: between its two edges
        centre = np.angle(np.exp(1j * e[s]) + np.exp(1j * e[(s + 1) % 6]))
        z.append(np.exp(1j * (direction * math.radians(60 * s) - centre)))
    zero = np.degrees(np.angle(np.sum(z))) % 360
    spread = float(np.max(np.abs(np.degrees(np.angle(np.array(z) / np.exp(1j * math.radians(zero)))))))
    return zero, direction, spread


def step_wiring(b, a, say):
    say("Repérage du câblage. La roue tourne doucement dans les deux sens.")
    turn = 2 * math.pi / 15
    speed, sweep = 0.12, 4 * turn        # [rad/s], [rad]: 14 s each way
    b.cmd("ME0", "MC4", "MT2", "D0", "MLC0", "MLV50", "XH1")
    x = float(b.ask("MMG6", r"angle: (-?[\d.]+)")[1])
    # the open-loop angle must stay positive: _sin() of a negative angle is wrong on the MCU (2026-12-23)
    start = x + math.ceil((turn * 6 - x) / turn) * turn
    b.cmd(f"M{start:.4f}")
    b.enable()                           # moved there at 0 A
    b.watch(1.0, a.imax)
    b.cmd(f"MLV{speed}", f"MLC{a.amps}")
    b.watch(1.5, a.imax)                 # the rotor snaps to the field
    b.cmd(f"M{start + sweep:.4f}")
    b.watch(sweep / speed + 0.5, a.imax)
    b.cmd("ME0")
    logs = [b.table("EG", "EG", 3)[-22:]]
    n = logs[0][-1, 0]
    b.enable()
    b.watch(1.0, a.imax)
    b.cmd(f"M{start:.4f}")
    b.watch(sweep / speed + 0.5, a.imax)
    b.cmd("ME0")
    d = b.table("EG", "EG", 3)
    logs.append(d[d[:, 0] > n])
    np.savetxt(a.out + "_wiring.csv", np.vstack(logs), delimiter=",", fmt="%d", header="t_us,count,angle_1e-4rad", comments="")
    zero, direction, spread = hall_zero(logs)
    snap = round(zero / 60) * 60 % 360
    off = (zero - snap + 180) % 360 - 180
    print(f"  hall zero {zero:.1f} deg, direction {direction:+d}, spread of the edges {spread:.1f} deg; grid {snap} deg ({off:+.1f})")
    if abs(off) > 12 or spread > 15:
        raise Stop("wiring: the hall edges are not on the 60 deg grid of the motor phases")
    same = snap == 120 and direction == STORED[1]
    z = STORED[0] if same else math.radians(snap)
    print("  same wiring as on the F103 board" if same else "  other wiring than on the F103 board: harmonics comparable in size, not in phase")
    b.cmd("M0", "MC1", "MLV10")
    b.ask(f"EZ{z:.4f},{direction}", r"hall zero \S+ direction -?1\s")
    return dict(zero_deg=zero, direction=direction, spread_deg=spread, same_as_f103=same)


def step_run(b, a, name, speed, comp, say):
    say(f"Rotation à {abs(speed)} radians par seconde, sens {'positif' if speed > 0 else 'négatif'}.")
    before = b.current(1000)[0]
    # the settings of the F103 runs (trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1), dead time of this board
    b.cmd("ME0", "VO", "XF0", f"MLC{a.amps}", "XH1", "MT2", "MC1", "M0", "DM0", "DO0", f"D{comp:.4f}", "MVP0.2", "MVI0.3", "MVF0.01", f"M{speed}")
    try:
        b.enable()
        peak = b.watch(SETTLE, a.imax)
        b.cmd(f"EH{WINDOW:g}")
        peak = max(peak, b.watch(WINDOW + 0.3, a.imax))
    finally:
        b.cmd("ME0")
    edges = b.table("EG", "EG", 3)
    bins = b.table("EHD", "EH", 7)
    nap(1.5)                      # the wheel stops
    after = b.current(1000)[0]
    np.savetxt(f"{a.out}_{name}.csv", bins, delimiter=",", fmt="%.6g", header="bin,n,velocity,iq,id,uq,ud", comments="")
    np.savetxt(f"{a.out}_{name}_edges.csv", edges, delimiter=",", fmt="%d", header="t_us,count,ref", comments="")
    check_run(name, speed, np.rec.fromarrays(bins.T, names="bin,n,velocity,iq,id,uq,ud"), edges)
    return dict(speed=speed, peak=peak, rest_before=before, rest_after=after)


def check_run(name, speed, bins, edges):
    """the wheel turned at the asked speed, with all its hall edges in order -> mean speed, edge spacing"""
    if (bins["n"] < 100).any():
        raise Stop(f"{name}: electrical angles without samples, the wheel did not turn")
    w = float(np.average(bins["velocity"], weights=bins["n"]))
    if abs(w / speed - 1) > 0.1:
        raise Stop(f"{name}: mean speed {w:+.2f} rad/s for {speed:+g}")
    t, c = steady_edges(edges)
    if len(t) < 60:
        raise Stop(f"{name}: hall edges too irregular")
    spacing = edge_spacing(t, c)
    if spacing[3] > 3:
        raise Stop(f"{name}: {spacing[3]} hall edges missing or out of order")
    return w, spacing


def analyse(out, info):
    res = {}
    for name, r in info["runs"].items():
        bins = np.genfromtxt(f"{out}_{name}.csv", delimiter=",", names=True)
        edges = np.genfromtxt(f"{out}_{name}_edges.csv", delimiter=",", skip_header=1)
        w, (sp, e1, e2, bad) = check_run(name, r["speed"], bins, edges)
        res[name] = dict(r, mean=w, v=harmonics(bins["velocity"]), iq=harmonics(bins["iq"]), id=harmonics(bins["id"]),
                         iq0=float(bins["iq"].mean()), spacing=[float(x) for x in sp], edge1=float(e1), edge2=float(e2), bad_edges=bad)
    print(f"\n{'run':5s} {'mean':>6s} | {'speed 1x':>8s} {'speed 2x [rad/s]':>18s} | {'iq 2x':>6s} {'id 6x [A]':>9s} | {'edges 1x':>8s} {'2x [deg]':>8s} | rest before / after V, W [mA]")
    for n, r in res.items():
        mA = lambda x: " ".join(f"{1000 * i:+4.0f}" for i in x[1:])
        print(f"{n:5s} {r['mean']:+6.2f} | {r['v'][1][0]:8.4f} {r['v'][2][0]:9.4f} @{r['v'][2][1]:+5.0f} | {r['iq'][2][0]:7.4f} {r['id'][6][0]:8.4f} "
              f"| {r['edge1']:8.2f} {r['edge2']:8.2f} | {mA(r['rest_before'])} / {mA(r['rest_after'])}"
              + (f"  {r['bad_edges']} bad edges" if r["bad_edges"] else ""))
    two = [r["v"][2][0] for r in res.values() if abs(r["speed"]) == 2]
    lo, hi = F103["v2_model"]
    b0, b1 = F103["v2"]
    v2 = float(np.mean(two))
    if len(two) > 1:
        print(f"speed 2x at +-2 rad/s: {min(two):.4f} to {max(two):.4f}, mean {v2:.4f} | F103 board {b0:.4f} to {b1:.4f}, F103 model {lo:.3f} to {hi:.3f}")
        e2 = [r["edge2"] for r in res.values() if abs(r["speed"]) == 2]
        print(f"hall edges 2x at +-2 rad/s: {min(e2):.2f} to {max(e2):.2f} deg | F103 board {F103['edge2'][0]} to {F103['edge2'][1]} deg")
    verdict = ("as on the F103 board: the motor or its halls" if v2 >= 0.035 else
               "smaller than on the F103 board: that board adds something" if v2 <= hi else "between the two: not decided")
    print("verdict:", verdict)
    moved = max(abs(x - y) for r in res.values() for x, y in zip(r["rest_before"][1:], r["rest_after"][1:]))
    print(f"current zero, largest change over a run: {1000 * moved:.0f} mA")
    return dict(runs=res, v2=v2, verdict=verdict)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out", help="output files: <out>.json, <out>_*.csv")
    p.add_argument("--go", action="store_true", help="the owner typed the go for this sequence, next to the bench")
    p.add_argument("--port", default="auto")
    p.add_argument("--vbus", type=float, default=12.0, help="supply voltage [V], 11 to 13")
    p.add_argument("--amps", type=float, default=1.1, help="current limit of the turns and runs [A] (F103 runs: 1.1)")
    p.add_argument("--imax", type=float, default=2.5, help="stop above this phase current [A]")
    p.add_argument("--no-voice", action="store_true")
    p.add_argument("--sim", nargs="?", const="", default=None, metavar="KEY=VALUE ...", help="firmware on the PC, with these model values")
    p.add_argument("--sim-port", type=int, default=5581)
    p.add_argument("--sim-speed", type=float, default=1.0, help="rehearsal faster than real time (2: about 100 s)")
    p.add_argument("--read", action="store_true", help="analysis only, from the files of a finished run")
    a = p.parse_args()
    if a.read:
        with open(a.out + ".json", encoding="utf-8") as f:
            analyse(a.out, json.load(f))
        return 0
    if not 11 <= a.vbus <= 13 or not 0 < a.amps <= 1.5 or a.imax > 3:
        p.error("limits: --vbus 11 to 13, --amps at most 1.5, --imax at most 3")
    print(f"go : « Phoque2 + roue, {a.vbus:g} V, roue libre : repérage du câblage à {a.amps:g} A, temps mort (bloquant, 1,5 A), "
          f"puis ±2, ±5, ±2 rad/s pendant 24 s chacun, limite {a.amps:g} A, arrêt {a.imax:g} A, coupure 4 A »")
    if a.sim is not None:
        global SIM_SPEED
        SIM_SPEED = a.sim_speed
    if a.sim is None and not a.go:
        print("nothing sent to the board (--go after the typed go, --sim for a rehearsal)")
        return 0
    if a.sim is not None:
        say = lambda text: None
    else:
        from speech import Speaker
        say = Speaker(enabled=not a.no_voice)
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    b = None
    try:
        b = Bench(a)
        info = dict(runs={}, vbus=a.vbus, amps=a.amps, sim=a.sim)
        print("status", flush=True)
        b.cmd("ME0", "ME0")
        rest, _, on = b.current(500)
        if on:
            raise Stop("the motor is enabled")
        b.ask("E", r"DRV8323[^\n]*fault 0", 3)
        m = b.ask("EC0.1", r"EC duty \S+ phase (\S+) V vbus (\S+)\s")
        b.cmd("EC")
        if abs(float(m[2]) / a.vbus - 1) > 0.06:
            raise Stop(f"bus {float(m[2]):.2f} V for {a.vbus:g} V")
        hall = int(b.ask("S", r"hall state: (\d+)")[1])
        if hall in (0, 7):
            raise Stop(f"hall state {hall}: hall supply, ground or pull-ups")
        b.ask("EZ", r"hall zero \S+ direction")          # only the firmware phoque2_wheel answers this
        b.ask("EM2.5,0.5", r"EM foc 2\.500 align 0\.500")  # its boot values: the voltages of the go line
        print(f"  bus OK, hall state {hall}, rest currents {rest[1] * 1000:+.0f} / {rest[2] * 1000:+.0f} mA")
        if max(abs(x) for x in rest) > 0.1:
            raise Stop("current zero more than 0.1 A off")
        print("wiring", flush=True)
        info["wiring"] = step_wiring(b, a, say)
        print("deadtime", flush=True)
        say("Mesure du temps mort. La roue bouge un peu.")
        nap(1.0)                  # as Bench.enable
        m = b.ask("DC1.5", r"Measured compensation[^\d-]*(-?[\d.]+)", 20)
        comp = info["comp"] = float(m[1])
        nap(1.0)
        print(f"  compensation {comp:.3f} V")
        if not 0.1 < comp < 0.45:
            raise Stop("dead-time compensation out of 0.1 to 0.45 V")
        for name, speed in RUNS:
            print(f"run {name}", flush=True)
            info["runs"][name] = step_run(b, a, name, speed, comp, say)
            with open(a.out + ".json", "w", encoding="utf-8") as f:   # after each run: --read works after a stop
                json.dump(info, f, indent=1)
        analyse(a.out, info)
        say("Séquence terminée, moteur coupé.")
        return 0
    except Stop as e:
        print("STOPPED:", e)
        say("Séquence arrêtée, moteur coupé.")
        return 1
    finally:
        if b and hasattr(b, "port"):
            b.cmd("ME0", "ME0", "M0", "D0", "XH0")
            b.close()


if __name__ == "__main__":
    sys.exit(main())
