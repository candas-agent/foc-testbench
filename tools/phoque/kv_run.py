"""Phoque2 (#124) THE MOTOR TURNS: KV without the scope. Closed loop at --speeds, both directions, P1 I20, dead-time
compensation on; mean Uq, Iq and speed per plateau (after 1.5 s), fit Uq = U0 sign + R Iq + psi we. Board cuts active (4 A,
heartbeat, overspeed 15 rad/s, wrong direction, 30 s); also stops above 3.8 A or --vmax. ME0 at the end. --dry: never enabled."""
import argparse, re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np, serial
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("log"); p.add_argument("--speeds", default="3,5,7,9")
p.add_argument("--comp", type=float, default=0.249); p.add_argument("--hold", type=float, default=5.0)
p.add_argument("--vmax", type=float, default=13.0); p.add_argument("--dry", action="store_true")
a = p.parse_args(); V = [float(x) for x in a.speeds.split(',')]; assert max(V) <= 9 and a.comp <= 0.25 and a.hold * len(V) < 26
S = dict(a="Mesure du KV, le moteur va tourner de plus en plus vite.", b="Même chose dans l'autre sens.", ok="Mesure du KV terminée, moteur coupé.", bad="Rotation arrêtée, moteur coupé.")
say = Speaker(); say.prepare(list(S.values()))
if a.dry: say = lambda *x, **k: None
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()
s = serial.Serial("COM7", 115200, timeout=0.02)
def cmd(*cs):
    for c in cs: s.write((c + "\n").encode()); time.sleep(0.06)
def off(): cmd("ME0", "ME0")
PP, R = 7, 0.095
KEYS = (("MMG1", r"Vq: (-?[0-9.]+)"), ("MMG3", r"Cq: (-?[0-9.]+)"), ("MMG6", r"angle: (-?[0-9.]+)"))
def plateau(hold):
    """Vq, Iq, angle asked in turn; EI300 every 0.4 s for the currents and the enabled flag"""
    d = ([], [], []); cur = []; k = 0; t0 = time.perf_counter(); last_ei = 0; last_i = t0; s.reset_input_buffer(); ask = True; sent = t0; buf = ""
    while time.perf_counter() - t0 < hold:
        now = time.perf_counter()
        if now - last_ei > 0.4: s.write(b"EI300\n"); last_ei = now
        if ask or now - sent > 0.3: s.write((KEYS[k][0] + "\n").encode()); sent = now; ask = False
        buf += s.readline().decode(errors="replace")
        if buf.endswith("\n"):
            l, buf, now = buf, "", time.perf_counter()
            if "DISABLED" in l: raise RuntimeError(l.strip())
            m = re.search(KEYS[k][1], l)
            if m: d[k].append((now - t0, float(m[1]))); k = (k + 1) % 3; ask = True
            m = re.match(r"I (-?[0-9.]+) (-?[0-9.]+) (-?[0-9.]+) (-?[0-9.]+) [0-9]+ ([01])", l)
            if m:
                cur.append(float(m[4])); last_i = now
                if not a.dry and m[5] == "0": raise RuntimeError("motor disabled by the board")
                if cur[-1] > 3.8: raise RuntimeError(f"current {cur[-1]} A")
            x = d[2]
            if len(x) > 20 and abs((x[-1][1] - x[-15][1]) / (x[-1][0] - x[-15][0])) > a.vmax: raise RuntimeError("too fast")
        if now - last_i > 1.5: raise RuntimeError("no current reading for 1.5 s")
    x = np.array(d[2]); x = x[x[:, 0] > 1.5]; w = (x[-1, 1] - x[0, 1]) / (x[-1, 0] - x[0, 0])
    # whole mechanical turns at the end of the plateau: the ripple averages out
    turns = int(abs(x[-1, 1] - x[0, 1]) / (2 * np.pi)); t1 = x[-1, 0] - turns * 2 * np.pi / abs(w) if turns else 1.5
    u, i = (np.array(c) for c in d[:2]); u, i = u[u[:, 0] > t1, 1].mean(), i[i[:, 0] > t1, 1].mean()
    out(f"w {w:+.2f} rad/s  Uq {u:+.4f} V  Iq {i:+.3f} A  peak {max(cur):.2f} A  ({turns} turns, {len(d[0])} readings each)")
    return w, u, i
good, res = False, []
try:
    off(); cmd("M0"); s.reset_input_buffer(); cmd("MC1"); time.sleep(0.3); t = s.read(4096).decode(errors="replace")
    if "No aligned sensor" in t: raise RuntimeError("encoder not aligned: EA first")
    cmd(f"D{a.comp}", "MVP1", "MVI20")
    for sg, voice in ((1, "a"), (-1, "b")):
        say(S[voice], wait=True); cmd("XH1", "M0")
        if not a.dry: cmd("ME1")
        try:
            for v in V: s.write(f"M{sg * v}\n".encode()); res.append(plateau(a.hold))
        finally: off()
        time.sleep(1.0)
    good = True
except RuntimeError as e: out(f"STOP: {e}")
finally:
    off(); cmd("M0", "D0", "MVP0.5", "MVI10", "XH0"); time.sleep(0.2); s.reset_input_buffer(); s.write(b"EI300\n"); time.sleep(0.6)
    out("after ME0: " + s.read(4096).decode(errors="replace").strip()); s.close(); say(S["ok"] if good else S["bad"], wait=True)
def fit(r, res):
    w, u, i = np.array(res).T; y = u - r * i; A = np.c_[w * PP, np.sign(w)]; c, *_ = np.linalg.lstsq(A, y, rcond=None); e = y - A @ c
    se = np.sqrt((e @ e) / max(1, len(y) - 2) * np.linalg.inv(A.T @ A)[0, 0]); return c, se, 60 / (2 * np.pi * np.sqrt(3) * PP * c[0])
if len(res) >= 4 and not a.dry:
    for r in (R, 0.03):
        c, se, kv = fit(r, res); out(f"R {r}: psi {1e3 * c[0]:.3f} mWb +- {1e3 * se:.3f}, U0 {c[1]:+.3f} V, KV {kv:.0f} rpm/V (peak line-line)")
    for sg in (1, -1):
        q = [x for x in res if x[0] * sg > 0]
        if len(q) > 2: out(f"direction {sg:+d}: KV {fit(R, q)[2]:.0f}" )
