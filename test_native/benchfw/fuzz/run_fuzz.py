"""Random command sequences (XR1, 30 steps of 0.2-0.8 s) on the simulated builds with a 0.5 ms trace; checks with
the true state of the model: no current while disabled, |Uq|, |Ud| <= voltage limit, true current <= current limit
in dc / foc current (closed loop), angle mode speed <= velocity limit.  python3 run_fuzz.py [seeds] [encoder,hall,sensorless]
"""
import random, subprocess, re, sys, os, math
import numpy as np
from concurrent.futures import ThreadPoolExecutor
B=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'simfw_sim-') 
import tempfile; DIR=tempfile.mkdtemp(); os.makedirs(DIR,exist_ok=True)
def action(r, st):
    k=r.choices(['MT','MC','MLU','MLC','MLV','ME','M','MCD'],[2,3,1,1,1,2,4,0.5])[0]
    if k=='MT': return f'MT{r.choice([0,1,2,2,3])}'
    if k=='MC': return f'MC{r.choice([0,1,1,2,2,3,4,5])}'
    if k=='MLU': return f'MLU{r.choice([0.5,1,2,3])}'
    if k=='MLC': return f'MLC{r.choice([0.3,0.5,1,1.5])}'
    if k=='MLV': return f'MLV{r.choice([1,2,5])}'
    if k=='ME': return f'ME{r.choice([0,1,1])}'
    if k=='MCD': return f'MCD{r.choice([0,0,3,10])}'
    mc=st['mc']
    if mc in (2,4,5): return f'M{r.choice([-6,-2,0,2,6,20])}'
    if mc in (1,3): return f'M{r.choice([-8,-3,0,3,8])}'
    return f'M{r.choice([-2,-0.5,0,0.5,2])}'
def run(args):
    build, seed = args
    r=random.Random(seed); st={'mc':3}
    f=f'{DIR}/{build}_{seed}.csv'
    script=['XR1','XT0' ,f'trace {f} 0.5','MLU1','MLC1','MLV2']
    for _ in range(30):
        a=action(r,st)
        if a.startswith('MC') and not a.startswith('MCD'): st['mc']=int(a[2:])
        script += [a, f'@{r.choice([0.2,0.4,0.8])}']
    script += ['ME0','@0.3','trace off']
    p=subprocess.run([B+build],input='\n'.join(script)+'\n',capture_output=True,text=True)
    ev=[]
    for l in p.stdout.splitlines():
        m=re.match(r'\[\s*([0-9.]+)\]\s*> (\S+)',l)
        if m and not m.group(2).startswith(('@','trace')): ev.append((float(m.group(1)),m.group(2)))
    faults=[l for l in p.stdout.splitlines() if 'DISABLED' in l]
    x=np.loadtxt(f,delimiter=',',skiprows=1); os.remove(f)
    return build,seed,ev,x,faults
def check(build,seed,ev,x,faults):
    # replay the state from the commands (XR1: plain library behaviour)
    st=dict(mt=0,mc=3,U=1,C=1,V=2,en=0,tg=0)
    issues=[]
    t=x[:,0]; en=x[:,1]; fault=x[:,2]; uq=x[:,8]; ud=x[:,9]; tiq=x[:,17]; tid=x[:,16]; tw=x[:,18]; tia=x[:,14]; tib=x[:,15]
    hist=[]
    for k,(t0,c) in enumerate(ev):
        hist.append(c)
        if c.startswith('MT'): st['mt']=int(c[2:])
        elif c.startswith('MC') and not c.startswith('MCD'): st['mc']=int(c[2:])
        elif c.startswith('MLU'): st['U']=float(c[3:])
        elif c.startswith('MLC'): st['C']=float(c[3:])
        elif c.startswith('MLV'): st['V']=float(c[3:])
        elif c.startswith('ME'): st['en']=int(c[2:])
        t1 = ev[k+1][0] if k+1<len(ev) else t[-1]
        w=(t>=t0+0.1)&(t<t1)&(fault==0)
        if w.sum()<20: continue
        h=' '.join(hist[-8:])
        if st['en']==0:
            if np.max(np.abs(tia[w]))>0.05 or np.max(np.abs(tib[w]))>0.05: issues.append(f'current while disabled {np.max(np.abs(tia[w])):.2f} A | {h}')
            continue
        u=np.maximum(np.abs(uq[w]),np.abs(ud[w]))
        if np.max(u)>st['U']*1.001+1e-3: issues.append(f"Uq or Ud {np.max(u):.3f} > MLU {st['U']} (mt{st['mt']} mc{st['mc']}) | {h}")
        if st['mt'] in (1,2) and st['mc'] not in (3,4):
            lim=st['C']
            m=np.max(np.abs(tiq[w])) if st['mt']==2 else np.max(np.hypot(tiq[w],tid[w]))
            # true current, noise filtered by the plant: allow the voltage limit to be the binding one
            if m>lim*1.25+0.25: issues.append(f"true iq {m:.2f} A > MLC {lim} (mt{st['mt']} mc{st['mc']}) | {h}")
        if st['mc']==2 and np.max(np.abs(tw[w]))>st['V']*1.3+0.5: issues.append(f"angle mode |w| {np.max(np.abs(tw[w])):.2f} > MLV {st['V']} | {h}")
    return issues
seeds=int(sys.argv[1]) if len(sys.argv)>1 else 20
builds=sys.argv[2].split(',') if len(sys.argv)>2 else ['encoder']
kinds={}
with ThreadPoolExecutor(4) as ex:
    for build,seed,ev,x,faults in ex.map(run,[(b,s) for b in builds for s in range(seeds)]):
        iss=check(build,seed,ev,x,faults)
        for i in iss:
            k=re.sub(r'\d+(\.\d+)?','#',i.split('|')[0])
            kinds.setdefault(k,[]).append((build,seed,i))
for k,v in kinds.items():
    print(f'{len(v):3d}x {k}'); [print('      ',b,s,i[:260]) for b,s,i in v[:3]]
