"""Phoque2 (#124) CURRENT IN THE MOTOR, IT JERKS: one DC2 = library calibrateDeadtimeCompensation (2 A), about 6 s, blocking:
the firmware protections do not run. Rotor held at ALIGN_VOLTAGE (0.6 V, ~3 A) first, in both directions.
Gives the dead-time voltage and R; the compensation is set back to 0 after (D0)."""
import re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import serial
from amc_scope import setup_channel
from rigol_visa import RigolVisa
from speech import Speaker
START, OK, BAD = "Mesure du temps mort, le moteur va bouger un peu.", "Temps mort mesuré, moteur coupé.", "Problème pendant la mesure, moteur coupé."
say = Speaker(); say.prepare([START, OK, BAD])
if "--prepare" in sys.argv: sys.exit()
log = open(sys.argv[1], "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()
sc = RigolVisa("169.254.58.172"); sc.set(":TIM:SCAL 0.001"); sc.set(":TRIG:SWE AUTO")
for ch in (1, 2, 3): setup_channel(sc, ch, 0.41, -1.644)   # 1 A/div, +-4 A
sc.write(":RUN"); time.sleep(1.5)
def volts():
    r = []
    for ch in (3, 2, 1):  # U, V, W
        for _ in range(5):
            v = float(sc.query(f":MEAS:ITEM? VAVG,CHAN{ch}"))
            if abs(v) < 10: break
        else: raise RuntimeError("scope: no valid reading")
        r.append(v)
    return r
z = [sum(c) / 10 for c in zip(*[volts() for _ in range(10)])]
assert all(abs(v - 1.644) < 0.04 for v in z), z
s = serial.Serial("COM7", 115200, timeout=0.02)
text, peak, n, good = "", [0.0] * 3, 0, False
try:
    s.write(b"ME0\n"); time.sleep(0.3); s.reset_input_buffer()
    say(START, wait=True)
    s.write(b"DC2\n"); end = time.time() + 20
    while time.time() < end and not re.search(r"(Ratio to[^\n]*|Calibration failed|No dead-time[^\n]*)\n", text):
        text += s.read(4096).decode(errors="replace")
        i = [(a - b) / 0.41 for a, b in zip(volts(), z)]; n += 1
        peak = [max(p, abs(x)) for p, x in zip(peak, i)]
    time.sleep(0.2); text += s.read(4096).decode(errors="replace")
    good = "Ratio to" in text
finally:
    s.write(b"ME0\n"); time.sleep(0.1); s.write(b"D0\n"); time.sleep(0.3); s.read(4096)
    for l in text.splitlines():
        if l.strip(): out("  " + l.strip())
    out("module max |mean over 12 ms| U V W: " + " ".join("%.2f" % p for p in peak) + f" A, {n} readings; ME0, D0 sent")
    for c, w in ((b"D\n", 0.6), (b"EI500\n", 0.9), (b"E\n", 0.8)):
        s.write(c); time.sleep(w)
        for l in s.read(8192).decode(errors="replace").splitlines():
            if l.strip(): out("  " + l.strip())
    s.close(); say(OK if good else BAD, wait=True)
