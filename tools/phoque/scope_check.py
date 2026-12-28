"""Scope only: speed and value of the VAVG readings used by static_vector.py --scope."""
import sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from amc_scope import setup_channel
from rigol_visa import RigolVisa
s = RigolVisa("169.254.58.172")
s.set(":TIM:SCAL 0.001")
for ch in (1, 2, 3): setup_channel(s, ch, 0.205, -1.644)
s.write(":RUN"); time.sleep(1.5)
t = time.time(); r = []
for _ in range(10): r.append([float(s.query(f":MEAS:ITEM? VAVG,CHAN{c}")) for c in (1, 2, 3)])
print("%.0f ms per 3 channels" % ((time.time() - t) * 100))
for k in range(3): v = [x[k] for x in r]; print("CH%d min %.4f max %.4f mean %.4f V" % (k + 1, min(v), max(v), sum(v) / 10))
s.close()
