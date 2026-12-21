"""Phoque2 (#124) THE MOTOR TURNS: closed loop velocity +v / -v, dead-time compensation --comp, 3 velocity PI settings, encoder angle polled
fast (MMG6). Prints the speed ripple and its content per mechanical turn (1: eccentricity, 42: dead time, 84: cogging
12N14P). Board cuts active (4 A, heartbeat, overspeed, wrong direction, 30 s); also stops above 3.8 A or --vmax. ME0 at the
end in all cases, compensation back to 0. --dry: same exchange, motor never enabled."""
import argparse, re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np, serial
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("log"); p.add_argument("--v", type=float, default=2.0)
p.add_argument("--comp", type=float, default=0.249); p.add_argument("--hold", type=float, default=8.0)
p.add_argument("--vmax", type=float, default=8.0); p.add_argument("--dry", action="store_true")
a = p.parse_args(); assert a.v <= 2.0 and a.comp <= 0.25
S = dict(a="Premier réglage de vitesse.", b="Deuxième réglage, plus ferme.", c="Troisième réglage, encore plus ferme.", ok="Essai terminé, moteur coupé.", bad="Rotation arrêtée, moteur coupé.")
say = Speaker(); say.prepare(list(S.values()))
if a.dry: say = lambda *x, **k: None
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()
s = serial.Serial("COM7", 115200, timeout=0.02)
def cmd(*cs):
    for c in cs: s.write((c + "\n").encode()); time.sleep(0.06)
def off(): cmd("ME0", "ME0")
def poll(hold, rows, cur):
    """angle requests one after the other, EI300 every 0.4 s for the currents and the enabled flag"""
    t0 = time.perf_counter(); last_ei = 0; last_i = t0; buf = b""; s.reset_input_buffer(); s.write(b"MMG6\n"); sent = time.perf_counter()
    while time.perf_counter() - t0 < hold:
        now = time.perf_counter()
        if now - last_ei > 0.4: s.write(b"EI300\n"); last_ei = now
        l = s.readline()
        if not l.endswith(b"\n"):
            buf += l
            if now - sent > 0.3: s.write(b"MMG6\n"); sent = now
        else:
            l = (buf + l).decode(errors="replace"); buf = b""; now = time.perf_counter()
            if "DISABLED" in l or "angle error" in l: raise RuntimeError(l.strip())
            m = re.search(r"angle: (-?\d+\.\d+)", l)
            if m: rows.append(((sent + now) / 2, float(m[1]))); s.write(b"MMG6\n"); sent = time.perf_counter()
            m = re.match(r"I (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) \d+ (\d)", l)
            if m:
                cur.append(float(m[4])); last_i = now
                if not a.dry and m[5] == "0": raise RuntimeError("motor disabled by the board")
                if cur[-1] > 3.8: raise RuntimeError(f"current {cur[-1]} A")
        if now - last_i > 1.5: raise RuntimeError("no current reading for 1.5 s")
        if len(rows) > 20 and rows[-1][0] - rows[-20][0] > 0.02 and abs((rows[-1][1] - rows[-20][1]) / (rows[-1][0] - rows[-20][0])) > a.vmax:
            raise RuntimeError("too fast")
def analyse(name, rows, cur):
    t, x = np.array(rows).T; k = t > t[0] + 1.5; t, x = t[k], x[k]
    np.savetxt(a.log + f".{name}.csv", np.c_[t - t[0], x], delimiter=",", header="t_s,angle_rad", fmt="%.6f")
    dt = 0.005; g = np.arange(t[0], t[-1], dt); y = np.interp(g, t, x)
    w = 4; v = (y[w:] - y[:-w]) / (w * dt)   # speed over 20 ms
    r = f"{name}: {len(t) / (t[-1] - t[0]):.0f} angles/s, max gap {1e3 * np.diff(t).max():.0f} ms, turned {np.degrees(x[-1] - x[0]):+.0f} deg, "
    r += f"mean {(x[-1] - x[0]) / (t[-1] - t[0]):+.2f} rad/s, std {v.std():.2f}, min {v.min():+.2f}, max {v.max():+.2f}, stopped {100 * np.mean(abs(v) < 0.2):.0f} %, peak {max(cur):.2f} A"
    out(r)
    if abs(x[-1] - x[0]) > 6:   # position error against a uniform rotation, resampled on the angle
        e = (y - np.polyval(np.polyfit(g, y, 1), g)); f = np.fft.rfftfreq(len(v), dt); V = abs(np.fft.rfft((v - v.mean()) * np.hanning(len(v)))) * 4 / len(v)
        turn = abs(v.mean()) / (2 * np.pi); top = np.argsort(V)[::-1][:8]
        out("   largest speed ripples: " + ", ".join(f"{f[i] / turn:.1f}/turn {V[i]:.2f}" for i in top))
good = False
try:
    off(); cmd("M0"); s.reset_input_buffer(); cmd("MC1"); time.sleep(0.3); t = s.read(4096).decode(errors="replace")
    if "No aligned sensor" in t: raise RuntimeError("encoder not aligned: EA first")
    s.write(b"MT\n"); time.sleep(0.3); t = s.read(4096).decode(errors="replace")
    if "foc" not in t: raise RuntimeError("not in current control: " + t)
    for name, gp, gi, voice in (("P0.5_I10", 0.5, 10, "a"), ("P1_I20", 1, 20, "b"), ("P2_I40", 2, 40, "c")):
        say(S[voice], wait=True); cmd(f"D{a.comp}", f"MVP{gp}", f"MVI{gi}")
        for d, sg in (("fwd", 1), ("rev", -1)):
            cmd("XH1", "M0")
            if not a.dry: cmd("ME1")
            cmd(f"M{sg * a.v}"); rows, cur = [], []
            try: poll(a.hold, rows, cur)
            finally: off()
            analyse(f"{name}_{d}", rows, cur); time.sleep(0.7)
    good = True
except RuntimeError as e: out(f"STOP: {e}")
finally:
    off(); cmd("M0", "D0", "MVP0.5", "MVI10", "XH0"); time.sleep(0.2); s.reset_input_buffer(); s.write(b"EI300\n"); time.sleep(0.6)
    out("after ME0: " + s.read(4096).decode(errors="replace").strip()); s.close(); say(S["ok"] if good else S["bad"], wait=True)
