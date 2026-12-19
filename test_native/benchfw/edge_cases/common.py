"""Edge case runs on the ideal plant (Candas1/simplefoc-work: edge cases thread, 2026-12-17). Run from test_native/benchfw.
Firmwares: 32-bit dev builds, e.g. ARCH="-m32 -msse2 -mfpmath=sse" OBJTAG=dev32 ./build.sh <SimpleFOC dev> <drivers dev> f103-dev
(and EXTRA_DEFS=-DBENCH_NO_DEADTIME for sim-hall / sim-encoder / sim-sensorless)."""
import subprocess, os, numpy as np
IDEAL="noise=0 offa=0 offb=0 gaina=0 gainb=0 tsw=-0.625e-6 coss=0 cog=0 hjit=0 hoff=0 hea=0 heb=0 hec=0 hda=0 hdb=0 hdc=0 h5=0 h7=0 vbus_k=1 vbus_off=0 vbus=26 cbus=0 Ld=0.4e-3 Lq=0.4e-3 adc_bits=20 loop_jit=0 adc_off_shift=0 adc_empty=0".split()
PI=["ME0","VO","MVP0.4","MVI1","MVF0.01","MLC2","XF0","XT0","XI0","XS0"]
def run(fw, cmds, extra=(), trace=None):
    p=subprocess.run([fw]+IDEAL+list(extra), input="\n".join(cmds)+"\n", capture_output=True, text=True)
    d=np.genfromtxt(trace, delimiter=',', names=True) if trace else None
    return p.stdout, d
def tracefile(): return f'/tmp/edge_{os.getpid()}.csv'
