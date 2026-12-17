import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 and not '=' in sys.argv[1] else './simfw_f103-dev_dev32'
def settle(t,w,tgt,t0,band):
    m=t>t0; tt=t[m]; ww=w[m]; bad=np.abs(ww-tgt)>band
    return (tt[np.where(bad)[0][-1]]-t0) if bad.any() else 0.0
def case(tag, mode, mlu, hi, lo, extra=[], dur=6):
    tr=tracefile()
    out,d=run(fw, PI+["XR1",f"MLU{mlu}",mode,"MC1",f"M{hi}","ME1","trace "+tr+" 1",f"@{dur}",f"M{lo}",f"@{dur}","trace off","ME0"], extra, tr)
    t=d['t']-d['t'][0]; w=d['true_w']; tstep=dur
    a=(t>dur-1)&(t<dur)
    after=(t>tstep)
    ov = (w[after].min()-lo) if lo>=0 else (w[after].max()-lo)
    print(f"{tag:34} hi {hi:5} reached {w[a].mean():7.2f} (uq {d['uq'][a].mean():5.2f} ud {d['ud'][a].mean():5.2f} iq {d['true_iq'][a].mean():5.2f}) | step to {lo}: undershoot {ov:6.2f} rad/s, settle(±0.25) {settle(t,w,lo,tstep,0.25):5.2f} s, |iq| max {abs(d['true_iq'][after]).max():.2f}")
for mlu in ():
    for hi in (8,15,40):
        case(f"foc_current MLU{mlu}", "MT2", mlu, hi, 5)
for hi in ():
    case(f"voltage MLU4", "MT0", 4, hi, 5)
#case("foc_current MLU13 rev -40->-5", "MT2", 13, -40, -5)
#case("foc_current MLU13 40->0", "MT2", 13, 40, 0)
print("--- bus saturation")
for mlu in (13,15,26):
    case(f"foc_current MLU{mlu}", "MT2", mlu, 60, 5)
case(f"voltage MLU13", "MT0", 13, 60, 5)
