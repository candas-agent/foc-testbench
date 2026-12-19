import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 and not '=' in sys.argv[1] else './simfw_f103-dev_dev32'
def case(tag, fault, tgt=5, sens=[], extra=[]):
    tr=tracefile()
    out,d=run(fw, PI+sens+["XR1","MLU4","MT2","MC1",f"M{tgt}","ME1","@3","trace "+tr+" 1","@1"]+fault+["@4","trace off","ME0"], extra, tr)
    t=d['t']-d['t'][0]; w=d['true_w']
    e=np.degrees(np.angle(np.exp(1j*(d['angle']-d['true_angle']))))
    ref=t<1; aft=(t>1); late=t>4
    em=np.degrees(np.angle(np.mean(np.exp(1j*np.radians(e[ref])))))
    el=np.degrees(np.angle(np.mean(np.exp(1j*np.radians(e[late])))))
    ii=np.hypot(d['true_iq'],d['true_id'])
    print(f"{tag:34} tgt {tgt:4}: w after min {w[aft].min():7.2f} max {w[aft].max():7.2f} end {w[late].mean():7.2f} | |i| max {ii[aft].max():5.2f} end {ii[late].mean():5.2f} | angle err before {em:6.1f} end {el:6.1f} deg el, max {abs(e[aft]-em).max():5.1f}")
for tgt in (1,5,20):
    case("one lost edge", ["set hall_drop=1","@0.004" if tgt<10 else "@0.0012","set hall_drop=0"], tgt)
    case("lost edges 1 %", ["set hall_drop=0.01"], tgt)
    case("double interrupts 10 %", ["set hall_dup=0.1"], tgt)
    case("one glitch on A", ["set hall_pulse=0"], tgt)
    case("hall A unplugged (reads 1)", ["set hall_stuck_a=1"], tgt)
    case("hall A unplugged 0.5 s, back", ["set hall_stuck_a=1","@0.5","set hall_stuck_a=-1"], tgt)
