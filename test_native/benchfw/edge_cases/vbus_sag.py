import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 and not '=' in sys.argv[1] else './simfw_f103-dev_dev32'
def sag(tag, mode, mlu, tgt, vlow, extra=[]):
    tr=tracefile()
    out,d=run(fw, PI+["XR1",f"MLU{mlu}",mode,"MC1",f"M{tgt}","ME1","@4","trace "+tr+" 1","@1",f"set vbus={vlow}","@3","set vbus=26","@3","trace off","ME0"], extra, tr)
    t=d['t']-d['t'][0]; w=d['true_w']; iq=d['true_iq']
    low=(t>3)&(t<4); rec=t>4
    bad=np.abs(w-tgt)>0.25; st=(t[rec&bad][-1]-4) if (rec&bad).any() else 0
    print(f"{tag:30} {tgt} rad/s, bus 26->{vlow}->26: speed during sag {w[low].mean():6.2f} (uq {d['uq'][low].mean():5.2f}), after recovery max {w[rec].max():6.2f} settle {st:4.2f} s, |iq| max {abs(iq).max():.2f}")
for v in (20,12,8):
    sag("foc_current MLU13","MT2",13,20,v)
for v in (20,12,8):
    sag("voltage MLU13","MT0",13,20,v)
def pump(tag, mode, mlu, hi, lo, extra):
    tr=tracefile()
    out,d=run(fw, PI+["XR1",f"MLU{mlu}",mode,"MC1",f"M{hi}","ME1","@6","trace "+tr+" 1","@1",f"M{lo}","@4","trace off","ME0"], extra, tr)
    print(f"{tag:30} {hi}->{lo} rad/s: bus max {d['vbus'].max():6.2f} V, |iq| max {abs(d['true_iq']).max():.2f} A")
for c in (1e-3,):
    pump("pump foc_current MLU13","MT2",13,40,0,[f"cbus={c}"])
    PI[5]="MLC5"; pump("pump foc_current MLU13 MLC5","MT2",13,40,0,[f"cbus={c}"]); PI[5]="MLC2"
    pump("pump voltage MLU13","MT0",13,60,5,[f"cbus={c}"])
    pump("pump voltage MLU13 ->0","MT0",13,60,0,[f"cbus={c}"])
