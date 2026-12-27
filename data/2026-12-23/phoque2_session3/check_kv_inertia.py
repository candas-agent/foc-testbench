import numpy as np
import os; B=os.path.join(os.path.dirname(os.path.abspath(__file__)),"phoque2_session3.log.")
rd=lambda n:np.loadtxt(B+n+".csv",delimiter=",")
PP=7;psi=2.675e-3;kt=1.5*PP*psi
print("KV: speed, Uq, Iq, sd iq, then KV from the single point for R=0.03 / 0.095, missing voltage at the scope psi (R .03)")
for n in("kv_fwd","kv_rev"):
    d=rd(n)
    for j in range(3):
        k=(d[:,0]>d[0,0]+5*j+1.5)&(d[:,0]<d[0,0]+5*j+4.9)&(d[:,5]>0)
        w=np.polyfit(d[k,0],d[k,1],1)[0];u=d[k,3].mean();i=d[k,2].mean();v=np.gradient(d[k,1],d[k,0])
        K=[60/(2*np.pi*3**.5*PP*(u-r*i)/(w*PP)) for r in(.03,.095)]
        print(f"{w:+6.2f} {u:+.4f} {i:+.3f} sd_i {d[k,2].std():.2f} sd_v {v.std():.2f}  KV {K[0]:.0f} {K[1]:.0f}  missing {(u-psi*PP*w-.03*i)*1e3:+.0f} mV")
print("inertia per run: momentum balance, end of drive -> |w| 5 rad/s in the coast (several cogging periods)")
Js=[];Ts=[]
for n in("fwd","rev"):
    for r in range(6):
        d=rd(f"inertia_{n}{r}");t=d[:,0]-d[0,0];x=d[:,1]*(1 if n=="fwd" else -1);iq=d[:,2]*(1 if n=="fwd" else -1);en=d[:,5]>0
        v=np.full(len(t),0.);h=4;v[h:-h]=(x[2*h:]-x[:-2*h])/(t[2*h:]-t[:-2*h])
        e=np.flatnonzero(en)[-1]; c=np.flatnonzero((np.arange(len(t))>e+h)&(v<5))[0]
        # coast: v against t; drive: int kt iq
        a=slice(e+h,c); pc=np.polyfit(t[a],v[a],1); q=np.r_[0,np.cumsum((iq[1:]+iq[:-1])/2*np.diff(t))]
        s=np.flatnonzero(v[:e]>5)[0]; vs,ve=np.polyval(np.polyfit(t[s:e-h],v[s:e-h],3),[t[s],t[e-h]])
        dq=q[e-h]-q[s];dt=t[e-h]-t[s];dec=-pc[0];J=kt*dq/((ve-vs)+dec*dt);Js.append(J);Ts.append(J*dec)
        print(n,r,f"drive {vs:.1f}->{ve:.1f} in {dt*1e3:.0f} ms, iq mean {dq/dt:.2f} A, coast dec {dec:.0f} rad/s2 over {np.degrees(x[c]-x[e]):.0f} deg -> J {J:.3g} Tc {J*dec*1e3:.1f} mN.m = {J*dec/kt:.2f} A")
print("J mean %.3g sd %.2g ; Tc %.4f sd %.4f"%(np.mean(Js),np.std(Js,ddof=1),np.mean(Ts),np.std(Ts,ddof=1)))
