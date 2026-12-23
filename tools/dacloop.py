#!/usr/bin/env python3
"""Runs the dacloop_* firmware (simulated motor on the ESC1, src/dacloop/main.cpp) and keeps its text. No motor, USB only.

  python tools/dacloop.py --port COM8 --out dacloop.txt      # sends R, stops at DACLOOP END or DACLOOP STOP
"""
import argparse
import sys
import time

import serial


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", default="COM8")
    p.add_argument("--out", required=True)
    p.add_argument("--timeout", type=float, default=120)
    a = p.parse_args()
    end, asked, begun = time.monotonic() + a.timeout, False, False
    with serial.Serial(a.port, 115200, timeout=1) as s, open(a.out, "w", encoding="utf-8") as f:
        while time.monotonic() < end:
            line = s.readline().decode("utf-8", "replace").strip()
            if not line:
                continue
            begun = begun or line.startswith("BEGIN")
            if not begun and line.startswith("DACLOOP END"):
                continue  # text of the previous run, still in the ST-Link's buffer
            f.write(line + "\n")
            if not line.startswith(("TRACE", "SWEEP", "EDGE")):
                print(line, flush=True)
            if line.startswith("DACLOOP ready") and not asked:
                s.write(b"R")
                asked = True
            if line.startswith("DACLOOP END"):
                return 0
            if line.startswith("DACLOOP STOP"):
                return 1
    print("no DACLOOP END within %g s (reset the board first: the text is printed once)" % a.timeout)
    return 2


if __name__ == "__main__":
    sys.exit(main())
