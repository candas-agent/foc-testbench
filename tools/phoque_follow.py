#!/usr/bin/env python3
"""
Phoque2 (Candas1/simplefoc-work#124): lowest current at which the bell follows the field. THE MOTOR MOVES.

For each current: static vectors U, V, U (static_vector.py --serial --scope, its cuts on the board and module
currents stay active), encoder read by the E command after each one, motor disabled. The bell must step by
120 / pole pairs = 17.1 deg to V and back. Stops at the first current where both steps are within 4 deg, or on
any error of static_vector.py.

  python tools/phoque_follow.py --scope 169.254.58.172 --targets 1.5 2 2.5 3 --umax 0.65 --log out.log

--revs N: pole pairs instead, at the first target: vectors U, V, W, U... over 1 + N electrical turns in the same
direction (the first turn takes up the friction lag, not counted); pole pairs = 360 * N / encoder movement.
"""
import argparse
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
STEP = 120.0 / 7


def encoder(port):
    """encoder position [deg]; E reads the NTC on ADC1 too: only sent with the motor disabled"""
    import serial
    with serial.Serial(port, 115200, timeout=0.1) as s:
        time.sleep(0.5)
        s.reset_input_buffer()
        s.write(b"ME0\n")
        time.sleep(0.1)
        s.write(b"E\n")
        end, txt = time.time() + 1.0, ""
        while time.time() < end:
            txt += s.read(4096).decode(errors="replace")
    m = re.search(r"encoder pos (-?\d+) .*?errors (\d+)", txt)
    t = re.search(r"NTC high side (-?[\d.]+)", txt)
    if not m or int(m[2]):
        raise RuntimeError(f"encoder read failed: {txt!r}")
    if t and float(t[1]) > 50:
        raise RuntimeError(f"board temperature {t[1]} C")
    return int(m[1]) * 360 / 4096, t[1] if t else "?"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", default="COM7")
    p.add_argument("--scope", required=True)
    p.add_argument("--targets", type=float, nargs="+", required=True)
    p.add_argument("--umax", type=float, required=True)
    p.add_argument("--log", required=True)
    p.add_argument("--revs", type=int, default=0, help="measure the pole pairs over N electrical turns")
    p.add_argument("--prepare", action="store_true", help="voice and encoder read only, no motor command")
    a = p.parse_args()
    from speech import Speaker, number
    say = Speaker()
    ok, ko, err = "La cloche suit le champ, essai terminé, moteur coupé.", "Essai terminé, la cloche ne suit pas, moteur coupé.", "Essai arrêté, moteur coupé."
    turn, done = "Mesure du nombre de pôles, la cloche avance par petits pas.", "Mesure des pôles terminée, moteur coupé."
    say.prepare([f"palier {number(i)} ampère" for i in a.targets] + [ok, ko, err, turn, done])
    log = open(a.log, "a", encoding="utf-8")

    def out(s):
        print(s, flush=True)
        log.write(time.strftime("%H:%M:%S ") + s + "\n")
        log.flush()

    pos, temp = encoder(a.port)
    out(f"encoder {pos:.2f} deg, board {temp} C")
    if a.prepare:
        return
    end = err

    def vector(phase, i):
        """one static vector, motor disabled after it; returns the encoder position"""
        r = subprocess.run([sys.executable, os.path.join(HERE, "static_vector.py"), "--serial", "--port", a.port,
                            "--scope", a.scope, "--pole-pairs", "7", "--umax", str(a.umax), "--owner-ok",
                            "--targets", str(i), "--u-start", "0.35", "--hold", "2", "--off", "0.1",
                            "--imax", str(min(i + 0.8, 3.8)), "--phase", phase, "--no-voice"],
                           capture_output=True, text=True, errors="replace", timeout=60)
        for line in r.stdout.splitlines():
            if re.match(r"module \d|plateau|\s+(target|ramp|<)", line):
                out(f"  {phase}: {line.strip()}")
        if r.returncode or "enabled 1" not in r.stdout or "DISABLED" in r.stdout:
            out(r.stdout[-600:] + r.stderr[-600:])
            raise RuntimeError("static_vector.py stopped")
        pos, temp = encoder(a.port)
        out(f"  {phase}: encoder {pos:.2f} deg, board {temp} C")
        return pos

    try:
        if a.revs:
            say(turn, wait=True)
            where = [vector(ph, a.targets[0]) for ph in "a" + "bca" * (1 + a.revs)]
            moved = where[-1] - where[3]
            out("steps [deg]: " + " ".join(f"{y - x:+.2f}" for x, y in zip(where, where[1:])))
            out(f"{a.revs} electrical turn(s): {moved:+.2f} deg, pole pairs " + (f"{360 * a.revs / abs(moved):.2f}" if abs(moved) > 5 else "not measured (the bell does not follow)"))
            end = done
            return
        for i in a.targets:
            say(f"palier {number(i)} ampère", wait=True)
            where = []
            for phase in "aba":
                where.append(vector(phase, i))
            steps = where[1] - where[0], where[2] - where[1]
            follows = all(abs(abs(d) - STEP) < 4 for d in steps) and steps[0] * steps[1] < 0
            out(f"{i} A: steps {steps[0]:+.2f} / {steps[1]:+.2f} deg (expected {STEP:.1f}), follows: {follows}")
            if follows:
                end = ok
                return
        end = ko
    finally:
        encoder(a.port)  # sends ME0
        say(end, wait=True)


if __name__ == "__main__":
    main()
