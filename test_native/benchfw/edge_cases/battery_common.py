import sys, os, subprocess, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common
IDEAL=[a for a in common.IDEAL if not a.startswith(('tsw', 'vbus=', 'Ld', 'Lq'))]  # motor values below
MOT={
 'hub':   dict(p="R=0.155 Ld=0.4e-3 Lq=0.4e-3 kv=17 pp=15 J=0.0058 tc=0.177 B=0.0029 vbus=26 fw_vsup=26 pwm=16000 dz=0.01 tsw=-0.625e-6 shunt=0.008 csgain=2.5 fw_align=0.8 fw_cbw=100 loop_us=219 loop_obs_us=286", lim=["MLC2","MLU4","MVP0.4","MVI1","MVF0.01"], sp=[2,10], amp=0.45, ang=3),
 'gimbal':dict(p="R=5 Ld=2e-3 Lq=2e-3 kv=100 pp=7 J=2e-5 tc=0.002 B=1e-5 vbus=12 fw_vsup=12 pwm=25000 dz=0.02 tsw=-0.8e-6 shunt=0.01 csgain=50 fw_align=3 fw_cbw=300 loop_us=219 loop_obs_us=286", lim=["MLC0.5","MLU6","MVP0.05","MVI0.5","MVF0.01"], sp=[5,50], amp=0.2, ang=3),
 'drone': dict(p="R=0.08 Ld=25e-6 Lq=25e-6 kv=900 pp=7 J=1e-5 tc=0.001 B=1e-6 vbus=12 fw_vsup=12 pwm=25000 dz=0.02 tsw=-0.8e-6 shunt=0.003 csgain=20 fw_align=0.5 fw_cbw=1000 loop_us=50 loop_obs_us=60", lim=["MLC10","MLU6","MVP0.02","MVI0.2","MVF0.005"], sp=[50,500], amp=2, ang=3),
}
SENS={'hall':'./simfw_sim-hall_dev32','encoder':'./simfw_sim-encoder_dev32','sensorless':'./simfw_sim-sensorless_dev32'}
SAFE=["XF0","XT0","XI0","XS0"]
def run(fw, mot, cmds, extra=()):
    tr=common.tracefile()
    if os.path.exists(tr): os.remove(tr)
    args=[fw]+IDEAL+MOT[mot]['p'].split()+list(extra)
    cm=["ME0","XR1"]+SAFE+MOT[mot]['lim']+cmds
    cm=[c.replace('TRACE','trace '+tr+' 1') for c in cm]
    p=subprocess.run(args,input="\n".join(cm+["ME0"])+"\n",capture_output=True,text=True,timeout=600)
    try: d=np.genfromtxt(tr,delimiter=',',names=True)
    except Exception: d=None
    return p.stdout,d
def row(tag,d,tgt=None,lim=None):
    t=d['t']-d['t'][0]; w=d['true_w']; ii=np.hypot(d['true_iq'],d['true_id']); late=t>t[-1]-1
    s=f"{tag:44} w end {w[late].mean():8.2f}"+(f" (tgt {tgt})" if tgt is not None else "")+f" sd {w[late].std():6.3f} min {w.min():8.2f} max {w.max():8.2f} | |i| max {ii.max():6.2f} end {ii[late].mean():5.2f}"
    flag=[]
    if tgt is not None and abs(w[late].mean()-tgt)>max(0.05*abs(tgt),0.2): flag.append("TRACK")
    if lim and ii.max()>1.5*lim: flag.append("I>1.5lim")
    print(s,' '.join(flag),flush=True)
