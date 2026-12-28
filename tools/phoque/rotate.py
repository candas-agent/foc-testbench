"""Phoque2 (#124) THE MOTOR TURNS: closed loop velocity (MC1, foc_current) +v then -v, 10 s each, after a good EA.
Board cuts active (4 A, heartbeat, overspeed 15 rad/s, wrong direction, 30 s timeout); this script also stops on
|velocity| > vmax, a phase current > 3.8 A, a disabled motor or a missing answer. ME0 at the end in all cases."""
import argparse, re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import serial
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("log"); p.add_argument("--v", type=float, default=2.0)
p.add_argument("--hold", type=float, default=10.0); p.add_argument("--vmax", type=float, default=6.0); p.add_argument("--prepare", action="store_true")
a = p.parse_args()
S = dict(go="Rotation lente, le moteur va tourner.", fwd="Sens positif.", back="Sens négatif.", ok="Rotation terminée, moteur coupé.", bad="Rotation arrêtée, moteur coupé.")
say = Speaker(); say.prepare(list(S.values()))
if a.prepare: sys.exit()
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()
s = serial.Serial("COM7", 115200, timeout=0.05)
def ask(cmd, pat, wait=0.8):
    s.reset_input_buffer(); s.write((cmd + "\n").encode()); end, t = time.time() + wait, ""
    while time.time() < end:
        t += s.read(4096).decode(errors="replace")
        if re.search(r"DISABLED", t): raise RuntimeError(t.strip())
        m = re.search(pat + r"[^\n]*\n", t)
        if m: return m
    raise RuntimeError(f"no answer to {cmd}: {t!r}")
num = r"(-?\d+\.\d+)"
def phase(target, hold):
    s.write(f"M{target}\n".encode()); t0 = time.time(); rows = []
    while time.time() - t0 < hold:
        m = ask("EI200", r"I " + " ".join([num] * 4) + r" (\d+) (\d)"); g = [float(x) for x in m.groups()]
        v = float(ask("MMG5", r"vel: " + num)[1]); iq = float(ask("MMG3", r"Cq: " + num)[1]); uq = float(ask("MMG1", r"Vq: " + num)[1])
        rows.append((time.time() - t0, v, iq, uq, g[3])); out("t %.1f target %.1f vel %.2f iq %.2f uq %.3f imax %.2f" % (rows[-1][0], target, v, iq, uq, g[3]))
        if not g[5]: raise RuntimeError("motor disabled by the board")
        if abs(v) > a.vmax: raise RuntimeError(f"velocity {v}")
        if g[3] > 3.8: raise RuntimeError(f"current {g[3]} A")
    r = [x for x in rows if x[0] > hold / 3]
    if r:
        mean = lambda k: sum(x[k] for x in r) / len(r)
        out(f"== target {target}: mean vel {mean(1):.2f} (min {min(x[1] for x in r):.2f} max {max(x[1] for x in r):.2f}) iq {mean(2):.2f} A uq {mean(3):.3f} V, peak phase current {max(x[4] for x in rows):.2f} A")
good = False
try:
    s.write(b"ME0\n"); time.sleep(0.1); s.write(b"M0\n"); time.sleep(0.1); s.reset_input_buffer()
    s.write(b"MC1\n"); time.sleep(0.4); t = s.read(4096).decode(errors="replace"); out("MC1: " + " / ".join(t.split("\r\n")))
    if "No aligned sensor" in t: raise RuntimeError("encoder not aligned: EA first")
    ask("MT", r"Torque: foc"); s.write(b"XH1\n"); time.sleep(0.1)
    say(S["go"], wait=True)
    s.write(b"ME1\n"); phase(0, 1.0); say(S["fwd"]); phase(a.v, a.hold); phase(0, 1.5); say(S["back"]); phase(-a.v, a.hold); phase(0, 1.0)
    good = True
except RuntimeError as e: out(f"STOP: {e}")
finally:
    for _ in range(2): s.write(b"ME0\n"); time.sleep(0.1)
    s.write(b"XH0\n"); time.sleep(0.2); s.reset_input_buffer(); s.write(b"EI300\n"); time.sleep(0.6); out("after ME0: " + s.read(4096).decode(errors="replace").strip())
    s.close(); say(S["ok"] if good else S["bad"], wait=True)
