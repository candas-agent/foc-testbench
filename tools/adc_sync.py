#!/usr/bin/env python3
"""Board current readings against the AMC1301 module at the same instants (Candas1/simplefoc-work#64, #90).

Firmware: env dt_f103_6427_cal_sync (adcSync in bench.cpp). Scope: Rigol DS1104Z over VXI-11 (rigol_visa.py),
CH1..CH3 = AMC1301 module outputs in series in phases A/B/C, CH4 = PB11 of the board.

The tool sets the scope (CH1..3 at --vdiv around the module zero, CH4 logic, pulse width trigger > 10 us on CH4,
single shot), then writes sync_arm over SWD: the next N control loops each wait for a fresh injected conversion, raise
PB11 (first pulse 20 us wide = trigger) and keep the board readings (sync_buf). It then reads the 4 channels, finds the
PB11 rising edges, goes back to the ADC trigger instant with the TIM1 counter stored with each reading (trigger at the
top of the centre-aligned count, counting down), and takes the module current at the sampling instant of each phase.

Result per phase: sd of the board, sd of the module at the same instants (real current changes between readings),
linear fit board = k * module + c and the sd of what is left (board noise + module noise ~6 mA).

--cmds "ME1;V5" sends commands before the capture (they move the motor: owner present only); ME0 is always sent after.
Without --cmds the motor is not touched (it must be disabled: logic test).

With env dt_f103_6427_cal_xadc the ranks 3-4 are the other motor's current amps (sync_vref = rank 3, sync_x2 = rank 4):
"extra" gives their sd and correlation with A and B (ADC + MCU noise on an amp that carries no current).
With env dt_f103_6427_cal_vref (#106) the board also converts VREFINT as rank 3 of the same sequence (sync_vref):
sd of VREFINT in LSB (ADC floor: reference + converter) next to the raw sd of A and B, their correlation with VREFINT,
and the raw sd of A and B after a ratiometric correction (raw * mean(VREFINT) / VREFINT). --no-scope: board readings
only (no module, no scope needed).

  python tools/adc_sync.py --elf <flashed elf> [--n 200] [--cmds "ME1;V5"] [--settle 3] [--tag name] [--no-scope]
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
from board_mem import BoardMemory, RttPort, elf_symbols  # noqa: E402
from rigol_visa import RigolVisa  # noqa: E402

SYNC_MAGIC = 0x5C0A0001
REC = struct.Struct("<IHHffHH")  # SyncSample in bench.cpp
F_CPU = 64e6                     # F103 bench clock, also TIM1 clock
ADC_RANK_S = 14 / (64e6 / 6)     # 1.5 + 12.5 cycles at ADC = PCLK2/6 (clock_f103_adc.c): rank 2 sampled 1.31 us later
TIM1_ARR = 0x40012C2C


def scope_setup(sc, a):
    sc.write(":RUN")  # :ACQ:MDEP is only accepted while running
    time.sleep(0.3)
    for ch, z in zip((1, 2, 3), a.z0):
        sc.set(":CHAN%d:DISP ON" % ch)
        sc.set(":CHAN%d:PROB 1" % ch)
        sc.set(":CHAN%d:COUP DC" % ch)
        sc.set(":CHAN%d:BWL 20M" % ch)
        sc.set(":CHAN%d:VERN ON" % ch)
        sc.set(":CHAN%d:SCAL %g" % (ch, a.vdiv))
        sc.set(":CHAN%d:OFFS %g" % (ch, -z))
    sc.set(":CHAN4:DISP ON")
    sc.set(":CHAN4:PROB 10")  # x10 probe on PB11 (3.3 V read as 0.33 V with PROB 1)
    sc.set(":CHAN4:COUP DC")
    sc.set(":CHAN4:SCAL 2")
    sc.set(":CHAN4:OFFS -6")
    sc.set(":TIM:MODE MAIN")
    sc.set(":TIM:SCAL %g" % a.tdiv)
    sc.set(":TIM:OFFS %g" % (5 * a.tdiv))  # trigger one division from the left edge
    sc.set(":ACQ:TYPE %s" % a.acq)
    sc.set(":ACQ:MDEP %d" % a.mdep)
    sc.set(":TRIG:MODE PULS")
    sc.set(":TRIG:PULS:SOUR CHAN4")
    sc.set(":TRIG:PULS:WHEN PGR")
    sc.set(":TRIG:PULS:WIDT 1e-5")
    sc.set(":TRIG:PULS:LEV 1.6")
    sc.set(":TRIG:SWE SING")


def read_raw(sc, ch, npts):
    sc.write(":WAV:SOUR CHAN%d" % ch)
    sc.write(":WAV:MODE RAW")
    sc.write(":WAV:FORM BYTE")
    raw = b""
    step = 250000
    for start in range(1, npts + 1, step):
        sc.write(":WAV:STAR %d" % start)
        sc.write(":WAV:STOP %d" % min(start + step - 1, npts))
        raw += sc.query_block(":WAV:DATA?")
    pre = sc.query(":WAV:PRE?").split(",")
    xinc, xorig = float(pre[4]), float(pre[5])
    yinc, yorig, yref = float(pre[7]), float(pre[8]), float(pre[9])
    v = (np.frombuffer(raw, dtype=np.uint8).astype(float) - yorig - yref) * yinc
    return v, xinc, xorig


def at(v, xinc, xorig, t, half):
    i = (t - xorig) / xinc
    lo, hi = int(round(i - half / xinc)), int(round(i + half / xinc)) + 1
    return float(np.mean(v[max(lo, 0):max(hi, lo + 1)]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--ip", default="169.254.58.172")
    p.add_argument("--n", type=int, default=200)
    p.add_argument("--cmds", default="", help="';'-separated commands before the capture (moves the motor)")
    p.add_argument("--settle", type=float, default=3.0)
    p.add_argument("--z0", type=float, nargs=3, default=(1.6452, 1.6465, 1.6451), help="module zero per channel [V]")
    p.add_argument("--gain", type=float, default=0.41, help="module V/A (nominal, #91)")
    p.add_argument("--vdiv", type=float, default=0.205, help="0.205 V/div = 0.5 A/div")
    p.add_argument("--tdiv", type=float, default=0.01)
    p.add_argument("--mdep", type=int, default=300000)
    p.add_argument("--acq", default="HRES", help="NORM or HRES")
    p.add_argument("--avg", type=float, default=0.5e-6, help="[s] half window of the module mean at each instant")
    p.add_argument("--tag", default="sync")
    p.add_argument("--no-scope", action="store_true", help="board readings only (no scope, no module)")
    p.add_argument("--quiet-swd", type=float, default=0.0,
                   help="[s] no SWD access for this long after arming (SWD activity during the readings, #106)")
    a = p.parse_args()
    outdir = os.path.join("data", datetime.date.today().isoformat())
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, "adc_sync_%s_%s" % (a.tag, time.strftime("%H%M%S")))

    sym = elf_symbols(a.elf, ["sync_buf", "sync_arm", "sync_magic", "sync_count", "sync_timeouts"],
                      optional=["sync_vref", "vref_jsqr", "sync_x2"])
    sc = None
    if not a.no_scope:
        sc = RigolVisa(a.ip)
        scope_setup(sc, a)
    cmds = [c.strip() for c in a.cmds.split(";") if c.strip()]
    dbg_before = None
    with BoardMemory(a.elf) as mem:
        u32 = lambda n: struct.unpack("<I", bytes(mem._read(sym[n][0], 4)))[0]  # noqa: E731
        w32 = lambda n, x: mem._write(sym[n][0], struct.pack("<I", x))  # noqa: E731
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
            dbg_before = mem.read_dbg()
            w32("sync_count", 0)
            w32("sync_magic", 0)
            if sc:
                sc.write(":SING")
                time.sleep(0.5)  # scope armed (WAIT)
            w32("sync_arm", a.n)
            if a.quiet_swd:
                time.sleep(a.quiet_swd)
            end = time.time() + 5
            while u32("sync_magic") != SYNC_MAGIC:
                if time.time() > end:
                    raise RuntimeError("no sync_magic after 5 s (count %d, timeouts %d)" % (u32("sync_count"), u32("sync_timeouts")))
                time.sleep(0.05)
            dbg_after = mem.read_dbg()
        finally:
            if cmds:
                port.write(b"ME0\n")
                time.sleep(0.3)
        n = u32("sync_count")
        timeouts = u32("sync_timeouts")
        buf = bytes(mem._read(sym["sync_buf"][0], REC.size * n))
        vref = None
        if "sync_vref" in sym:
            jsqr = u32("vref_jsqr")
            if not jsqr:
                raise RuntimeError("sync_vref in the ELF but vref_jsqr 0: VREFINT not added to the sequence")
            vref = np.frombuffer(bytes(mem._read(sym["sync_vref"][0], 2 * n)), dtype="<u2").astype(float)
            if "sync_x2" in sym:  # env _xadc: ranks 3-4 = the other motor's amps, not VREFINT
                x2 = np.frombuffer(bytes(mem._read(sym["sync_x2"][0], 2 * n)), dtype="<u2").astype(float)
    rec = np.array([REC.unpack_from(buf, REC.size * i) for i in range(n)], dtype=float)
    cyc, raw_a, raw_b, ia, ib, cnt, tdir = rec.T
    res = {"elf": a.elf, "cmds": cmds, "n": n, "timeouts": timeouts, "tim1_arr": arr,
           "loop_us": float(np.mean(np.diff(cyc)) / F_CPU * 1e6),
           "dbg_before": {k: dbg_before[k] for k in ("enabled", "velocity", "fault") if k in dbg_before},
           "dbg_after": {k: dbg_after[k] for k in ("enabled", "velocity", "fault") if k in dbg_after},
           "raw_sd_lsb": {"A": float(np.std(raw_a)), "B": float(np.std(raw_b))},
           "board_sd_mA": {"A": float(np.std(ia) * 1e3), "B": float(np.std(ib) * 1e3)}}
    if vref is not None and "sync_x2" in sym:
        res["extra"] = {"jsqr": "0x%06X" % jsqr}
        for nm, x in (("x1", vref), ("x2", x2)):
            res["extra"][nm] = {"mean_lsb": float(np.mean(x)), "sd_lsb": float(np.std(x)),
                                "min": int(x.min()), "max": int(x.max()), "zero_frac": float(np.mean(x == 0)),
                                "corr_A": float(np.corrcoef(raw_a, x)[0, 1]) if np.std(x) > 0 else 0.0,
                                "corr_B": float(np.corrcoef(raw_b, x)[0, 1]) if np.std(x) > 0 else 0.0}
    elif vref is not None:
        mv = float(np.mean(vref))
        res["vref"] = {"jsqr": "0x%06X" % jsqr, "mean_lsb": mv, "sd_lsb": float(np.std(vref)),
                       "min": int(vref.min()), "max": int(vref.max()),
                       "vdda_mV_nominal": 1200.0 * 4095 / mv,  # VREFINT typ. 1.20 V (F103 has no factory value)
                       "corr_A": float(np.corrcoef(raw_a, vref)[0, 1]) if np.std(vref) > 0 else 0.0,
                       "corr_B": float(np.corrcoef(raw_b, vref)[0, 1]) if np.std(vref) > 0 else 0.0,
                       "ratio_sd_lsb_A": float(np.std(raw_a * mv / vref)),
                       "ratio_sd_lsb_B": float(np.std(raw_b * mv / vref))}
    vcol = vref if vref is not None else np.full(n, -1.0)
    if sc is None:
        with open(base + ".csv", "w") as f:
            f.write("k,cyc,cnt,dir,raw_a,raw_b,raw_vref,ia_A,ib_A\n")
            for i in range(n):
                f.write("%d,%d,%d,%d,%d,%d,%d,%.5f,%.5f\n" % (i, cyc[i], cnt[i], tdir[i], raw_a[i], raw_b[i],
                        vcol[i], ia[i], ib[i]))
        with open(base + ".json", "w") as f:
            json.dump(res, f, indent=1)
        print(json.dumps(res, indent=1))
        print("files:", base + ".{csv,json}")
        return

    end = time.time() + 10
    while sc.query(":TRIG:STAT?") != "STOP":
        if time.time() > end:
            raise RuntimeError("scope did not trigger")
        time.sleep(0.2)
    npts = int(float(sc.query(":ACQ:MDEP?")))
    ch = {}
    for c in (1, 2, 3, 4):
        ch[c] = read_raw(sc, c, npts)
    sc.close()

    v4, xinc, xorig = ch[4]
    hi = v4 > 1.6
    rise = np.flatnonzero(~hi[:-1] & hi[1:]) + 1
    t_rise = xorig + rise * xinc
    # first edge = the wide pulse (trigger); keep n edges from there
    widths = []
    for r in rise:
        f = np.argmax(~hi[r:]) if (~hi[r:]).any() else 0
        widths.append(f * xinc)
    widths = np.array(widths)
    k0 = int(np.argmax(widths > 10e-6))
    t_rise = t_rise[k0:k0 + n]
    if len(t_rise) != n:
        raise RuntimeError("%d PB11 edges on the scope for %d board readings" % (len(t_rise), n))
    dt_scope = np.diff(t_rise)
    dt_board = np.diff(cyc) / F_CPU
    sync_err_us = float(np.max(np.abs(dt_scope - dt_board)) * 1e6)

    # ADC trigger = top of TIM1 (counting down since): ARR - cnt timer ticks before the PB11 edge
    late = np.where(tdir > 0, arr - cnt, arr + cnt) / F_CPU
    t_trig = t_rise - late
    t_s = {1: t_trig, 2: t_trig + ADC_RANK_S, 3: t_trig}
    mod = {}
    for c in (1, 2, 3):
        v, xi, xo = ch[c]
        mod[c] = np.array([(at(v, xi, xo, t, a.avg) - a.z0[c - 1]) / a.gain for t in t_s[c]])

    res.update({"late_us": [float(late.min() * 1e6), float(late.max() * 1e6)], "edge_sync_err_us": sync_err_us,
                "scope": {"vdiv": a.vdiv, "tdiv": a.tdiv, "mdep": npts, "acq": a.acq, "xinc": xinc}})
    for name, b, m in (("A", ia, mod[1]), ("B", ib, mod[2])):
        k, c0 = np.polyfit(m, b, 1) if np.ptp(m) > 0.05 else (1.0, float(np.mean(b - m)))
        r = b - (k * m + c0)
        res[name] = {"board_sd_mA": float(np.std(b) * 1e3), "module_sd_mA": float(np.std(m) * 1e3),
                     "board_mean_mA": float(np.mean(b) * 1e3), "module_mean_mA": float(np.mean(m) * 1e3),
                     "fit_k": float(k), "fit_c_mA": float(c0 * 1e3), "resid_sd_mA": float(np.std(r) * 1e3),
                     "diff_sd_mA": float(np.std(b - m) * 1e3)}
    res["C"] = {"module_sd_mA": float(np.std(mod[3]) * 1e3), "board_sd_mA": float(np.std(-(ia + ib)) * 1e3)}

    with open(base + ".csv", "w") as f:
        f.write("k,t_trig_s,cnt,dir,raw_a,raw_b,raw_vref,ia_A,ib_A,mod_a_A,mod_b_A,mod_c_A\n")
        for i in range(n):
            f.write("%d,%.9f,%d,%d,%d,%d,%d,%.5f,%.5f,%.5f,%.5f,%.5f\n" % (
                i, t_trig[i], cnt[i], tdir[i], raw_a[i], raw_b[i], vcol[i], ia[i], ib[i], mod[1][i], mod[2][i], mod[3][i]))
    np.savez_compressed(base + "_scope.npz", **{"ch%d" % c: ch[c][0].astype(np.float32) for c in ch},
                        xinc=xinc, xorig=xorig)
    with open(base + ".json", "w") as f:
        json.dump(res, f, indent=1)
    print(json.dumps(res, indent=1))
    print("files:", base + ".{csv,json}", base + "_scope.npz")


if __name__ == "__main__":
    main()
