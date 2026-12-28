"""Phoque2 (#124) THE MOTOR TURNS: SimpleFOC velocity open loop (MC3, voltage), one turn if POLE_PAIRS 7 is right, both ways.
Encoder read before / after with the motor disabled: pole pairs = 7 * commanded / measured. Board cuts active (4 A,
heartbeat, 30 s); also stops at 3.8 A read by the board. ME0 at the end in all cases."""
import argparse, math, re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import serial
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("log"); p.add_argument("--u", type=float, default=0.6)
p.add_argument("--v", type=float, default=0.8); p.add_argument("--turns", type=float, default=1.0); p.add_argument("--prepare", action="store_true")
a = p.parse_args(); assert a.u <= 0.6
S = dict(f="Rotation lente, un tour.", b="Un tour dans l'autre sens.", ok="Rotation terminée, moteur coupé.", bad="Rotation arrêtée, moteur coupé.")
say = Speaker(); say.prepare(list(S.values()))
if a.prepare: sys.exit()
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()
s = serial.Serial("COM7", 115200, timeout=0.05)
def ask(cmd, pat, wait=1.2):
    s.reset_input_buffer(); s.write((cmd + "\n").encode()); end, t = time.time() + wait, ""
    while time.time() < end:
        t += s.read(4096).decode(errors="replace")
        if "DISABLED" in t: raise RuntimeError(t.strip())
        m = re.search(pat + r"[^\n]*\n", t)
        if m: return m
    raise RuntimeError(f"no answer to {cmd}: {t!r}")
num = r"(-?\d+\.\d+)"
def current(ms=150):
    g = [float(x) for x in ask(f"EI{ms}", r"I " + " ".join([num] * 4) + r" (\d+) (\d)").groups()]
    if not g[5]: raise RuntimeError("motor disabled by the board")
    if g[3] > 3.8: raise RuntimeError(f"current {g[3]} A")
    return g
def off():
    s.write(b"ME0\n"); time.sleep(0.1); s.write(b"ME0\n"); time.sleep(0.4)
def pos():  # motor disabled only (E also reads the NTC)
    m = ask("E", r"encoder pos (-?\d+) .*?errors (\d+)"); time.sleep(0.5)
    if int(m[2]): raise RuntimeError(f"encoder errors {m[2]}")
    return int(m[1]) * 360 / 4096
def shaft(): return math.degrees(float(ask("MMG6", r"angle: " + num)[1]))
def turn(v):
    e0 = pos()
    for c in ("ME0", "XC", "XH1", "MC3", "MT0", "D0", "M0", "DB0.35"): s.write((c + "\n").encode()); time.sleep(0.06)
    s.write(b"ME1\n"); time.sleep(0.1); u = 0.35
    while u < a.u - 1e-6:
        u = min(a.u, u + 0.02); s.write(f"DB{u:.3f}\n".encode()); current(60)
    c0 = shaft(); pk = 0; t0 = time.time(); s.write(f"M{v}\n".encode()); T = 2 * math.pi * a.turns / abs(v)
    while time.time() - t0 < T:
        g = current(); pk = max(pk, g[3])
    s.write(b"M0\n"); el = time.time() - t0; time.sleep(0.3); c1 = shaft()
    c1 += 360 * round((math.degrees(v * el) - (c1 - c0)) / 360)  # the open loop angle is normalised to one turn
    off(); e1 = pos()
    out(f"v {v:+.2f} rad/s at {u:.2f} V: commanded {c1 - c0:+.1f} deg, encoder {e1 - e0:+.1f} deg, peak {pk:.2f} A, pole pairs "
        + (f"{7 * abs((c1 - c0) / (e1 - e0)):.2f}" if abs(e1 - e0) > 90 else "not measured, the bell did not follow"))
good = False
try:
    off(); say(S["f"], wait=True); turn(a.v); say(S["b"], wait=True); turn(-a.v); good = True
except RuntimeError as e: out(f"STOP: {e}")
finally:
    off(); s.write(b"XH0\n"); s.write(b"DB0.03\n"); time.sleep(0.2); s.reset_input_buffer(); s.write(b"EI300\n"); time.sleep(0.6)
    out("after ME0: " + s.read(4096).decode(errors="replace").strip()); s.close(); say(S["ok"] if good else S["bad"], wait=True)
