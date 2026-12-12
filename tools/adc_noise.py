#!/usr/bin/env python3
"""
Current sense noise at 0 V for each ADC clock / injected sample time (STM32F103, bench command XN), #67 step 4, #64.

THE MOTOR IS ENABLED at 0 V in open loop (DB0, MC4, MT0, as offset_trim.py / offset_drift.py --mode zero) for
~(1 + --avg) s per point, then ME0: real current 0, the measured current is offset + noise. The settings are changed
with the motor disabled (XN refuses otherwise); the offsets are not re-calibrated, so the mean shows the offset shift
of each setting and the standard deviation the noise. The passes alternate the order of the settings (drift).
Main supply on (26 V), wheel free or blocked; owner present (CLAUDE.md).

  python tools/adc_noise.py --env combo_f103 [--div 2,6] [--smp 0,1,3,6] [--passes 4] [--avg 4] [--out f.csv]

Sample time codes: 0 1.5, 1 7.5, 2 13.5, 3 28.5, 4 41.5, 5 55.5, 6 71.5, 7 239.5 cycles. The tool prints the time
of the 2 injected conversions per setting: long ones may end after the low side switches off at high duty (not at
0 V, duty 50 %).
"""
import argparse
import csv
import datetime
import os
import re
import statistics as st
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort  # noqa: E402

SMP_CYCLES = [1.5, 7.5, 13.5, 28.5, 41.5, 55.5, 71.5, 239.5]
PCLK2_MHZ = 64.0  # F103 bench boards (64 MHz, APB2 /1); the firmware prints the real ADC clock


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="combo_f103")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--div", default="2,6", help="ADC clock dividers (2, 4, 6, 8)")
    p.add_argument("--smp", default="0,1,3,6", help="sample time codes 0..7")
    p.add_argument("--passes", type=int, default=4)
    p.add_argument("--avg", type=float, default=4.0, help="[s] reading time per point")
    p.add_argument("--out", help="CSV (default data/<today>/adc_noise.csv)")
    a = p.parse_args()
    divs = [int(x) for x in a.div.split(",")]
    smps = [int(x) for x in a.smp.split(",")]
    if any(d not in (2, 4, 6, 8) for d in divs) or any(not 0 <= s <= 7 for s in smps):
        sys.exit("dividers 2/4/6/8, sample time codes 0..7")
    settings = [(d, s) for d in divs for s in smps]
    for d, s in settings:
        f = PCLK2_MHZ / d
        print(f"/{d} ({f:.1f} MHz{', above the 14 MHz max' if f > 14 else ''}), {SMP_CYCLES[s]} cycles: "
              f"2 conversions {2 * (SMP_CYCLES[s] + 12.5) / f:.2f} us")
    elf = a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")
    out = a.out or os.path.join("data", datetime.date.today().isoformat(), "adc_noise.csv")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)

    with BoardMemory(elf) as mem:
        port = RttPort(mem, timeout=0.1)

        def cmd(c, t=0.3):
            port.write((c + "\n").encode())
            end, txt = time.time() + t, ""
            while time.time() < end:
                txt += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            return txt.strip()

        def measure():
            rows, ts = [], time.time()
            while time.time() - ts < a.avg:
                d = mem.read_dbg()
                if d["fault"] or not d["enabled"]:
                    raise RuntimeError(f"abort (fault or motor disabled): {d}")
                if max(abs(d["ia"]), abs(d["ib"])) > 3:
                    raise RuntimeError(f"abort (current > 3 A at 0 V): {d}")
                rows.append((d["ia"], d["ib"]))
            return rows

        time.sleep(0.2)
        port.reset_input_buffer()
        cmd("ME0")
        first = cmd("XN", 0.5)
        print("initial:", first.replace("\n", " | "))
        m_div = re.search(r"\(/(\d)\)", first)
        m_smp = re.search(r"ADC1 injected: ch\d+ ([\d.]+) cycles", first)
        if not m_div or not m_smp:
            sys.exit("no XN answer: firmware without the XN command (STM32F1 bench firmware needed)")
        initial = (int(m_div.group(1)), SMP_CYCLES.index(float(m_smp.group(1))))
        data = {k: [] for k in settings}
        try:
            for c in ["VO", "D0", "XF0", "DB0", "MC4", "MT0"]:
                cmd(c)
            with open(out, "w", newline="") as f:
                w = csv.writer(f)
                w.writerow(["pass", "div", "smp_cycles", "ia", "ib", "sd_ia", "sd_ib", "n"])
                for k in range(a.passes):
                    order = settings if k % 2 == 0 else settings[::-1]
                    for d, s in order:
                        ans = cmd(f"XN{d},{s}", 0.5)
                        if "Disable" in ans or "ADC clock" not in ans:
                            raise RuntimeError(f"XN{d},{s} refused: {ans}")
                        cmd("ME1", 0.1)
                        try:
                            time.sleep(1.0)
                            rows = measure()
                        finally:
                            cmd("ME0", 0.2)
                        ia = [r[0] for r in rows]
                        ib = [r[1] for r in rows]
                        data[(d, s)].append(rows)
                        w.writerow([k, d, SMP_CYCLES[s], f"{st.mean(ia):.5f}", f"{st.mean(ib):.5f}",
                                    f"{st.pstdev(ia):.5f}", f"{st.pstdev(ib):.5f}", len(rows)])
                        f.flush()
                        print(f"pass {k} /{d} {SMP_CYCLES[s]:5.1f} cyc: ia {st.mean(ia):+.4f} ib {st.mean(ib):+.4f} A, "
                              f"sd {st.pstdev(ia) * 1000:.1f} / {st.pstdev(ib) * 1000:.1f} mA (n {len(rows)})", flush=True)
        finally:
            try:
                cmd("ME0", 0.4)
                print("restore:", cmd(f"XN{initial[0]},{initial[1]}", 0.5).replace("\n", " | "))
                for c in ["DB0.3", "MT2", "MC1", "M0"]:
                    cmd(c)
            except Exception as e:
                print("restore failed (reset the board):", e)
    # noise = mean of the per-pass standard deviations (the pooled one would include the offset drift between passes)
    print(f"\n{'setting':>16} | {'mean ia':>8} {'mean ib':>8} | {'sd ia':>7} {'sd ib':>7} [mA] | passes")
    for (d, s), passes in data.items():
        if not passes:
            continue
        ia = [r[0] for rows in passes for r in rows]
        ib = [r[1] for rows in passes for r in rows]
        sda = st.mean(st.pstdev([r[0] for r in rows]) for rows in passes)
        sdb = st.mean(st.pstdev([r[1] for r in rows]) for rows in passes)
        print(f"/{d} {SMP_CYCLES[s]:5.1f} cycles | {st.mean(ia):+8.4f} {st.mean(ib):+8.4f} | "
              f"{sda * 1000:7.1f} {sdb * 1000:7.1f}      | {len(passes)}")
    print("saved", out)


if __name__ == "__main__":
    main()
