#!/usr/bin/env python3
"""Offset calibration error left by calibrateOffsets() (Candas1/simplefoc-work#103: float rounding of the 2000-read sum).
Motor disabled, ideal plant, 12-bit ADC: the mean measured current after the start-up calibration is the offset error.
Same noise draws in every firmware (same number of reads), so differences between firmwares are exact.
  ARCH="-m32 -msse2 -mfpmath=sse" OBJTAG=<tag> ./build.sh <Arduino-FOC> <drivers> f103-dev   (one per library version)
  ./offset_round.py <noise [A]> <simfw> [<simfw> ...]"""
import subprocess, sys, numpy as np
IDEAL = ['offa=0', 'offb=0', 'gaina=0', 'gainb=0', 'tsw=-0.625e-6', 'coss=0', 'cog=0', 'hjit=0', 'hoff=0', 'h5=0', 'h7=0',
         'vbus_k=1', 'vbus_off=0', 'vbus=26', 'cbus=0', 'adc_bits=12', 'loop_jit=0', 'adc_off_shift=0', 'adc_empty=1']
def offset(fw, extra):
    tr = '/tmp/offset_round.csv'
    subprocess.run([fw] + IDEAL + extra, input="ME0\n@1\ntrace " + tr + " 0.5\n@6\ntrace off\n", capture_output=True, text=True)
    d = np.genfromtxt(tr, delimiter=',', names=True)
    return d['ia'].mean() * 1000, d['ib'].mean() * 1000
noise, fws = sys.argv[1], sys.argv[2:]
print(f"noise {noise} A; offset error a / b [mA] per firmware")
for mid in np.linspace(1.45, 1.85, 9):  # zero-current voltage: the rounding depends on it
    r = [offset(fw, [f'adc_mid={mid:.4f}', f'noise={noise}']) for fw in fws]
    print(f"mid {mid:.3f} V  " + "  ".join(f"{fw.split('_')[-1]} {a:7.3f} {b:7.3f}" for fw, (a, b) in zip(fws, r)), flush=True)
