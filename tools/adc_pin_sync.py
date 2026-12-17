#!/usr/bin/env python3
"""Current-amp outputs at the ADC pins, on the scope, at the board's sampling instants (Candas1/simplefoc-work#106).

Board: F103 6427 with probe wires on the SD06 amp outputs (U6 pin 1 = PC5 = phase A, U6 pin 7 = PC4 = phase B,
no resistor between amp and MCU: amp output = ADC input), probe grounds on U6 pin 4 (logic ground, never a phase).
Firmware: env dt_f103_6427_cal_sync or dt_f103_6427_cal_vref (adcSync in bench.cpp: PB11 pulse per reading).
Scope (Rigol over VXI-11, rigol_visa.py): CH1 = amp out A (x1 probe), CH2 = amp out B (x1), CH3 = phase B wire
(x10, optional, --ch3 phase: shows the switching edges) or off, CH4 = PB11 (x10).

Question: is the board's reading noise (~2-3 LSB) already on the pin (amp / board analog), or added inside the MCU
(ADC input, sample capacitor, ground)? The tool
1. sends --cmds (they move the motor: owner present only; ME0 always sent after), waits --settle,
2. reads 50 board samples (no scope) to find the DC level of each amp output, centres CH1/CH2 on it at --vdiv,
3. arms the scope (single shot, pulse width trigger on CH4) and the board (sync_arm = n), as adc_sync.py,
4. finds each sampling instant on the scope (PB11 edge minus the TIM1 counter, rank 2 1.31 us later) and averages the
   pin over the ADC sampling window (1.5 ADC cycles = 0.14 us at 10.7 MHz),
5. per phase: sd of the board raw reading and of the pin at the same instants, both in LSB (VDDA / 4096), their
   correlation, fit raw = k * pin + c and the sd of what is left. Pin sd ~ board sd and corr high: the noise is on the
   pin. Pin quiet, board noisy: the noise is added in the MCU.
6. folds the pin around every sampling instant (--win before / after): mean and sd vs time, PNG. Shows if the sample
   falls in a quiet stretch or in a switching / amp recovery transient.

The probe loads the amp output (x1 probe ~100 pF): compare the board sd with and without the probes (adc_sync.py
--no-scope) before trusting the result.

  python tools/adc_pin_sync.py --elf <flashed elf> [--pins A|B|AB] [--coup AC] [--cmds "ME1"] [--vdiv 0.005] [--ch3 phase] [--tag name]
"""
import argparse
import datetime
import json
import os
import struct
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from adc_sync import ADC_RANK_S, F_CPU, REC, SYNC_MAGIC, TIM1_ARR, at, read_raw  # noqa: E402
from board_mem import BoardMemory, RttPort, elf_symbols  # noqa: E402
from rigol_visa import RigolVisa  # noqa: E402

ADC_SAMPLE_S = 1.5 / (64e6 / 6)  # sampling window of each rank (SMPR 1.5 cycles, clock_f103_adc.c)


def scope_setup(sc, a, z0):
    sc.write(":RUN")  # :ACQ:MDEP is only accepted while running
    time.sleep(0.3)
    for ch, z in zip((1, 2), z0):
        if "AB"[ch - 1] not in a.pins:
            sc.set(":CHAN%d:DISP OFF" % ch)  # an unconnected x1 probe at mV/div only shows pickup
            continue
        sc.set(":CHAN%d:DISP ON" % ch)
        sc.set(":CHAN%d:PROB 1" % ch)
        sc.set(":CHAN%d:COUP %s" % (ch, a.coup))
        sc.set(":CHAN%d:BWL 20M" % ch)
        sc.set(":CHAN%d:VERN ON" % ch)
        sc.set(":CHAN%d:SCAL %g" % (ch, a.vdiv))
        sc.set(":CHAN%d:OFFS %g" % (ch, 0 if a.coup == "AC" else -z))
    if a.ch3 == "phase":
        sc.set(":CHAN3:DISP ON")
        sc.set(":CHAN3:PROB 10")
        sc.set(":CHAN3:COUP DC")
        sc.set(":CHAN3:BWL OFF")
        sc.set(":CHAN3:SCAL 10")
        sc.set(":CHAN3:OFFS -30")
    else:
        sc.set(":CHAN3:DISP OFF")
    sc.set(":CHAN4:DISP ON")  # trigger source: must stay displayed
    sc.set(":CHAN4:PROB 10")
    sc.set(":CHAN4:COUP DC")
    sc.set(":CHAN4:SCAL 2")
    sc.set(":CHAN4:OFFS -6")
    sc.set(":TIM:MODE MAIN")
    sc.set(":TIM:SCAL %g" % a.tdiv)
    sc.set(":TIM:OFFS %g" % (5 * a.tdiv))
    sc.set(":ACQ:TYPE %s" % a.acq)
    sc.set(":ACQ:MDEP %d" % a.mdep)
    sc.set(":TRIG:MODE PULS")
    sc.set(":TRIG:PULS:SOUR CHAN4")
    sc.set(":TRIG:PULS:WHEN PGR")
    sc.set(":TRIG:PULS:WIDT 1e-5")
    sc.set(":TRIG:PULS:LEV 1.6")
    sc.set(":TRIG:SWE SING")


def board_capture(mem, sym, n, before=None):
    u32 = lambda nm: struct.unpack("<I", bytes(mem._read(sym[nm][0], 4)))[0]  # noqa: E731
    w32 = lambda nm, x: mem._write(sym[nm][0], struct.pack("<I", x))  # noqa: E731
    w32("sync_count", 0)
    w32("sync_magic", 0)
    if before:
        before()
    w32("sync_arm", n)
    end = time.time() + 5
    while u32("sync_magic") != SYNC_MAGIC:
        if time.time() > end:
            raise RuntimeError("no sync_magic after 5 s (count %d, timeouts %d)" % (u32("sync_count"), u32("sync_timeouts")))
        time.sleep(0.05)
    k = u32("sync_count")
    buf = bytes(mem._read(sym["sync_buf"][0], REC.size * k))
    return np.array([REC.unpack_from(buf, REC.size * i) for i in range(k)], dtype=float), u32("sync_timeouts")


def sample_times(v4, xinc, xorig, n, cyc, cnt, tdir, arr):
    hi = v4 > 1.6
    rise = np.flatnonzero(~hi[:-1] & hi[1:]) + 1
    t_rise = xorig + rise * xinc
    widths = np.array([(np.argmax(~hi[r:]) if (~hi[r:]).any() else 0) * xinc for r in rise])
    k0 = int(np.argmax(widths > 10e-6))  # first pulse 20 us wide = trigger
    t_rise = t_rise[k0:k0 + n]
    if len(t_rise) != n:
        raise RuntimeError("%d PB11 edges on the scope for %d board readings" % (len(t_rise), n))
    sync_err = float(np.max(np.abs(np.diff(t_rise) - np.diff(cyc) / F_CPU)) * 1e6)
    late = np.where(tdir > 0, arr - cnt, arr + cnt) / F_CPU  # ADC trigger = top of TIM1, counting down since
    return t_rise - late, late, sync_err


def fold(v, xinc, xorig, t0, win):
    m = int(round(win / xinc))
    idx = np.round((t0 - xorig) / xinc).astype(int)
    keep = (idx - m >= 0) & (idx + m < len(v))
    seg = np.stack([v[i - m:i + m + 1] for i in idx[keep]])
    return np.arange(-m, m + 1) * xinc, seg.mean(axis=0), seg.std(axis=0), int(keep.sum())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--ip", default="169.254.58.172")
    p.add_argument("--n", type=int, default=200)
    p.add_argument("--cmds", default="", help="';'-separated commands before the capture (moves the motor)")
    p.add_argument("--settle", type=float, default=3.0)
    p.add_argument("--vdda", type=float, default=3.3, help="[V] ADC reference = 3.3 V rail (LSB = vdda / 4096)")
    p.add_argument("--vdiv", type=float, default=0.005, help="CH1/CH2 V/div, centred on the amp output DC level")
    p.add_argument("--tdiv", type=float, default=0.01)
    p.add_argument("--mdep", type=int, default=6000000,
                   help="valid with 2 channels on (6k/60k/600k/6M/12M) and with 3-4 (3k/30k/300k/3M/6M)")
    p.add_argument("--pins", choices=("AB", "A", "B"), default="AB",
                   help="probed amp outputs: CH1 = A, CH2 = B; the other channel is switched off")
    p.add_argument("--acq", default="HRES", help="NORM or HRES")
    p.add_argument("--ch3", choices=("off", "phase"), default="off", help="phase: CH3 = phase B wire, x10 probe")
    p.add_argument("--win", type=float, default=30e-6, help="[s] fold window before / after each sampling instant")
    p.add_argument("--coup", choices=("DC", "AC"), default="DC",
                   help="AC: pin DC level above the offset range (+-2 V below 500 mV/div, pitfalls.md)")
    p.add_argument("--tag", default="pin")
    a = p.parse_args()
    outdir = os.path.join("data", datetime.date.today().isoformat())
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, "adc_pin_sync_%s_%s" % (a.tag, time.strftime("%H%M%S")))
    lsb = a.vdda / 4096

    sym = elf_symbols(a.elf, ["sync_buf", "sync_arm", "sync_magic", "sync_count", "sync_timeouts"])
    cmds = [c.strip() for c in a.cmds.split(";") if c.strip()]
    sc = RigolVisa(a.ip)
    with BoardMemory(a.elf) as mem:
        d = mem.read_dbg()
        if not d["magic"]:
            raise RuntimeError("dbg.magic 0: wrong ELF or firmware not running")
        if not cmds and d["enabled"]:
            raise RuntimeError("motor enabled and no --cmds: refusing (send ME0 first)")
        port = RttPort(mem, timeout=0.1)
        arr = struct.unpack("<I", bytes(mem._read(TIM1_ARR, 4)))[0] & 0xFFFF
        try:
            for c in cmds:
                port.write((c + "\n").encode())
                time.sleep(0.2)
            if cmds:
                time.sleep(a.settle)
            pre, _ = board_capture(mem, sym, 50)
            z0 = (float(np.mean(pre[:, 1])) * lsb, float(np.mean(pre[:, 2])) * lsb)
            scope_setup(sc, a, z0)
            if a.coup == "AC":
                z0 = (0.0, 0.0)  # AC coupling: the scope shows the pin minus its DC level
            dbg_before = mem.read_dbg()

            def arm_scope():
                sc.write(":SING")
                time.sleep(0.5)
            rec, timeouts = board_capture(mem, sym, a.n, arm_scope)
            dbg_after = mem.read_dbg()
        finally:
            if cmds:
                port.write(b"ME0\n")
                time.sleep(0.3)
    n = len(rec)
    cyc, raw_a, raw_b, ia, ib, cnt, tdir = rec.T

    end = time.time() + 10
    while sc.query(":TRIG:STAT?") != "STOP":
        if time.time() > end:
            raise RuntimeError("scope did not trigger")
        time.sleep(0.2)
    npts = int(float(sc.query(":ACQ:MDEP?")))
    chans = tuple(c for c, nm in ((1, "A"), (2, "B")) if nm in a.pins) + ((3,) if a.ch3 == "phase" else ()) + (4,)
    ch = {c: read_raw(sc, c, npts) for c in chans}
    sc.close()

    t_trig, late, sync_err = sample_times(*ch[4], n, cyc, cnt, tdir, arr)
    t_s = {1: t_trig, 2: t_trig + ADC_RANK_S}
    res = {"elf": a.elf, "cmds": cmds, "n": n, "timeouts": timeouts, "tim1_arr": arr, "lsb_mV": lsb * 1e3,
           "z0_V": z0, "late_us": [float(late.min() * 1e6), float(late.max() * 1e6)], "edge_sync_err_us": sync_err,
           "dbg_before": {k: dbg_before[k] for k in ("enabled", "velocity", "fault") if k in dbg_before},
           "dbg_after": {k: dbg_after[k] for k in ("enabled", "velocity", "fault") if k in dbg_after},
           "scope": {"vdiv": a.vdiv, "tdiv": a.tdiv, "mdep": npts, "acq": a.acq, "xinc": ch[4][1]}}
    pin = {}
    folds = {}
    for c, name, raw in ((1, "A", raw_a), (2, "B", raw_b)):
        if name not in a.pins:
            pin[c] = np.full(n, np.nan)
            continue
        v, xi, xo = ch[c]
        pin[c] = np.array([at(v, xi, xo, t + ADC_SAMPLE_S / 2, ADC_SAMPLE_S / 2) for t in t_s[c]]) / lsb
        clip = float(np.mean(np.abs(v - z0[c - 1]) > 3.9 * a.vdiv))  # share of the record off screen
        k, c0 = np.polyfit(pin[c], raw, 1) if np.std(pin[c]) > 0 else (0.0, float(np.mean(raw)))
        r = raw - (k * pin[c] + c0)
        res[name] = {"board_sd_lsb": float(np.std(raw)), "pin_sd_lsb": float(np.std(pin[c])),
                     "board_mean_lsb": float(np.mean(raw)), "pin_mean_lsb": float(np.mean(pin[c])),
                     "corr": float(np.corrcoef(raw, pin[c])[0, 1]) if np.std(pin[c]) > 0 else 0.0,
                     "fit_k": float(k), "resid_sd_lsb": float(np.std(r)),
                     "diff_sd_lsb": float(np.std(raw - pin[c])), "off_screen_share": clip}
        tt, mean, sd, used = fold(v, xi, xo, t_s[c], a.win)
        folds[name] = (tt, mean, sd)
        i0 = len(tt) // 2
        res[name]["fold_sd_at_sample_lsb"] = float(sd[i0] / lsb)
        res[name]["fold_sd_quietest_lsb"] = float(np.min(sd) / lsb)
        res[name]["fold_used"] = used
    if a.ch3 == "phase":
        folds["phase"] = fold(*ch[3], t_trig, a.win)[:3]

    with open(base + ".csv", "w") as f:
        f.write("k,t_trig_s,cnt,dir,raw_a,raw_b,pin_a_lsb,pin_b_lsb\n")
        for i in range(n):
            f.write("%d,%.9f,%d,%d,%d,%d,%.3f,%.3f\n" % (i, t_trig[i], cnt[i], tdir[i], raw_a[i], raw_b[i],
                                                        pin[1][i], pin[2][i]))
    np.savez_compressed(base + "_scope.npz", **{"ch%d" % c: ch[c][0].astype(np.float32) for c in ch},
                        xinc=ch[4][1], xorig=ch[4][2], t_trig=t_trig)
    with open(base + ".json", "w") as f:
        json.dump(res, f, indent=1)
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        names = [nm for nm in ("A", "B") if nm in folds]
        rows = len(names) + ("phase" in folds)
        fig, ax = plt.subplots(rows, 1, sharex=True, figsize=(10, 2.6 * rows), squeeze=False)
        ax = ax[:, 0]
        for i, name in enumerate(names):
            tt, mean, sd = folds[name]
            z = z0["AB".index(name)]
            ax[i].plot(tt * 1e6, (mean - z) / lsb, lw=0.8, label="mean - DC [LSB]")
            ax[i].plot(tt * 1e6, sd / lsb, lw=0.8, label="sd [LSB]")
            ax[i].axvspan(0, ADC_SAMPLE_S * 1e6, color="r", alpha=0.3, label="ADC sampling")
            ax[i].set_ylabel("amp out %s" % name)
            ax[i].legend(loc="upper right", fontsize=7)
            ax[i].grid(alpha=0.3)
        if "phase" in folds:
            tt, mean, sd = folds["phase"]
            ax[-1].plot(tt * 1e6, mean, lw=0.8)
            ax[-1].axvline(0, color="r")
            ax[-1].set_ylabel("phase B [V]")
            ax[-1].grid(alpha=0.3)
        ax[-1].set_xlabel("time from the ADC trigger [us] (B is sampled 1.31 us after A)")
        fig.suptitle("%s  %s" % (os.path.basename(base), " ".join(cmds) or "motor disabled"), fontsize=9)
        fig.tight_layout()
        fig.savefig(base + "_fold.png", dpi=110)
    except ImportError:
        pass
    print(json.dumps(res, indent=1))
    print("files:", base + ".{csv,json}", base + "_scope.npz", base + "_fold.png")


if __name__ == "__main__":
    main()
