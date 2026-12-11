# Builds out/script.json for rec.js from the narration durations (out/dur.json, tts.py): one caption and the page
# actions per narration line. This one: hall sensors (HallSensor, SmoothingSensor), then dead time in voltage mode.
import json
d=json.load(open('out/dur.json'))
caps=["<b>SimpleFOC</b> · GD32 hoverboard board model · plain <b>HallSensor</b> · velocity 5 rad/s, load 0.3 N·m.",
 "HallSensor: the angle changes only at a hall edge (every 60° electrical) → current vector fixed in the stator over a sector:<br>phase current (teal) almost flat, then a step with a spike at each edge.",
 "Slowed down 20×. Red tick: angle used by FOC (should sit on N). It stays frozen while the rotor sweeps 60°:<br>angle error −30° … +30°.",
 "<b>SmoothingSensor</b> (Arduino-FOC-drivers): at each edge, hall angle − 30° (= the edge);<br>then + filtered speed × time since the edge, at most 60°. The tick follows the rotor.",
 "Real time: no more steps or spikes. Torque per amp ∝ cos(angle error): without smoothing,<br>up to 13 % lower at the end of each sector.",
 "<b>Dead time</b> · voltage mode 1 V, no load. One PWM period of the 3 half-bridges.<br>Both MOSFETs of a leg off for 1.6 µs between switchings: no short of the bus.",
 "Dead time: a body diode carries the current, chosen by the current direction → the phase stays at the bus or at 0 V<br>longer than commanded: ~0.5 V lost per period, always against the current.",
 "At 1 V the wheel barely turns.",
 "<b>Dead-time compensation proposed for SimpleFOC (not in the library yet).</b> Calibration: DC voltage on the d axis at several<br>currents, both directions; fit U = R·I + U0; compensation = ¾ U0 (≈ 0.5 V here).",
 "With compensation: each phase voltage + ~0.5 V in the direction of its current.",
 "Same 1 V command: the wheel turns ~4× faster.",
 "Current mode: the current loop already corrects most of this error (smaller gain).<br>The virtual bench runs plain SimpleFOC (smoothing, no dead-time compensation)."]
subs=["HallSensor alone",None,None,"SmoothingSensor",None,"dead time · voltage mode 1 V",None,None,"dead-time compensation (proposed)",None,None,None]
spd=lambda v:f"document.querySelector('#spds [data-s=\"{v}\"]').click()"
vol=lambda v:f"(()=>{{const e=document.getElementById('vol');e.value={v};e.dispatchEvent(new Event('input'))}})()"
fz="document.getElementById('hbfz').click()"
lay=lambda c:f"(()=>{{const r=document.getElementById('rec');r.classList.remove('b','c');{('r.classList.add(\"'+c+'\");') if c else ''}window.dispatchEvent(new Event('resize'))}})()"
noia="(()=>{const i=document.querySelector('#ssig input[data-s=\"ia\"]');if(i.checked)i.click()})()"
logv=lambda tag:f"console.log('LOGTAIL {tag} vel', document.getElementById('sv_w').textContent)"
steps=[];t=0.5;starts=[]
for i,dd in enumerate(d):
    st={"t":round(t,2),"cap":caps[i]}
    if subs[i]: st["sub"]=subs[i]
    js=[];cmd=[]
    if i==0: cmd=["ME1"]
    if i==2: js=[spd(0.05),vol(0)]
    if i==3: cmd=["ME0","ST0","ME1"]
    if i==4: js=[spd(1),vol(0.5)]
    if i==5: cmd=["ME0","MT0","MC0","M1","ME1"]; js=[lay('b'),"setLoad(0)",noia,"document.querySelector('#swins [data-w=\"30\"]').click()"]
    if i==6: js=[fz]
    if i==7: js=[lay('c'),logv('before'),"document.getElementById('sall').click()"]
    if i==8: js=[fz]; cmd=["ME0","DC1.5"]
    if i==9: js=[lay('b'),fz]
    if i==10: js=[lay('c'),logv('after'),"document.getElementById('sall').click()"]
    if cmd: st["cmd"]=cmd
    if js: st["js"]=";".join(js)
    starts.append(t); steps.append(st)
    if i in (6,7,9,10): steps.append({"t":round(t+dd-1,2),"shot":f"z{i}.png"})
    if i==8: steps.append({"t":round(t+dd-12,2),"cmd":["ME1"]})
    t+=dd+0.8
steps.append({"t":round(t,2),"cmd":["ME0"]})
steps.append({"t":round(t+0.3,2),"js":"console.log('LOGTAIL', (document.getElementById('log').textContent.match(/Measured compensation.*|hall mode: \\d/g)||[]).join(' | '))"})
steps.sort(key=lambda s:s["t"])
json.dump({"hash":"hallraw&tl=0.3","fw":"simfw_sim-hall-dt.js","title":"SimpleFOC · hall sensors and dead time","signals":["ia","w"],"window":"1 s","setup":["MC1","M5"],"steps":steps},open('out/script.json','w'))
json.dump(starts,open('out/starts.json','w')); print([round(x,1) for x in starts], round(t,1))
