import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 and not '=' in sys.argv[1] else './simfw_f103-dev_dev32'
for w in (1,2,3,4):
  for tgt in (5,-5):
    tr=tracefile()
    out,d=run(fw, PI+["XR1","MLU4","MT2","MC1",f"M{tgt}","ME1","trace "+tr+" 1","@6","trace off","ME0"], [f"hall_wire={w}"], tr)
    t=d['t']; m=t>t[0]+3; w_=d['true_w']; ii=np.hypot(d['true_iq'],d['true_id'])
    print(f"known zero, hall_wire {w} target {tgt:3}: true w mean {w_[m].mean():7.2f} max|w| {abs(w_).max():6.2f} est {d['velocity'][m].mean():7.2f} |i| mean {ii[m].mean():.2f} max {ii.max():.2f}")
