#!/usr/bin/env python3
"""src/hallchar_cost on the PC: check sum and values that tools/hallchar_cost_read.py must find on the board.
  python3 test_native/motorid/library/cost_on_pc.py --lib ../Arduino-FOC [--sim ../arduino-foc-sim]"""
import argparse
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--lib", required=True)
p.add_argument("--sim", default=os.path.join(HERE, "../../../ext/arduino-foc-sim"))
a = p.parse_args()
sys.path.insert(0, os.path.join(a.sim, "suite"))
import build  # noqa: E402
tmp, lib = tempfile.mkdtemp(), os.path.abspath(a.lib)
objs, failed = build.build_library(lib, tmp, 4)
err = failed or build.build_example(lib, os.path.join(HERE, "../../../src/hallchar_cost/main.cpp"), objs, tmp + "/cost", defines={"HALL_COST_PC": 1})
if err:
    sys.exit(str(err))
with open(tmp + "/c.cfg", "w") as f:
    f.write("tsim=0.001\n")
subprocess.run([tmp + "/cost", tmp + "/c.cfg", tmp], capture_output=True)
with open(tmp + "/serial.log") as f:
    line = next(ln.strip() for ln in f if ln.startswith("status"))
print(line, " --expect 0x%08x" % int(line.split()[3]))
