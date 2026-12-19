"""Group the anomalies of fuzz_campaign.py output by check, sensor, motor and the last event before them (any earlier hall fault first).
  python3 edge_cases/fuzz_summary.py out.jsonl   (from test_native/benchfw)"""
import json, collections, re, sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fuzz_campaign import draw
rows=[json.loads(l) for l in open(sys.argv[1])]
def cls(seed, t):
    mot,sens,p,lim,vmax,steps=draw(seed); tt=0; prior=[]
    for c,tag,d in steps:
        if tt>t: break
        prior.append(tag); tt+=d+sum(float(x[1:]) for x in c if x.startswith('@'))
    if any(x.startswith('hall') for x in prior): return 'hall fault before'
    recent=[x for x in prior[-2:]]
    for k in ('pause','reenable','vbus','load','mt ','mc '):
        if any(x.startswith(k) for x in recent): return k.strip()
    return 'target only'
c=collections.Counter(); ex={}; runs_with=collections.Counter()
for r in rows:
    seen=set()
    for a in r['an']:
        k=(a[0],r['sens'],r['mot'],cls(r['seed'],a[2]))
        if k in seen: continue
        seen.add(k); c[k]+=1; ex.setdefault(k,(r['seed'],a[3]))
print(len(rows),'runs;', sum(1 for r in rows if r['an']),'with anomalies; counts = runs')
for k,v in sorted(c.items(), key=lambda x:(x[0][3],-x[1])): print(f"{v:4} {k[0]:9} {k[1]:10} {k[2]:7} {k[3]:18} ex seed {ex[k][0]} {ex[k][1]}")
