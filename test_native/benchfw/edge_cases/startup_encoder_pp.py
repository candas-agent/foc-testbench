import sys, os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from common import *
fw='./simfw_sim-encoder_dev32'
EX=["dz=0.01","fw_align=0.8","R=0.155","kv=17","J=0.0058","tc=0.177","B=0.0029"]+[a for a in sys.argv[1:]]
def case(tag, extra, tgt=5):
    tr=tracefile()
    out,d=run(fw, PI+["XR1","MLU4","MT2","MC1",f"M{tgt}","ME1","trace "+tr+" 1","@6","trace off","ME0"], EX+extra, tr)
    msgs=[l.split('] ',1)[1] for l in out.splitlines() if 'MOT:' in l and ('PP' in l or 'dir' in l or 'Zero' in l or 'ERR' in l)]
    t=d['t']; m=t>t[0]+3
    w=d['true_w'][m]; ii=np.hypot(d['true_iq'],d['true_id'])
    print(f"{tag:22} | {' / '.join(m_.replace('MOT:','') for m_ in msgs)}")
    print(f"{'':22} | target {tgt} true w {w.mean():7.3f} sd {w.std():.3f}  est {d['velocity'][m].mean():7.3f}  |i| max {ii.max():.2f} A mean {ii[m].mean():.2f} id {d['true_id'][m].mean():.2f} enabled {int(d['enabled'].min())}")
case("normal", [])
for fp in (14,16,13,17,7,30): case(f"fw pp {fp} (motor 15)", [f"fw_pp={fp}"])
