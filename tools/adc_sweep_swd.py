"""Sweep the ADC prescaler (RCC_CFGR ADCPRE) and the injected-channel sample time (SMPR) on a running board over SWD
(pyOCD attach, no halt), sample JDR1/JDR2 for each setting, then restore the registers. No flash, no motor command.
Candas1/simplefoc-work#64, #67.  python tools/adc_sweep_swd.py <probe uid> f103|gd32"""
import sys, statistics as st, time, itertools
from pyocd.core.helpers import ConnectHelper
uid, board = sys.argv[1], sys.argv[2]
N = 2000
CFGR, SMPR1, SMPR2, JDR = 0x40021004, 0x4001240C, 0x40012410, 0x4001243C
if board == "f103":   # ch14, ch15 in SMPR1; APB2 64 MHz
    smpr, shifts, apb2 = SMPR1, (12, 15), 64.0
    pres = [(0, 2), (1, 4), (2, 6), (3, 8)]
    times = [(0, 1.5), (1, 7.5), (3, 28.5), (6, 71.5)]
else:                 # GD32F130: ch8, ch9 in SMPR2; APB2 72 MHz, ADC max 28 MHz
    smpr, shifts, apb2 = SMPR2, (24, 27), 72.0
    pres = [(1, 4), (2, 6), (3, 8)]
    times = [(0, 1.5), (1, 7.5), (3, 28.5), (6, 71.5)]
with ConnectHelper.session_with_chosen_probe(unique_id=uid, target_override="cortex_m",
                                             options={"connect_mode": "attach"}) as s:
    t = s.target
    cfgr0, smpr0 = t.read32(CFGR), t.read32(smpr)
    print(f"original CFGR {cfgr0:#010x} SMPR {smpr0:#010x}")
    print("adc_MHz cycles  JDR1_mean JDR1_std  JDR2_mean JDR2_std")
    try:
        for (pv, pdiv), (tv, cyc) in itertools.product(pres, times):
            t.write32(CFGR, (t.read32(CFGR) & ~(3 << 14)) | (pv << 14))
            v = smpr0
            for sh in shifts:
                v = (v & ~(7 << sh)) | (tv << sh)
            t.write32(smpr, v)
            time.sleep(0.2)
            a, b = [], []
            for _ in range(N):
                r = t.read_memory_block32(JDR, 2); a.append(r[0]); b.append(r[1])
            print(f"{apb2/pdiv:6.1f} {cyc:6.1f}  {st.mean(a):8.1f} {st.pstdev(a):7.2f}  {st.mean(b):8.1f} {st.pstdev(b):7.2f}", flush=True)
    finally:
        t.write32(smpr, smpr0)
        t.write32(CFGR, (t.read32(CFGR) & ~(3 << 14)) | (cfgr0 & (3 << 14)))
        print(f"restored CFGR {t.read32(CFGR):#010x} SMPR {t.read32(smpr):#010x}")
