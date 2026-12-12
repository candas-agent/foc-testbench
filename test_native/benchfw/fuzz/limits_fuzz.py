"""Random MT / MC / MLU / MLC / MLV / ME / M sequences in plain SimpleFOC mode (XR1) on the simulated encoder build;
after each command the controller limits are read back (MLU MLC MLV MVL MAL MQL MDL MT MC) and checked:
current PIDs = voltage limit, velocity PID = voltage or current limit by torque mode, angle P = velocity limit
(or the torque limit in angle_nocascade).   python3 limits_fuzz.py [seeds]
"""
import os, random, subprocess, re, sys
F=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'simfw_sim-encoder')
Q=['MLU','MLC','MLV','MVL','MAL','MQL','MDL','MT','MC']
TQ={'volt':0,'dc curr':1,'foc curr':2,'estim curr':3}
MCN={'torque':0,'vel':1,'angle':2,'vel open':3,'angle open':4,'angle nocascade':5}
def action(r):
    k=r.choice(['MT','MC','MLU','MLC','MLV','ME','M','@'])
    if k=='MT': return f'MT{r.randint(0,3)}'
    if k=='MC': return f'MC{r.randint(0,5)}'
    if k=='MLU': return f'MLU{r.choice([0.5,1,2,3,4])}'
    if k=='MLC': return f'MLC{r.choice([0.3,0.5,1,1.5,2])}'
    if k=='MLV': return f'MLV{r.choice([1,2,5,10])}'
    if k=='ME': return f'ME{r.randint(0,1)}'
    if k=='M': return f'M{r.choice([0,0.3,1,-1,2])}'
    return '@0.05'
def run(seed, n=25):
    r=random.Random(seed); acts=[action(r) for _ in range(n)]
    script=['XR1','MLU1','MLC1']
    for a in acts: script += [a] + Q
    out=subprocess.run([F],input='\n'.join(script+['ME0'])+'\n',capture_output=True,text=True).stdout
    # pair echoes with responses
    lines=[re.sub(r'^\[\s*[0-9.]+\]\s*','',l) for l in out.splitlines()]
    resp={}; seq=[]; cur=None
    for l in lines:
        if l.startswith('> '): cur=l[2:]; seq.append([cur,[]])
        elif seq: seq[-1][1].append(l)
    # walk
    i=0; issues=[]; state=None
    for idx,(c,rs) in enumerate(seq):
        if c in Q: continue
        if idx+1>=len(seq) or seq[idx+1][0]!=Q[0]: continue
        # following Q queries
        vals={}
        for q,(c2,r2) in zip(Q, seq[idx+1:idx+1+len(Q)]):
            assert c2==q,(c2,q)
            t=' '.join(r2) if q not in ('MT','MC') else next((l for l in r2 if 'Torque' in l or 'Motion' in l), ' '.join(r2))
            m=re.search(r':\s*([-0-9.na]+)\s*$',t) if q not in ('MT','MC') else None
            vals[q]= float(m.group(1)) if m else t.split(': ',1)[-1].strip() if ':' in t else t
        if not vals: continue
        U,C,V=vals['MLU'],vals['MLC'],vals['MLV']; tq=TQ.get(vals['MT'].replace('Torque: ',''),None); mc=MCN.get(vals['MC'].replace('Motion:',''),None)
        exp_vel = U if tq==0 else C
        exp_ang = (U if tq==0 else C) if mc==5 else abs(V)
        prob=[]
        if abs(vals['MQL']-U)>1e-3 or abs(vals['MDL']-U)>1e-3: prob.append(f"current PID limits {vals['MQL']}/{vals['MDL']} != MLU {U}")
        if abs(vals['MVL']-exp_vel)>1e-3: prob.append(f"PID vel limit {vals['MVL']} != {exp_vel} (torque {vals['MT']})")
        if abs(vals['MAL']-exp_ang)>1e-3: prob.append(f"P angle limit {vals['MAL']} != {exp_ang} (motion {vals['MC']})")
        if prob: issues.append((idx, c, prob, [s[0] for s in seq[:idx+1] if s[0] not in Q][-6:]))
    return issues
found={}
for seed in range(int(sys.argv[1]) if len(sys.argv)>1 else 40):
    for idx,c,prob,hist in run(seed):
        key=tuple(sorted(p.split(' (')[0].split(' !=')[0] for p in prob))
        if key not in found: found[key]=(seed,c,prob,hist); print('seed',seed,'after',hist,'->',prob)
print('distinct issue kinds:',len(found))
