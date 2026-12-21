"""Phoque2 (#124), motor disabled: follow the encoder (E command, read only) while the bell is turned by hand."""
import re, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import serial
from speech import Speaker
ASK = "Le moteur est coupé. Tourne la cloche à la main, un quart de tour, puis lâche-la."
SEEN, NONE = "Mouvement bien vu par l'encodeur, merci.", "L'encodeur n'a vu aucun mouvement."
say = Speaker(); say.prepare([ASK, SEEN, NONE])
s = serial.Serial("COM7", 115200, timeout=0.1); s.reset_input_buffer()
log = open(sys.argv[1], "a", encoding="utf-8"); t0 = time.time(); base = last = None; still = asked = 0; lo = hi = 0
while time.time() - t0 < 420:
    if time.time() - asked > 100: say(ASK); asked = time.time()
    s.write(b"E\n"); end = time.time() + 0.5; txt = ""
    while time.time() < end: txt += s.read(4096).decode(errors="replace")
    m = re.search(r"encoder pos (-?\d+) .*?errors (\d+)", txt)
    if not m: continue
    p = int(m[1]) * 360 / 4096
    base = p if base is None else base; d = p - base; lo, hi = min(lo, d), max(hi, d)
    if last is None or abs(d - last) > 0.2:
        l = f"{time.strftime('%H:%M:%S')} {d:8.2f} deg errors {m[2]}"; print(l, flush=True); log.write(l + "\n"); still = time.time()
    last = d
    if hi - lo > 30 and time.time() - still > 5: break
s.close(); say(SEEN if hi - lo > 30 else NONE, wait=True); print(f"range {lo:.1f} .. {hi:.1f} deg, end {last:.1f}")
