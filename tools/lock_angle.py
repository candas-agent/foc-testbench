#!/usr/bin/env python3
"""
Lock the rotor at a known electrical angle with a fixed CURRENT vector (open loop angle, current control), so the
wheel can be blocked mechanically and Ld / Lq measured with an LCR meter between two phases (simplefoc-work#125).
THE MOTOR IS ENERGIZED AND THE ROTOR MOVES (a fraction of a turn): only with the owner next to the bench, go typed.

Why current mode: with R ~0.15 Ohm the static vector needs ~0.2 V, the same order as the dead-time loss, so a
voltage vector gives an unknown current and an unknown angle. The current loops (MC4 MT2) impose the vector; its real
angle is read back from the three phase currents (Clarke + atan2), averaged.

Angles (electrical, from firmware phase A, alpha-beta frame): A 0 deg, B 120, C 240. The rotor d axis (magnet)
aligns with the current vector. The line inductance between two phases is minimal (2 Ld) when the d axis is on the
axis of that pair and maximal (2 Lq) 90 deg el. later:
  pair AB axis -30 deg (current from A to B, ic = 0), BC 90 deg, CA 210 deg.
  --pos 1: d on the pair axis (L of that pair min);  --pos 2: d 90 deg el. later (L of that pair max).
The other two pairs then read the same value, between the two: measuring the three pairs also tells which wire pair
is the firmware pair (it is the odd one out).

Sequence: open loop angle target nearest to the present open loop angle (>= 0, see static_vector.py), current ramped
to --current, then a decaying wiggle of the vector (+---dither deg el.) so dry friction and cogging do not hold the
rotor short of the vector, then the mean current angle, then --hold s for the person to block the wheel (spoken
countdown), then ME0. Everything stays under the firmware run timeout (30 s), heartbeat on, software cut at --imax.
After ME0: main supply off, phase wires off the board, LCR on the three pairs.

  BENCH_PROBE=<ESC1 probe> python tools/lock_angle.py --port COM8 --elf <esc1 elf> --pair AB --pos 1
  virtual bench: test_native/benchfw/simfw_esc1 serve=5555, BENCH_SIM=127.0.0.1:5555 ... --port rtt (prints the
  true rotor angle of the model too)
"""
import argparse
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort  # noqa: E402
from speech import Speaker, number  # noqa: E402

POLE_PAIRS = 15
PAIR_AXIS = {"AB": -30.0, "BC": 90.0, "CA": 210.0}  # deg el., direction of the current flowing from the 1st to the 2nd
RUN_TIMEOUT_S = 30.0


def wrap180(x):
    return (x + 180.0) % 360.0 - 180.0


def line_l(ld, lq, d_deg, pair):
    """line-line inductance of a pair for a d axis at d_deg (sinusoidal machine)"""
    return (ld + lq) - (lq - ld) * math.cos(math.radians(2 * (d_deg - PAIR_AXIS[pair])))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", default="rtt", help='command port: serial port of the ESC1 (COM8), or "rtt" (RTT boards, simulator)')
    p.add_argument("--elf", required=True, help="ELF of the flashed firmware")
    p.add_argument("--pair", choices=sorted(PAIR_AXIS), default="AB", help="firmware phase pair the LCR will be on")
    p.add_argument("--pos", type=int, choices=[1, 2], default=1, help="1: d axis on the pair axis (L min), 2: 90 deg el. later (L max)")
    p.add_argument("--d-deg", type=float, help="d axis angle [deg el. from phase A] instead of --pair / --pos")
    p.add_argument("--current", type=float, default=1.5, help="current vector amplitude [A], at most 2 without --owner-ok")
    p.add_argument("--dither", type=float, default=30.0, help="first amplitude of the decaying wiggle [deg el.], 0 = none")
    p.add_argument("--hold", type=float, default=18.0, help="time to block the wheel, vector on [s]")
    p.add_argument("--imax", type=float, default=2.5, help="software cut on any phase current [A]")
    p.add_argument("--pole-pairs", type=int, default=POLE_PAIRS)
    p.add_argument("--ld", type=float, default=0.358, help="Ld [mH] for the expected LCR values (DE-5000 14/12)")
    p.add_argument("--lq", type=float, default=0.430, help="Lq [mH]")
    p.add_argument("--owner-ok", action="store_true", help="the owner allowed a current above 2 A in this session")
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    if a.current > 2.0 and not a.owner_ok:
        sys.exit("--current above 2 A (DC calibration rule): ask first")
    if a.current >= a.imax:
        sys.exit("--current must stay below --imax")
    t_fixed = 1.0 + 0.5 + 6 * 0.35 + 0.6 + 1.5 + 1.0  # ramp, settle, wiggle, settle, measure, margin
    if a.hold + t_fixed > RUN_TIMEOUT_S - 1:
        sys.exit(f"--hold too long: the run would pass the firmware run timeout ({RUN_TIMEOUT_S:.0f} s)")
    speak = Speaker(enabled=not a.no_voice)

    d_deg = a.d_deg if a.d_deg is not None else PAIR_AXIS[a.pair] + (90.0 if a.pos == 2 else 0.0)
    d_deg = wrap180(d_deg)
    pp = a.pole_pairs

    with BoardMemory(a.elf) as mem:
        if a.port.lower() == "rtt":
            ser = RttPort(mem, timeout=0.2)
        else:
            import serial
            ser = serial.Serial(a.port, 115200, timeout=0.2)

        def send(cmd):
            ser.write((cmd + "\n").encode())
            time.sleep(0.05)

        def query(cmd, key):
            ser.reset_input_buffer()
            ser.write((cmd + "\n").encode())
            t0 = time.time()
            while time.time() - t0 < 1.0:
                line = ser.readline().decode(errors="replace").strip()
                if key in line:
                    return line
            return ""

        last_ping = [time.perf_counter()]

        def wait(seconds, collect=False):
            """wait with the safety checks; collect=True: mean ia, ib, ic and the number of reads"""
            s = [0.0, 0.0, 0.0]
            n = 0
            t0 = time.perf_counter()
            while time.perf_counter() - t0 < seconds:
                d = mem.read_dbg()
                i = max(abs(d["ia"]), abs(d["ib"]), abs(d["ic"]))
                if i > a.imax:
                    raise RuntimeError(f"software cut: {i:.2f} A > {a.imax} A")
                if d["fault"]:
                    raise RuntimeError(f"board fault {int(d['fault'])} (1 timeout, 2 overcurrent, 3 heartbeat)")
                if collect:
                    s[0] += d["ia"]; s[1] += d["ib"]; s[2] += d["ic"]; n += 1
                if time.perf_counter() - last_ping[0] > 0.5:
                    send("P")  # heartbeat
                    last_ping[0] = time.perf_counter()
                time.sleep(0.01)
            return [v / max(n, 1) for v in s] + [n]

        def true_angle():
            if not mem.link:
                return None
            th, w = mem.link.request("R").split()
            return float(th)

        try:
            for cmd in ("ME0", "XC", "XH1", "MC4", "MT2", "D0", "MLV1", "MLC0"):  # MT2 after MC4
                send(cmd)
            reply = query("MMG6", "angle")
            try:
                shaft = float(reply.split()[-1])
            except (ValueError, IndexError):
                raise RuntimeError(f"cannot read the open loop angle (MMG6): {reply!r}")
            # open loop: the current is on the q axis of electrical_angle = shaft * pp -> vector at el + 90 deg
            el = math.radians(d_deg - 90.0)
            k = round((shaft * pp - el) / (2 * math.pi))
            k = max(k, math.ceil(-el / (2 * math.pi)))  # target >= 0 (_sin of a negative angle is 0 on ARM)
            target = (el + 2 * math.pi * k) / pp
            if abs(target - shaft) > 1.0:
                raise RuntimeError(f"open loop angle {shaft:.3f} rad too far from a target >= 0 ({target:.3f} rad)")
            print(f"d axis target {d_deg:+.1f} deg el. from phase A: open loop shaft {shaft:.4f} -> {target:.5f} rad, "
                  f"current {a.current} A")
            th0 = true_angle()
            if th0 is not None:
                print(f"  (model) rotor d axis before: {th0:.1f} deg el.")
            send(f"M{target:.5f}")
            speak(f"Calage du rotor, {number(a.current)} ampère", wait=True)
            send("ME1")
            for k5 in range(1, 11):
                send(f"MLC{a.current * k5 / 10:.3f}")
                wait(0.1)
            wait(0.5)
            if a.dither > 0:
                amp = a.dither
                for j in range(6):
                    sgn = 1 if j % 2 == 0 else -1
                    send(f"M{target + math.radians(sgn * amp) / pp:.5f}")
                    wait(0.35)
                    amp *= 0.5
                send(f"M{target:.5f}")
                wait(0.6)
            m = wait(1.5, collect=True)
            ia, ib, ic, n = m
            ialpha = (2 * ia - ib - ic) / 3
            ibeta = (ib - ic) / math.sqrt(3)
            ang = math.degrees(math.atan2(ibeta, ialpha))
            mag = math.hypot(ialpha, ibeta)
            print(f"measured current: ia {ia:+.3f} ib {ib:+.3f} ic {ic:+.3f} A ({n} reads) -> |i| {mag:.3f} A at "
                  f"{ang:+.1f} deg el. (target {d_deg:+.1f}, error {wrap180(ang - d_deg):+.1f})")
            th = true_angle()
            if th is not None:
                print(f"  (model) rotor d axis: {th:.1f} deg el. (error vs target {wrap180(th - d_deg):+.1f}, "
                      f"vs measured current {wrap180(th - ang):+.1f})")
            speak(f"Rotor calé. Bloque la roue. {int(a.hold)} secondes")
            t0 = time.perf_counter()
            said = set()
            while True:
                left = a.hold - (time.perf_counter() - t0)
                if left <= 0:
                    break
                for s in (10, 5):
                    if left <= s < a.hold and s not in said:
                        said.add(s)
                        speak(f"{s} secondes")
                wait(min(0.2, left))
            m2 = wait(0.3, collect=True)
            send("ME0")
            ang2 = math.degrees(math.atan2((m2[1] - m2[2]) / math.sqrt(3), (2 * m2[0] - m2[1] - m2[2]) / 3))
            print(f"end of hold: current at {ang2:+.1f} deg el.; motor disabled (ME0)")
            speak("Moteur coupé. Coupe l'alimentation, débranche les phases, mesure les trois paires", wait=True)
        finally:
            send("ME0")
            send("XH0")
            send("MLC0")
            time.sleep(0.1)
            out = ser.read(8192).decode(errors="replace")
            ser.close()
    for line in out.splitlines():
        if "DISABLED" in line or "fault" in line.lower():
            print("  <", line)
    print(f"\nExpected line inductances for d at {d_deg:+.1f} deg el. (Ld {a.ld}, Lq {a.lq} mH, sinusoidal model):")
    for pair in ("AB", "BC", "CA"):
        print(f"  {pair}: {line_l(a.ld, a.lq, d_deg, pair):.3f} mH")
    print("Measure the three wire pairs (100 Hz, 1 kHz, 10 kHz: Ls and Rs); the odd one out is the firmware pair.")


if __name__ == "__main__":
    main()
