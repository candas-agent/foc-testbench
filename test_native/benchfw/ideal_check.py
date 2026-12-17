#!/usr/bin/env python3
"""Ideal plant check (no noise, no dead time, no offsets, exact gains, ideal halls, no cogging): what is left comes from
the library / firmware itself. Angle-locked metrics (per electrical revolution), both directions, several modes; with
--wrap the runs cross the 2^31 and 2^32 us clock wraps (us0). Build the firmware 32 bits like the MCU:
  ARCH="-m32 -msse2 -mfpmath=sse" OBJTAG=dev32 ./build.sh <SimpleFOC dev> <drivers dev> f103-dev
  ./ideal_check.py ./simfw_f103-dev_dev32 [--wrap] [key=value ...]
The 64-bit build (unsigned long 64 bits) shows a false glitch at the 2^32 us wrap: use the 32-bit one."""
import subprocess, sys, numpy as np
IDEAL = ['noise=0', 'offa=0', 'offb=0', 'gaina=0', 'gainb=0', 'tsw=-0.625e-6', 'coss=0', 'cog=0', 'hjit=0', 'hoff=0', 'hea=0', 'heb=0', 'hec=0', 'hda=0', 'hdb=0', 'hdc=0', 'h5=0', 'h7=0', 'vbus_k=1', 'vbus_off=0', 'vbus=26', 'cbus=0', 'Ld=0.4e-3', 'Lq=0.4e-3', 'adc_bits=20', 'loop_jit=0', 'adc_off_shift=0']
def modes():
    PI = ["ME0","VO","MVP0.4","MVI1","MVF0.01","MLC2","XF0","XT0","XI0","XS0"]
    def run(tag, setup, target, dur=16, settle=4, key=()):
        tr = f'/tmp/ideal_m_{tag}.csv'
        cmds = PI + setup + [f"M{target}","ME1",f"@{settle}","trace "+tr+" 0.5",f"@{dur}","trace off","?","ME0"]
        p = subprocess.run([fw]+IDEAL+extra+list(key), input="\n".join(cmds)+"\n", capture_output=True, text=True)
        return np.genfromtxt(tr, delimiter=',', names=True), p.stdout
    def harm(x, ang, n=6, bins=72):
        b = ((ang % (2*np.pi)) / (2*np.pi) * bins).astype(int)
        m = np.array([x[b==k].mean() if np.any(b==k) else np.nan for k in range(bins)])
        th = (np.arange(bins)+.5)/bins*2*np.pi
        return [2*abs(np.nanmean(m*np.exp(-1j*h*th))) for h in range(1,n+1)]
    def stats(tag, d, out):
        th = d['true_angle']; w = d['true_w']
        e = np.angle(np.exp(1j*(d['angle']-th)))
        em = np.angle(np.mean(np.exp(1j*e))); es = np.degrees(np.angle(np.exp(1j*(e-em)))).std()
        hw = harm(w, th); hi = harm(d['true_iq'], th)
        flt = 'FAULT' if d['fault'].max() > 0 or d['enabled'].min() == 0 else ''
        print(f"{tag:26} w {w.mean():8.4f} est {d['velocity'].mean():8.4f} sd {w.std():6.4f} | iq {d['true_iq'].mean():6.3f} sd {d['true_iq'].std():5.3f} id {d['true_id'].mean():6.3f} | "
              f"ang err {np.degrees(em):6.2f} sd {es:5.2f} deg el | w h1 {hw[0]:.4f} h6 {hw[5]:.4f} | iq h1 {hi[0]:.4f} h6 {hi[5]:.4f} {flt}", flush=True)
    VEL_FOC = ["MT2","MC1"]
    cases = []
    for v in [0.5,1,2,5,10]:
        for s in (1,-1):
            cases.append((f"vel foc smooth {s*v}", VEL_FOC, s*v))
    for v in [2,5]:
        for s in (1,-1):
            cases.append((f"vel foc rawhall {s*v}", ["ST5"]+VEL_FOC, s*v))
            cases.append((f"vel volt(XR1) {s*v}", ["XR1","MLU4","MT0","MC1"], s*v))
            cases.append((f"vel dc(XR1) {s*v}", ["XR1","MLU4","MT1","MC1"], s*v))
            cases.append((f"vel openloop {s*v}", [("DB1.0" if v<3 else "DB2"),"MT0","MC3"], s*v))
    for s in (1,-1):
        cases.append((f"torque foc {s*0.45}A", ["MT2","MC0"], s*0.45))
        cases.append((f"torque volt(XR1) {s*1.0}V", ["XR1","MLU4","MT0","MC0"], s*1.0))
    for tag, setup, t in cases:
        d, out = run(tag.replace(' ','_').replace('(','').replace(')',''), setup, t)
        stats(tag, d, out)
    # position modes: go to +30 rad, then -30 rad; true displacement between the two holds should be 60 rad
    for tag, setup in [("angle foc", ["MT2","MLV3","MC2"]), ("angle volt(XR1)", ["XR1","MLU4","MLV3","MT0","MC2"]), ]:
        tr = '/tmp/ideal_m_pos.csv'
        cmds = PI + setup + ["M30","ME1","trace "+tr+" 0.5","@20","M-30","@25","trace off","ME0"]
        subprocess.run([fw]+IDEAL+extra, input="\n".join(cmds)+"\n", capture_output=True, text=True)
        d = np.genfromtxt(tr, delimiter=',', names=True)
        pos = np.unwrap(d['true_angle'])/15
        t = d['t']; a = pos[(t>t[0]+17)&(t<t[0]+20)]; b = pos[t>t[0]+42]
        print(f"{tag:26} +30 hold {a.mean()-pos[0]:8.3f} (sd {a.std():.4f})  -30 hold {b.mean()-pos[0]:8.3f} (sd {b.std():.4f})  travel {a.mean()-b.mean():.3f} rad (60)  max|w| {abs(d['true_w']).max():.2f}", flush=True)

def wrap():
    PI=["ME0","VO","MVP0.4","MVI1","MVF0.01","MLC2","XF0","XT0","XI0","XS0"]
    if True:
      for name,us0 in [("none",0),("2^31",2**31-10e6),("2^32",2**32-10e6)]:
        for tag,setup,tgt in [("vel foc smooth 5",["MT2","MC1"],5),("vel foc smooth -2",["MT2","MC1"],-2),("vel rawhall 5",["ST5","MT2","MC1"],5),("angle hold 3",["MT2","MLV3","MC2"],3),("vel openloop 1",["DB0.5","MT0","MC3"],1)]:
            tr='/tmp/ideal_w.csv'
            cmds=PI+setup+[f"M{tgt}","ME1","@4","trace "+tr+" 0.5","@12","trace off","ME0"]
            subprocess.run([fw]+IDEAL+extra+[f"us0={us0:.0f}"],input="\n".join(cmds)+"\n",capture_output=True,text=True)
            d=np.genfromtxt(tr,delimiter=',',names=True); t=d['t']; w=d['true_w']
            e=np.degrees(np.angle(np.exp(1j*(d['angle']-d['true_angle']))))
            win=(t>9.5)&(t<11); ref=(t>5)&(t<9)
            print(f"{fw.split('_')[-1]:6} {name:5} {tag:18} w ref {w[ref].mean():7.3f} sd {w[ref].std():.4f} | around wrap: w min {w[win].min():7.3f} max {w[win].max():7.3f}  est vel min {d['velocity'][win].min():8.3f} max {d['velocity'][win].max():8.3f}  |angle err| max {abs(e[win]).max():6.1f} (ref {abs(e[ref]).max():5.1f})  fault {int(d['fault'].max())}", flush=True)

if __name__ == "__main__":
    fw = sys.argv[1]
    extra = [a for a in sys.argv[2:] if "=" in a]
    wrap() if "--wrap" in sys.argv else modes()
