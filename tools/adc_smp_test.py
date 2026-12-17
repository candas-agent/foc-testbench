#!/usr/bin/env python3
"""
Does a longer ADC sampling time on the current channels reduce the calibration-to-calibration scatter of the offsets
(Candas1/simplefoc-work#84)? ESC1 (STM32G431) only, without reflashing: the sample time registers SMPR1 / SMPR2 of
ADC1 and ADC2 are written through the debug probe while the firmware runs (regular conversions stopped with ADSTP for
the write, then restarted: the library converts the currents in the regular group, TIM1 TRGO + DMA, which goes on).
All the channels of both ADCs get the same code (the current, potentiometer, temperature and Vbus channels).

A-B-A: --n XZ replays with the registers as found, --n with --smp, --n again as found (restored). XZ = bench
command replaying the offset calibration (motor disabled, driver enabled at 50 %); firmware built with
BENCH_CALIB_SAMPLES (env esc1_cs): the 2000 raw readings of each XZ go to <out> in the format of
recal_test.py --samples (capture column = sample time), for tools/calib_samples.py.
MOTOR NEVER ENABLED. On a board without its power supply (ESC1 on the ST-Link USB only) no current can flow.

  python tools/adc_smp_test.py --elf <esc1_cs elf> --port COM8 [--n 10] [--smp 4] [--out data/<day>/adc_smp_esc1.csv]
SMP codes (G4): 0 2.5, 1 6.5, 2 12.5, 3 24.5, 4 47.5, 5 92.5, 6 247.5, 7 640.5 ADC clock cycles.
"""
import argparse
import csv
import datetime
import os
import statistics as st
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory  # noqa: E402

ADC_BASE = {"ADC1": 0x50000000, "ADC2": 0x50000100}
CR, SMPR1, SMPR2 = 0x08, 0x14, 0x18
CR_KEEP = 0x70000000          # ADCALDIF, DEEPPWD, ADVREGEN: read/write bits, kept as they are
ADSTART, ADSTP = 1 << 2, 1 << 4
SMP_CYCLES = [2.5, 6.5, 12.5, 24.5, 47.5, 92.5, 247.5, 640.5]


def all_channels(code, n):
    v = 0
    for k in range(n):
        v |= code << (3 * k)
    return v


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--port", default="COM8", help="serial port of the ESC1 (ST-Link virtual COM port)")
    p.add_argument("--n", type=int, default=10, help="XZ replays per setting")
    p.add_argument("--smp", type=int, default=4, help="sample time code for the B part (default 4 = 47.5 cycles)")
    p.add_argument("--out", default=os.path.join("data", datetime.date.today().isoformat(), "adc_smp_esc1.csv"))
    a = p.parse_args()
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    import serial
    port = serial.Serial(a.port, 115200, timeout=0.1)

    def cmd(c, t=0.3):
        port.write((c + "\n").encode())
        end, txt = time.time() + t, ""
        while time.time() < end:
            txt += port.read(4096).decode(errors="replace")
        return txt.strip().replace("\n", " | ")

    with BoardMemory(a.elf) as mem:
        if not mem.has_calib():
            raise RuntimeError("no cal_buf in this ELF: flash esc1_cs")
        if mem.read_dbg()["enabled"]:
            raise RuntimeError("motor enabled: stop (ME0) first")
        cmd("ME0")
        rd = lambda adc, off: struct.unpack("<I", mem._read(ADC_BASE[adc] + off, 4))[0]
        wr = lambda adc, off, v: mem._write(ADC_BASE[adc] + off, struct.pack("<I", v))

        def set_smpr(values):
            """values: {adc: (smpr1, smpr2)}; stops the regular conversions of that ADC for the write"""
            for adc, (s1, s2) in values.items():
                cr = rd(adc, CR)
                running = bool(cr & ADSTART)
                if running:
                    wr(adc, CR, (cr & CR_KEEP) | ADSTP)
                    t0 = time.time()
                    while rd(adc, CR) & ADSTART:
                        if time.time() - t0 > 0.5:
                            raise RuntimeError(f"{adc}: ADSTART still set after ADSTP")
                wr(adc, SMPR1, s1)
                wr(adc, SMPR2, s2)
                got = (rd(adc, SMPR1), rd(adc, SMPR2))
                if running:
                    wr(adc, CR, (rd(adc, CR) & CR_KEEP) | ADSTART)
                if got != (s1, s2):
                    raise RuntimeError(f"{adc}: SMPR read back {got[0]:#x} {got[1]:#x}, wrote {s1:#x} {s2:#x}")
                print(f"{adc}: SMPR1 {s1:#010x} SMPR2 {s2:#010x}, conversions {'restarted' if running else 'were stopped'}")

        orig = {adc: (rd(adc, SMPR1), rd(adc, SMPR2)) for adc in ADC_BASE}
        print("as found:", {k: (f"{v[0]:#x}", f"{v[1]:#x}") for k, v in orig.items()})
        new = {adc: ((s1 & 0x80000000) | all_channels(a.smp, 10), all_channels(a.smp, 9)) for adc, (s1, s2) in orig.items()}
        seq = mem.read_calib()["seq"]
        with open(a.out, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["step", "capture", "seq", "source", "lsb_v", "gain_a", "gain_b", "dt_us", "k", "a", "b",
                        "vref", "vref_cal", "vref_cal_mv"])

            def run(label):
                nonlocal seq
                for k in range(a.n):
                    reply = cmd("XZ", 3.0)
                    if "XZ: offsets recalibrated" not in reply:
                        raise RuntimeError(f"XZ refused: {reply!r}")
                    c = mem.read_calib()
                    if c["seq"] == seq or c["source"] != 1:
                        raise RuntimeError(f"no new XZ readings (seq {c['seq']}, source {c['source']})")
                    seq = c["seq"]
                    dt = (c["t_us"][1] - c["t_us"][0]) & 0xFFFFFFFF
                    vr = c.get("vref", [""] * len(c["a"]))
                    for i, (va, vb) in enumerate(zip(c["a"], c["b"])):
                        w.writerow([f"{label[:2]}{k}", label, c["seq"], 1, f"{c['lsb']:.9g}", f"{c['gain_a']:.6g}",
                                    f"{c['gain_b']:.6g}", dt, i, va, vb, vr[i], c.get("vref_cal", ""),
                                    c.get("vref_cal_mv", "")])
                    f.flush()
                    print(f"{label} {k}: mean a {st.mean(c['a']):.2f} b {st.mean(c['b']):.2f} counts, "
                          f"sd a {st.pstdev(c['a']):.2f} b {st.pstdev(c['b']):.2f} counts, {dt / 1e6:.2f} s", flush=True)

            try:
                run("found")
                set_smpr(new)
                run(f"smp{SMP_CYCLES[a.smp]:g}")
            finally:
                set_smpr(orig)
            run("found2")
    print("saved", a.out)


if __name__ == "__main__":
    main()
