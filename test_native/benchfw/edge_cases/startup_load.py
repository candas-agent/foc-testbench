import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw=sys.argv[1] if len(sys.argv)>1 and not '=' in sys.argv[1] else './simfw_f103-dev_dev32'
def case(tag, extra, pre=[], mid=[], tgt=5):
    tr=tracefile()
    out,d=run(fw, PI+pre+["SA"]+mid+["XR1","MLU4","MT2","MC1",f"M{tgt}","ME1","trace "+tr+" 1","@6","trace off","S","ME0"], extra, tr)
    msgs=[l.split('] ',1)[1] for l in out.splitlines() if ('MOT:' in l and float(l[1:10])>4.0) or 'ALIGN' in l or 'zero el' in l]
    t=d['t']; m=t>t[0]+3
    w=d['true_w'][m]; ii=np.hypot(d['true_iq'],d['true_id'])
    print(f"{tag:28} | {' / '.join(m_.replace('MOT:','') for m_ in msgs if 'Success' not in m_ and 'Align ' not in m_)}")
    print(f"{'':28} | target {tgt} true w {w.mean():7.3f} sd {w.std():.3f}  est {d['velocity'][m].mean():7.3f}  |i| max {ii.max():.2f} A mean {ii[m].mean():.2f} id {d['true_id'][m].mean():.2f} enabled {int(d['enabled'].min())}")
case("locked SA, released, ME1", [], pre=["set locked=1"], mid=["set locked=0"])
for tl in (0.2,0.4,0.6,0.8,1.0): case(f"load {tl} Nm during SA", [f"tl={tl}"], mid=["set tl=0"])
