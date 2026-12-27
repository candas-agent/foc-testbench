#!/usr/bin/env python3
"""
Static voltage vector on phase A (angle open loop, voltage mode) to check the current sense gain against a meter in
series on phase A. THE MOTOR MOVES (the rotor snaps to the vector, a fraction of a turn): only run it when someone
is next to the bench.

For each target current the open loop voltage is ramped (0.01 V steps) until the mean firmware ia reaches the
target, then held; the motor is disabled between the plateaus (the meter shows 0) and at the end.

  python tools/static_vector.py --port rtt --elf <firmware.elf> --targets 0.5 1 1.5 --hold 7
  BENCH_PROBE=<ESC1 probe> python tools/static_vector.py --port COM8 --elf <esc1 firmware.elf> ...

Vector on phase A: electrical angle 3*pi/2 in SimpleFOC (Ualpha = -sin(angle) * Uq), so ia = I, ib = ic = -I/2.
The shaft target is the angle closest to the current open loop angle (MMG6) with that electrical angle, and >= 0
(a negative open loop angle gives no vector on the ARM boards, simplefoc-work#68).
Dead-time compensation off (D0), heartbeat on. Limits: --umax (never above ALIGN_VOLTAGE 0.8 V without asking) and
a software cut at --imax on any phase.

Boards without SWD (Phoque2 over USB, no ST-Link cable): --serial reads the currents with the firmware command
EI<ms> (mean over a window, max |i|, enabled) instead of the dbg block; no --elf needed.
  python tools/static_vector.py --serial --port COM7 --pole-pairs 7 --umax 0.4 --owner-ok --targets 0.5 1

--scope <ip>: AMC1301 module in series in the phases, on CH1-3 of the Rigol. Zeros are read with the motor disabled;
the ramp also stops when the module reads the target on any phase (a wrong board gain cannot hide the current), and
the module currents are averaged on each plateau. No valid scope reading: the motor is disabled.
"""
import argparse
import math
import os
import contextlib
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort  # noqa: E402

POLE_PAIRS = 15


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", default="rtt", help='command port: "rtt" (F103 / GD32 boards) or a serial port (ESC1: COM8); dbg is read over SWD in both cases')
    p.add_argument("--elf", help="firmware ELF of the flashed firmware (not with --serial)")
    p.add_argument("--serial", action="store_true", help="no SWD: currents from the EI<ms> command (Phoque2)")
    p.add_argument("--no-voice", action="store_true", help="no spoken steps")
    p.add_argument("--targets", type=float, nargs="+", default=[0.5, 1.0, 1.5], help="firmware current targets on the --phase phase [A]")
    p.add_argument("--hold", type=float, default=7.0, help="plateau duration [s]")
    p.add_argument("--off", type=float, default=3.0, help="motor disabled between plateaus [s]")
    p.add_argument("--umax", type=float, default=0.8, help="max open loop voltage [V]")
    p.add_argument("--u-start", type=float, default=0.0, help="ramp start voltage [V], below the current knee")
    p.add_argument("--imax", type=float, default=2.5, help="software cut on any phase current [A]")
    p.add_argument("--pole-pairs", type=int, default=POLE_PAIRS)
    p.add_argument("--phase", choices=["a", "b", "c"], default="a",
                   help="phase the vector is aligned on; the targets apply to that phase current (ia, ib or ic)")
    p.add_argument("--scope", metavar="IP", help="also read the AMC1301 module on CH1-3 of the Rigol and stop on it")
    p.add_argument("--module-gain", type=float, default=0.41, help="AMC1301 module gain [V/A]")
    p.add_argument("--owner-ok", action="store_true", help="the owner allowed --umax above 0.8 V in this session")
    a = p.parse_args()
    if a.umax > 0.8 and not a.owner_ok:
        sys.exit("--umax above ALIGN_VOLTAGE 0.8 V: ask first")
    if a.serial and a.port.lower() == "rtt":
        sys.exit("--serial needs a serial --port")
    if not a.serial and not a.elf:
        sys.exit("--elf is required without --serial")
    from speech import Speaker, number
    say = Speaker(enabled=not a.no_voice)
    say.prepare([f"palier {number(it)} ampère" for it in a.targets])  # natural voice computed before the motor runs

    scope = None
    zeros = [1.644] * 3

    def module():
        """Mean U, V, W currents of the module over the screen (12 ms) [A]."""
        out = []
        for ch in (1, 2, 3):
            for _ in range(5):  # the first answer after a setting change can be 9.9E37 (not measured yet)
                v = float(scope.query(f":MEAS:ITEM? VAVG,CHAN{ch}"))
                if abs(v) < 10:
                    break
                time.sleep(0.05)
            if not abs(v) < 10:  # 9.9E37: no valid measurement
                raise RuntimeError(f"scope CH{ch}: no valid reading ({v})")
            out.append((v - zeros[ch - 1]) / a.module_gain)
        return out

    wide = max(a.targets) > 1.6                    # scope: 1 A/div (+-4 A) instead of 0.5 A/div (+-2 A)
    module_cut = min(a.imax, 3.8 if wide else 1.8)  # below the end of the screen
    if a.scope:
        from amc_scope import setup_channel
        from rigol_visa import RigolVisa
        scope = RigolVisa(a.scope, timeout=5)
        scope.set(":TIM:SCAL 0.001")
        scope.set(":TRIG:SWE AUTO")
        for ch in (1, 2, 3):
            setup_channel(scope, ch, 0.41 if wide else 0.205, -1.644)
        scope.write(":RUN")
        time.sleep(1.5)
        t0 = time.time()
        reads = [module() for _ in range(10)]
        print(f"scope: {(time.time() - t0) / 10 * 1000:.0f} ms per reading of the 3 channels")
        offs = [sum(x[k] for x in reads) / 10 for k in range(3)]
        if max(abs(o) for o in offs) > 0.1:
            sys.exit(f"module zero off by {[round(o, 3) for o in offs]} A from 1.644 V: check the wiring")
        zeros = [z + o * a.module_gain for z, o in zip(zeros, offs)]
        print("module zeros [V]: " + " / ".join(f"{z:.4f}" for z in zeros))

    results = []
    with (contextlib.nullcontext(None) if a.serial else BoardMemory(a.elf)) as mem:
        if a.serial:
            import serial
            ser = serial.Serial(a.port, 115200, timeout=0.2)
        elif a.port.lower() == "rtt":
            ser = RttPort(mem, timeout=0.2)
        else:
            import serial
            ser = serial.Serial(a.port, 115200, timeout=0.2)

        def send(cmd):
            ser.write((cmd + "\n").encode())
            time.sleep(0.05)

        def query(cmd, key="angle"):
            ser.reset_input_buffer()
            ser.write((cmd + "\n").encode())
            t0 = time.time()
            line = ""
            while time.time() - t0 < 1.0:  # e.g. "Monitor | angle: 141.581"
                line = ser.readline().decode(errors="replace").strip()
                if key in line:
                    break
            return line

        def mean_serial(seconds):
            """Mean ia, ib, ic over a window from EI windows of <= 0.4 s (each one keeps the heartbeat alive)."""
            s = [0.0, 0.0, 0.0]
            n = 0
            en = 1
            left = seconds
            while left > 1e-3:
                ms = int(min(left, 0.4) * 1000)
                ser.reset_input_buffer()
                ser.write(f"EI{ms}\n".encode())
                t0 = time.time()
                parts = None
                while time.time() - t0 < ms / 1000 + 1.0:
                    line = ser.readline().decode(errors="replace").strip()
                    if "DISABLED" in line or "fault" in line.lower():
                        print("  <", line)
                    if line.startswith("I "):
                        parts = line.split()
                        break
                if parts is None or len(parts) < 7:
                    raise RuntimeError("no answer to EI (current window)")
                ia, ib, ic, imx = (float(x) for x in parts[1:5])
                k, en = int(parts[5]), int(parts[6])
                if imx > a.imax:
                    raise RuntimeError(f"software cut: {imx:.2f} A > {a.imax} A")
                s[0] += ia * k; s[1] += ib * k; s[2] += ic * k
                n += k
                left -= ms / 1000
            n = max(n, 1)
            return [v / n for v in s] + [float("nan"), n, en]

        def mean_dbg(seconds):
            if a.serial:
                return mean_serial(seconds)
            """Mean ia, ib, ic, electrical angle over a window; None if cut."""
            s = [0.0, 0.0, 0.0]
            n = 0
            ea = 0.0
            en = 0
            t0 = time.perf_counter()
            last_ping = t0
            while time.perf_counter() - t0 < seconds:
                d = mem.read_dbg()
                i = max(abs(d["ia"]), abs(d["ib"]), abs(d["ic"]))
                if i > a.imax:
                    raise RuntimeError(f"software cut: {i:.2f} A > {a.imax} A")
                if d["fault"]:
                    raise RuntimeError(f"board fault {int(d['fault'])}")
                s[0] += d["ia"]; s[1] += d["ib"]; s[2] += d["ic"]
                ea = d["electrical_angle"]
                en = d["enabled"]
                n += 1
                if time.perf_counter() - last_ping > 0.5:
                    send("P")  # keeps the heartbeat alive
                    last_ping = time.perf_counter()
            return [v / n for v in s] + [ea, n, en]

        try:
            for cmd in ("ME0", "XC", "XH1", "MC4", "MT0", "D0", "MLV1", "DB0"):  # MC4 first: MT0 in a closed loop mode is forced back to foc_current
                send(cmd)
            reply = query("MMG6")
            try:
                shaft = float(reply.split()[-1])
            except (ValueError, IndexError):
                raise RuntimeError(f"cannot read the open loop angle (MMG6): {reply!r}")
            pp = a.pole_pairs
            el = 1.5 * math.pi + {"a": 0.0, "b": 2 * math.pi / 3, "c": -2 * math.pi / 3}[a.phase]
            k = round((shaft * pp - el) / (2 * math.pi))
            # target >= 0: in angle open loop the electrical angle is shaft_angle * pole_pairs, not normalised, and
            # _sin() casts it to unsigned: a negative angle gives sin = cos = 0 on the ARM boards (no vector)
            k = max(k, math.ceil(-el / (2 * math.pi)))
            target = (el + 2 * math.pi * k) / pp
            if abs(target - shaft) > 1.0:
                raise RuntimeError(f"open loop angle {shaft:.3f} rad too far from a target >= 0 ({target:.3f} rad): "
                                   "the wheel would turn; bring the open loop angle back near 0 first")
            print(f"open loop shaft angle {shaft:.4f} rad -> target {target:.4f} rad (el. {el:.3f} rad)")
            send(f"M{target:.5f}")
            u = min(a.u_start, a.umax)
            ph = "abc".index(a.phase)  # the target applies to the current of the aligned phase
            for it in a.targets:
                say(f"palier {number(it)} ampère", wait=True)
                send(f"DB{u:.3f}")
                ser.reset_input_buffer()
                send("ME1")
                time.sleep(0.5)  # rotor snaps to the vector
                while True:
                    m = mean_dbg(0.15)
                    if not m[5]:
                        raise RuntimeError("motor disabled by the board during the ramp")
                    mod = module() if scope else None
                    if m[ph] >= it:
                        break
                    if max(abs(x) for x in m[:3]) >= it or (mod and max(abs(x) for x in mod) >= it):
                        print(f"  ramp stopped by another reading: board {[round(x, 3) for x in m[:3]]} A, "
                              f"module {[round(x, 3) for x in mod] if mod else None} A")
                        break
                    if u + 0.01 > a.umax + 1e-6:
                        print(f"  target {it} A not reached at {u:.2f} V (i{a.phase} {m[ph]:.3f} A, enabled {m[5]})")
                        break
                    u += 0.01
                    send(f"DB{u:.3f}")
                if scope:
                    w, mods = [], []
                    t0 = time.time()
                    while time.time() - t0 < a.hold:
                        w.append(mean_dbg(0.3))
                        mods.append(module())
                        if max(abs(x) for x in mods[-1]) > module_cut:
                            raise RuntimeError(f"software cut: module {mods[-1]} A")
                    m = [sum(x[k] for x in w) / len(w) for k in range(3)] + [float("nan"), sum(x[4] for x in w), w[-1][5]]
                    mod = [sum(x[k] for x in mods) / len(mods) for k in range(3)]
                    print(f"module {it:.2f} A: U {mod[0]:.3f} V {mod[1]:.3f} W {mod[2]:.3f} A, {len(mods)} readings")
                else:
                    m = mean_dbg(a.hold)
                results.append((it, u, *m))
                print("  " + " | ".join(query(c, "|") for c in ("MMG0", "MMG1", "MMG2", "MLU")))
                if mem is not None and not mem.link:  # F103 TIM1 state while enabled (wiring / output check)
                    print(f"  TIM1 CCER {mem.target.read32(0x40012C20):#x} BDTR {mem.target.read32(0x40012C44):#x} "
                          f"CCR1-3 {[mem.target.read32(0x40012C34 + 4 * k) for k in range(3)]}")
                print(f"plateau {it:.2f} A: U {u:.2f} V, ia {m[0]:.3f} ib {m[1]:.3f} ic {m[2]:.3f} A, "
                      f"el. angle {m[3]:.3f} rad, enabled {m[5]}, {m[4]} reads")
                send("ME0")
                time.sleep(a.off)
        finally:
            send("ME0")
            send("XH0")
            send("MLV10")
            send("D0")
            time.sleep(0.1)
            out = ser.read(8192).decode(errors="replace")
            ser.close()
    for line in out.splitlines():
        if "DISABLED" in line or "fault" in line.lower():
            print("  <", line)
    print("motor disabled (ME0 sent)")


if __name__ == "__main__":
    main()
