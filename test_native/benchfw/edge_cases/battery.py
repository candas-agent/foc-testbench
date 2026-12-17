import sys; import os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from battery_common import *
mots=sys.argv[1].split(','); sens=sys.argv[2].split(',')
for m in mots:
  M=MOT[m]; lim=float(M['lim'][0][3:])
  for s in sens:
    fw=SENS[s]; print(f"=== {m} / {s}",flush=True)
    for v in M['sp']:
      for sg in (1,-1):
        for tq,lab in (("MT2","foc"),("MT0","volt"),("MT1","dc")):
          out,d=run(fw,m,[tq,"MC1",f"M{sg*v}","ME1","@2","TRACE","@2","trace off"])
          row(f"{s} vel {lab} {sg*v}",d,sg*v,lim) if d is not None else print("no trace")
    for tq,lab in (("MT2","foc"),("MT0","volt")):
      out,d=run(fw,m,[tq,"MC1",f"M{M['sp'][1]}","ME1","@2","TRACE","@0.5","ME0","@0.1","ME1","@2","trace off"])
      row(f"{s} {lab} re-enable at {M['sp'][1]}",d,M['sp'][1],lim)
      out,d=run(fw,m,[tq,"MC1",f"M{M['sp'][1]}","ME1","@2","TRACE","@0.5",f"M{-M['sp'][1]}","@3","trace off"])
      row(f"{s} {lab} reverse {M['sp'][1]}",d,-M['sp'][1],lim)
    out,d=run(fw,m,["MT2","MLV5","MC2",f"M{M['ang']}","ME1","TRACE","@3",f"M{-M['ang']}","@3","trace off"])
    th=np.unwrap(d['true_angle'])/float(M['p'].split('pp=')[1].split()[0]); t=d['t']-d['t'][0]
    print(f"{s+' angle foc +/-'+str(M['ang']):44} travel {th[(t>2.5)&(t<3)].mean()-th[t>5.5].mean():7.3f} (exp {2*M['ang']}) |i| max {np.hypot(d['true_iq'],d['true_id']).max():.2f}",flush=True)
