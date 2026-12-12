# Hall sensors: interrupts (SP0) vs polling (SP1) in the native simulator, HallSensor alone (ST5) and SmoothingSensor
# (ST0), velocity mode at 5 / 10 / 20 rad/s, load 0.1 N.m, gd32 + wheel presets. Angle error (firmware electrical angle
# - true), velocity error (shaft_velocity - true, LPF on / MVF0 raw), true speed ripple. Run from a scratch folder.
#   python3 hall_poll.py [esc1]   (esc1: the page's B-G431B-ESC1 preset, 12 V, model loop 60 us, 5 / 10 / 15 rad/s)
import subprocess, csv, math, statistics as S, sys
import os
B=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'simfw_sim-hall_dev')  # EXTRA_DEFS=-DBENCH_NO_DEADTIME OBJTAG=dev ./build.sh <foc-dev> <drv-dev> sim-hall
P='J=0.004 tc=0.12 B=0.003 hoff=-2 hea=-1.1 heb=-1.7 hec=2.3 hda=1.9 hdb=6.5 hdc=-7.4 rds_sense=1 loop_jit=0.01 tl=0.1'.split()
ESC1='rds_sense=0 rds=0.005 vbus=12 fw_vsup=12 pwm=25000 dz=0.02 shunt=0.003 csgain=9.142857 csn=3 tsw=-0.43e-6 coss=2e-9 noise=0.04 adc_off_shift=0 cbus=100e-6 loop_us=60 loop_obs_us=80 fw_align=0.5 fw_cbw=300 fw_csdrv=0'.split()
esc1='esc1' in sys.argv[1:]
if esc1: P=ESC1+[x for x in P if not x.startswith('rds_sense')]
def run(sens, poll, w, raw):
    s=f"XR1\nMLU12\nXT0\nXS0\nXI0\nST{sens}\nSP{poll}\n{'MVF0' if raw else ''}\nMT2\nMC1\nM{w}\nME1\n@4\ntrace t.csv 0.1\n@2\ntrace off\nquit\n"
    open('s.txt','w').write(s)
    subprocess.run([B,'script=s.txt',*P],capture_output=True)
    r=list(csv.DictReader(open('t.csv')))
    e=[(float(x['angle'])-float(x['true_angle'])+math.pi)%(2*math.pi)-math.pi for x in r]
    e=[math.degrees(v) for v in e]
    ve=[float(x['velocity'])-float(x['true_w']) for x in r]
    tw=[float(x['true_w']) for x in r]
    return dict(mean=S.mean(e), rms=math.sqrt(S.mean([v*v for v in e])), mx=max(abs(v) for v in e), verr=math.sqrt(S.mean([v*v for v in ve])), wm=S.mean(tw), wsd=S.pstdev(tw))
print('sensor  mode   w   | ang err mean / rms / max [deg el] | vel err rms filt / raw [rad/s] | true w mean / sd')
for sens,name in ((5,'Hall'),(0,'Smooth')):
  for w in ((5,10,15) if esc1 else (5,10,20)):
    for poll in (0,1):
      a=run(sens,poll,w,False); b=run(sens,poll,w,True)
      print(f"{name:7s} {'poll' if poll else 'int ':5s} {w:3d}  | {a['mean']:6.1f} {a['rms']:6.1f} {a['mx']:6.1f} | {a['verr']:6.2f} {b['verr']:6.2f} | {a['wm']:6.2f} {a['wsd']:5.2f}", flush=True)
