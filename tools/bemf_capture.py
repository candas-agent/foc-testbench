#!/usr/bin/env python3
"""
Back-EMF capture with the Rigol DS1000Z oscilloscope (DS1104Z on the bench) over LAN, SCPI raw socket port 5555.
Nothing is sent to the board: the scope only. The motor is unplugged from the board and turned by hand.

Wiring: probe grounds on motor phase C, CH1 on phase A, CH2 on phase B (line-line voltages U_AC and U_BC).
--ch 1 (or any list): only those channels (others left as they are, e.g. the AMC1301 module), trigger on the first;
one probe = one line voltage (analysis: bemf_coast.py --csv ... --wiring line).
Wheel turned by hand at ~1 turn/s: ~15 Hz electrical, ~3.5 V peak line-line.

Setup sent to the scope: CH1 and CH2 on, DC coupling, probe ratio left as set on the scope, --vdiv V/div, --offs V offset,
timebase --tdiv s/div, memory depth --mdep, edge trigger on CH1 rising at --level V, single shot (:SING).
The script waits for the trigger (:TRIG:STAT? = STOP, up to --timeout s: turn the wheel), then reads both channels
in RAW mode (BYTE, chunks of 250000 points, :WAV:PRE? for the scaling) and saves t, ch1_V, ch2_V to
C:/Dev/data/<date>/bemf_<n>.csv (n = next free number). Prints the sample rate, the number of points and the
peak-to-peak and mean of each channel.

Scale check (--auto): probes on a known DC voltage, e.g. --vdiv 0.5 --offs -3 --tdiv 0.001 --auto: the scope runs
untriggered (auto sweep) for 1 s, is stopped, and the mean of each channel is compared with a multimeter.

  python tools/bemf_capture.py [--ip 169.254.58.172] [--vdiv 2] [--tdiv 0.05] [--level 0.5] [--mdep 600000] [--offs 0] [--auto]
"""
import argparse
import datetime
import os
import socket
import sys
import time

import numpy as np

CHUNK = 250000  # max points per :WAV:DATA? in BYTE format (DS1000Z programming guide)


class Scope:
    def __init__(self, ip, port=5555, timeout=5.0):
        self.s = socket.create_connection((ip, port), timeout=timeout)

    def write(self, cmd):
        self.s.sendall((cmd + "\n").encode())

    def _readline(self):
        buf = b""
        while not buf.endswith(b"\n"):
            d = self.s.recv(4096)
            if not d:
                raise ConnectionError("scope closed the connection")
            buf += d
        return buf.decode().strip()

    def query(self, cmd):
        self.write(cmd)
        return self._readline()

    def _readn(self, n):
        buf = bytearray()
        while len(buf) < n:
            d = self.s.recv(min(65536, n - len(buf)))
            if not d:
                raise ConnectionError("scope closed the connection")
            buf += d
        return bytes(buf)

    def query_block(self, cmd):
        """TMC block: '#' + one digit N + N digits length + data + '\\n'."""
        self.write(cmd)
        head = self._readn(2)
        if head[:1] != b"#":
            raise ValueError("bad TMC header %r" % head)
        n = int(self._readn(int(head[1:2]))) if int(head[1:2]) else 0
        data = self._readn(n)
        self._readn(1)  # trailing '\n'
        return data

    def close(self):
        self.s.close()


def read_channel(sc, ch, npts):
    sc.write(":WAV:SOUR CHAN%d" % ch)
    sc.write(":WAV:MODE RAW")
    sc.write(":WAV:FORM BYTE")
    raw = bytearray()
    start = 1
    while start <= npts:
        stop = min(start + CHUNK - 1, npts)
        sc.write(":WAV:STAR %d" % start)
        sc.write(":WAV:STOP %d" % stop)
        raw += sc.query_block(":WAV:DATA?")
        start = stop + 1
    pre = sc.query(":WAV:PRE?").split(",")
    xinc, xorig = float(pre[4]), float(pre[5])
    yinc, yorig, yref = float(pre[7]), float(pre[8]), float(pre[9])
    v = (np.frombuffer(bytes(raw), dtype=np.uint8).astype(float) - yorig - yref) * yinc
    t = xorig + np.arange(len(v)) * xinc
    return t, v, xinc


def next_path(folder):
    os.makedirs(folder, exist_ok=True)
    n = 1
    while os.path.exists(os.path.join(folder, "bemf_%d.csv" % n)):
        n += 1
    return os.path.join(folder, "bemf_%d.csv" % n)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ip", default="169.254.58.172")
    ap.add_argument("--vdiv", type=float, default=2.0, help="V/div on CH1 and CH2")
    ap.add_argument("--tdiv", type=float, default=0.05, help="timebase s/div (12 div on screen)")
    ap.add_argument("--level", type=float, default=0.5, help="CH1 rising edge trigger level, V")
    ap.add_argument("--mdep", default="600000", help="memory depth, 2 channels: 6000/60000/600000/6000000/12000000")
    ap.add_argument("--offs", type=float, default=0.0, help="vertical offset on CH1 and CH2, V")
    ap.add_argument("--auto", action="store_true", help="no trigger wait: auto sweep, run 1 s, stop (DC scale check)")
    ap.add_argument("--timeout", type=float, default=30.0, help="wait for the trigger, s")
    ap.add_argument("--ch", default="1,2", help="scope channels captured, comma separated (trigger on the first)")
    ap.add_argument("--out", default=None, help="CSV path (default C:/Dev/data/<date>/bemf_<n>.csv)")
    a = ap.parse_args()

    sc = Scope(a.ip)
    print(sc.query("*IDN?"))
    sc.write(":RUN")  # memory depth can only be changed while running
    chs = [int(c) for c in a.ch.split(",")]
    for ch in chs:
        sc.write(":CHAN%d:DISP ON" % ch)
        sc.write(":CHAN%d:COUP DC" % ch)
        sc.write(":CHAN%d:SCAL %g" % (ch, a.vdiv))
        sc.write(":CHAN%d:OFFS %g" % (ch, a.offs))
    if a.ch == "1,2":
        for ch in (3, 4):
            sc.write(":CHAN%d:DISP OFF" % ch)
    sc.write(":ACQ:MDEP %s" % a.mdep)
    sc.write(":TIM:MODE MAIN")
    sc.write(":TIM:MAIN:SCAL %g" % a.tdiv)
    sc.write(":TRIG:MODE EDGE")
    sc.write(":TRIG:EDG:SOUR CHAN%d" % chs[0])
    sc.write(":TRIG:EDG:SLOP POS")
    sc.write(":TRIG:EDG:LEV %g" % a.level)
    print("probe ratio " + ", ".join("CH%d %s" % (ch, sc.query(":CHAN%d:PROB?" % ch)) for ch in chs) + " (not changed)")

    if a.auto:
        sc.write(":TRIG:SWE AUTO")
        sc.write(":RUN")
        time.sleep(1.0)
        sc.write(":STOP")
        time.sleep(0.3)
    else:
        sc.write(":TRIG:SWE SING")
        sc.write(":SING")
        t0 = time.time()
        while sc.query(":TRIG:STAT?") == "STOP":  # the status reads STOP until SINGLE is armed (0 points read then)
            if time.time() - t0 > 5.0:
                sc.close()
                sys.exit("scope did not arm (still STOP 5 s after :SING)")
            time.sleep(0.05)
        print("armed: turn the wheel (timeout %g s)" % a.timeout)
        t0 = time.time()
        while sc.query(":TRIG:STAT?") != "STOP":
            if time.time() - t0 > a.timeout:
                sc.close()
                sys.exit("no trigger within %g s" % a.timeout)
            time.sleep(0.2)

    npts = int(float(sc.query(":ACQ:MDEP?")))
    vs = []
    for ch in chs:
        t, v, xinc = read_channel(sc, ch, npts)
        vs.append(v)
    sc.close()

    path = a.out or next_path(os.path.join("C:/Dev/data", datetime.date.today().isoformat()))
    n = min(len(v) for v in vs)
    np.savetxt(path, np.column_stack([t[:n]] + [v[:n] for v in vs]), delimiter=",",
               header=",".join(["t"] + ["ch%d_V" % ch for ch in chs]), comments="", fmt=["%.9g"] + ["%.5g"] * len(vs))
    print("sample rate %.6g Sa/s, %d points" % (1.0 / xinc, n))
    for ch, v in zip(chs, vs):
        print("CH%d pk-pk %.3f V, mean %.4f V" % (ch, np.ptp(v), v.mean()))
    print("saved", path)


if __name__ == "__main__":
    main()
