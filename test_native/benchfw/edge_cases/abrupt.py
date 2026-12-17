import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 else './simfw_f103-dev_dev32'
def case(tag, pre, ev, tgt=10, extra=[], dur=4, setup=None):
    tr=tracefile()
    st = setup if setup is not None else ["XR1","MLU4","MT2","MC1"]
    out,d=run(fw, PI+st+[f"M{tgt}","ME1","@3"]+pre+["trace "+tr+" 1","@0.5"]+ev+[f"@{dur}","trace off","ME0"], extra, tr)
    t=d['t']-d['t'][0]; w=d['true_w']; ii=np.hypot(d['true_iq'],d['true_id']); aft=t>0.5; late=t>t[-1]-1
    print(f"{tag:42}: w min {w[aft].min():7.2f} max {w[aft].max():7.2f} end {w[late].mean():7.2f} sd {w[late].std():.3f} | |i| max {ii[aft].max():6.2f} end {ii[late].mean():5.2f} iq meas-true end {(d['iq'][late]-d['true_iq'][late]).mean():6.3f}")
    return out
case("reference 10 rad/s", [], [])
case("reverse 10 -> -10", [], ["M-10"])
case("disable 0.2 s, enable (coasting)", [], ["ME0","@0.2","ME1"])
case("disable/enable every 20 ms x50", [], ["ME0","@0.01","ME1","@0.01"]*50)
case("disable, recal offsets while coasting", [], ["ME0","XZ","ME1"])
case("disable, wait stop 5 s, recal, enable", [], ["ME0","@5","XZ","ME1"])
case("vel -> torque mode MC0 (target 10)", [], ["MC0"])
case("vel -> torque mode MC0 then M0.5", [], ["MC0","M0.5"])
case("vel -> angle mode MC2 (target 10 rad)", [], ["MC2"])
case("vel -> open loop vel MC3", [], ["MC3"])
case("foc_current -> voltage MT0 while running", [], ["MT0"])
case("voltage -> foc_current MT2 while running", [], ["MT2"], setup=["XR1","MLU4","MT0","MC1"])
case("open loop MC3 -> closed loop MC1", [], ["MC1"], setup=["XR1","MLU4","MT2","MC3"], tgt=5)
