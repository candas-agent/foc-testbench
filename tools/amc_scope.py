"""Phase currents from the 3-channel AMC1301 module on the Rigol DS1104Z (Candas1/simplefoc-work#90).

Scope only: nothing is sent to the board. The module is in series in the motor phases, OUT1..OUT3 on CH1..CH3
through SMA -> BNC cables (x1, 1 MOhm, the DS1104Z has no 50 Ohm input). Scope over VXI-11 (rigol_visa.py).
Current: I = (V - zero) / gain, zero ~1.644 V, gain ~0.41 V/A (nominal, Candas1/simplefoc-work#91, not calibrated).

  --setup   CH1..CH3 x1, DC, BW limit 20 MHz, fine scale = gain V/div (1 div = 1 A) centred on the zero:
            the screen reads amps directly, 0 A on the centre line. CH4 stays shown (trigger source).
  --spectrum  noise at standstill per channel at 1 ms/div and 20 us/div (fine scale): sd and the 4 largest lines
            (at 1 ms/div the scope samples at 100 kSa/s: lines above 50 kHz fold back into the sd).
  --log S   log the mean of each channel (screen, 12 divisions) every ~0.3 s for S seconds to --csv, at --lvdiv
            (default 0.205 V/div = 0.5 A/div): DC plateaus of static_vector.py, PC time stamps to align with its log.
  --zero    zero level at standstill: each channel at a fine scale (--zvdiv), screen data read 10 times, mean / sd / pp in V and A;
            the display setup is put back after.
Not corrected by tools/rigol_cal.json (it holds only the x10 probes at 2 and 5 V/div).

  python tools/amc_scope.py --setup
  python tools/amc_scope.py --zero [--zvdiv 0.02] [--json out.json]
"""
import argparse
import json
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(__file__))
from rigol_visa import RigolVisa  # noqa: E402

CHS = (1, 2, 3)


def setup_channel(sc, ch, vdiv, offs):
    sc.set(":CHAN%d:DISP ON" % ch)
    sc.set(":CHAN%d:PROB 1" % ch)
    sc.set(":CHAN%d:COUP DC" % ch)
    sc.set(":CHAN%d:BWL 20M" % ch)
    sc.set(":CHAN%d:UNIT VOLT" % ch)
    sc.set(":CHAN%d:VERN ON" % ch)
    sc.set(":CHAN%d:SCAL %g" % (ch, vdiv))
    sc.set(":CHAN%d:OFFS %g" % (ch, offs))


def capture(sc, ch, nread):
    """Screen data (NORM, 1200 points) read nread times while running: no :STOP needed."""
    sc.write(":WAV:SOUR CHAN%d" % ch)
    sc.write(":WAV:MODE NORM")
    sc.write(":WAV:FORM BYTE")
    raw = b""
    for _ in range(nread):
        raw += sc.query_block(":WAV:DATA?")
        time.sleep(0.2)
    pre = sc.query(":WAV:PRE?").split(",")
    yinc, yorig, yref = float(pre[7]), float(pre[8]), float(pre[9])
    return (np.frombuffer(raw, dtype=np.uint8).astype(float) - yorig - yref) * yinc, yinc


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ip", default="169.254.58.172")
    ap.add_argument("--setup", action="store_true")
    ap.add_argument("--zero", action="store_true")
    ap.add_argument("--z0", type=float, default=1.644, help="zero level, V")
    ap.add_argument("--gain", type=float, default=0.41, help="V per A")
    ap.add_argument("--zvdiv", type=float, default=0.02, help="V/div for the zero reading")
    ap.add_argument("--tdiv", type=float, default=0.001)
    ap.add_argument("--nread", type=int, default=10, help="screen reads per channel (1200 points each)")
    ap.add_argument("--spectrum", action="store_true")
    ap.add_argument("--log", type=float, default=0)
    ap.add_argument("--lvdiv", type=float, default=0.205)
    ap.add_argument("--csv")
    ap.add_argument("--json")
    a = ap.parse_args()

    sc = RigolVisa(a.ip, timeout=5)
    print(sc.query("*IDN?"))
    sc.set(":CHAN4:DISP ON")  # the DS1104Z refuses a hidden trigger source
    sc.set(":TIM:SCAL %g" % a.tdiv)
    sc.set(":ACQ:MDEP AUTO")
    sc.set(":ACQ:TYPE NORM")
    sc.set(":TRIG:SWE AUTO")

    res = {}
    if a.zero:
        for ch in CHS:
            setup_channel(sc, ch, a.zvdiv, -a.z0)
        sc.write(":RUN")
        time.sleep(1.5)
        for ch in CHS:
            v, lsb = capture(sc, ch, a.nread)
            i = (v - a.z0) / a.gain
            r = dict(n=len(v), mean_V=v.mean(), sd_mV=1e3 * v.std(), pp_mV=1e3 * np.ptp(v),
                     mean_mA=1e3 * i.mean(), sd_mA=1e3 * i.std(), pp_mA=1e3 * np.ptp(i), lsb_mV=1e3 * lsb)
            res["CH%d" % ch] = r
            if len(v) == 0:
                sys.exit("CH%d: no data" % ch)
            print("CH%d  mean %.4f V (%+.1f mA)  sd %.2f mV (%.1f mA)  pp %.1f mV (%.0f mA)  LSB %.2f mV  n %d" % (
                ch, r["mean_V"], r["mean_mA"], r["sd_mV"], r["sd_mA"], r["pp_mV"], r["pp_mA"], r["lsb_mV"], r["n"]))

    if a.spectrum:
        z = {ch: res.get("CH%d" % ch, {}).get("mean_V", a.z0) for ch in CHS}
        for ch in CHS:
            setup_channel(sc, ch, a.zvdiv, -z[ch])
        for tdiv in (0.001, 2e-5):
            sc.set(":TIM:SCAL %g" % tdiv)
            time.sleep(1.5)
            for ch in CHS:
                v, _ = capture(sc, ch, 3)
                n = 1200
                v = v[:3 * n] - v.mean()
                amp = np.mean([np.abs(np.fft.rfft(v[k * n:(k + 1) * n])) * 2 / n for k in range(3)], axis=0)
                f = np.fft.rfftfreq(n, 12 * tdiv / n)
                top = np.argsort(amp[1:])[-4:][::-1] + 1
                res["spec_%g_CH%d" % (tdiv, ch)] = dict(sd_mV=1e3 * v.std(), lines=[(f[k], 1e3 * amp[k]) for k in top])
                print("%g s/div CH%d  sd %.2f mV (%.1f mA)  lines: %s" % (tdiv, ch, 1e3 * v.std(), 1e3 * v.std() / a.gain,
                      ", ".join("%.1f kHz %.2f mV" % (f[k] / 1e3, 1e3 * amp[k]) for k in top)))
        sc.set(":TIM:SCAL %g" % a.tdiv)

    if a.log:
        z = {ch: res.get("CH%d" % ch, {}).get("mean_V", a.z0) for ch in CHS}
        for ch in CHS:
            setup_channel(sc, ch, a.lvdiv, -z[ch])
        sc.write(":RUN")
        time.sleep(1)
        with open(a.csv, "w") as f:
            f.write("t," + ",".join("ch%d_V,ch%d_A" % (ch, ch) for ch in CHS) + "\n")
            t_end = time.time() + a.log
            while time.time() < t_end:
                t = time.time()
                row = []
                for ch in CHS:
                    v, _ = capture(sc, ch, 1)
                    row += [v.mean(), (v.mean() - z[ch]) / a.gain]
                f.write("%.3f," % t + ",".join("%.5f" % x for x in row) + "\n")
                f.flush()
        print("log written:", a.csv)

    if a.setup or a.zero or a.spectrum or a.log:
        zeros = {ch: res.get("CH%d" % ch, {}).get("mean_V", a.z0) for ch in CHS}
        for ch in CHS:
            setup_channel(sc, ch, a.gain, -zeros[ch])
        sc.write(":RUN")
        print("display: %g V/div = 1 A/div, centre = %s V" % (a.gain, " / ".join("%.4f" % zeros[ch] for ch in CHS)))
        for ch in CHS:
            print(ch, [sc.query(":CHAN%d:%s?" % (ch, k)) for k in ("PROB", "COUP", "SCAL", "OFFS", "BWL")])

    if a.json:
        with open(a.json, "w") as f:
            json.dump(dict(z0=a.z0, gain=a.gain, zvdiv=a.zvdiv, tdiv=a.tdiv, res=res), f, indent=1)
    sc.close()


if __name__ == "__main__":
    main()
