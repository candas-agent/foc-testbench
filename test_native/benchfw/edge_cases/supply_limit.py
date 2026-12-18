"""Current-limited lab supply (isrc, CC mode) with a 1 mF bus: the bus collapses and the drive latches (#107). Run from test_native/benchfw."""
import sys,os; sys.path.insert(0,'edge_cases'); from common import *
fw='./simfw_f103-dev_dev32'
def case(tag, setup, ev, extra, tgt=10, dur=6):
    tr=tracefile()
    out,d=run(fw, PI+setup+[f"M{tgt}","ME1","@3","trace "+tr+" 1"]+ev+[f"@{dur}","trace off","ME0"], extra, tr)
    t=d['t']-d['t'][0]; w=d['true_w']; ii=np.hypot(d['true_iq'],d['true_id']); late=t>t[-1]-1
    print(f"{tag:46}: vbus min {d['vbus'].min():5.1f} max {d['vbus'].max():5.1f} | w min {w.min():6.2f} max {w.max():6.2f} end {w[late].mean():6.2f} (tgt {d['target'][-1]:g}) | |i| max {ii.max():5.2f} end {ii[late].mean():4.2f} vbus end {d["vbus"][late].mean():5.1f} uq end {d["uq"][late].mean():5.2f}",flush=True)
B=["cbus=1e-3","rsup=0.1","isink=0"]
for isrc in (0.3,0.5,1):
  case(f"foc MLC5 isrc {isrc}: 30 then 10", ["XR1","MLU13","MLC5","MT2","MC1"], ["M30","@4","M10"], B+[f"isrc={isrc}"])
  case(f"foc MLC5 isrc {isrc}: 30 then 10 then 0", ["XR1","MLU13","MLC5","MT2","MC1"], ["M30","@4","M10","@3","M0"], B+[f"isrc={isrc}"])
case(f"foc MLC2 isrc 0.15: 30 then 10", ["XR1","MLU13","MLC2","MT2","MC1"], ["M30","@4","M10"], B+["isrc=0.15"])
