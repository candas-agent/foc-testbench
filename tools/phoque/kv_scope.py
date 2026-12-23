"""Phoque2 (#124) KV on the scope with the repo tools (bemf_capture.py, bemf_coast.py cef4285), motor UNPLUGGED, voice + 3 captures.
  python kv_scope.py <ch: 1 or 4> <pair name, or rest> <probe switch: 1 or 10> [vdiv]     Scope only, nothing sent to the board."""
import datetime, os, subprocess, sys, time
T = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, T)
from speech import Speaker
DRY = "--dry" in sys.argv; sys.argv = [x for x in sys.argv if x != "--dry"]
S = dict(go="Fais tourner le moteur maintenant, vitesse stable.", ok="Mesure prise, tu peux arrêter.", bad="Pas de signal, tu peux arrêter. Vérifie la sonde.")
say = Speaker(); say.prepare(list(S.values()))
if DRY: say = lambda *x, **k: None   # silent, motor still
if "--prepare" in sys.argv: sys.exit()
ch, name, probe = sys.argv[1:4]; assert probe in ("1", "10"); vdiv = sys.argv[4] if len(sys.argv) > 4 else "2"
import bemf_capture as bc
sc = bc.Scope("169.254.58.172"); sc.write(f":CHAN{ch}:PROB {probe}"); time.sleep(0.3); got = float(sc.query(f":CHAN{ch}:PROB?")); sc.close()
print("probe ratio", got); assert got == float(probe)
D = f"C:/Dev/data/{datetime.date.today().isoformat()}/phoque2_kv"; os.makedirs(D, exist_ok=True); files = []
if name == "rest":   # motor still: about 0 V expected
    r = subprocess.run([sys.executable, T + r"/bemf_capture.py", "--ip", "169.254.58.172", "--ch", ch, "--vdiv", vdiv, "--tdiv", "0.01", "--mdep", "30000", "--auto", "--out", f"{D}/rest.csv"], capture_output=True, text=True)
    print(r.stdout + r.stderr); sys.exit()
sc = bc.Scope("169.254.58.172"); sc.write(":TRIG:SWE AUTO"); sc.write(":RUN")
say(S["go"], wait=True); t0 = time.time(); v = 0
while not DRY and time.time() - t0 < 60:   # wait for the drill
    time.sleep(0.5); v = float(sc.query(f":MEAS:ITEM? VPP,CHAN{ch}"))
    if 1.5 < v < 1e6: break
print("Vpp", v, "after", round(time.time() - t0), "s"); sc.close(); time.sleep(4)   # up to speed
for k in range(5):   # --auto: the single shot read the STOP state before the scope was armed (0 points, 23/12)
    f = f"{D}/{name}_{time.strftime('%H%M%S')}.csv"
    r = subprocess.run([sys.executable, T + r"/bemf_capture.py", "--ip", "169.254.58.172", "--ch", ch, "--vdiv", vdiv, "--tdiv", "0.01", "--mdep", "30000", "--auto", "--out", f], capture_output=True, text=True)
    print(r.stdout + r.stderr, flush=True)
    if r.returncode:
        if os.path.exists(f): os.remove(f)
        continue
    files.append(f)
    if len(files) == 3: break
say(S["ok"] if len(files) == 3 else S["bad"], wait=True)
if files:
    cal = ["--no-cal"] if ch == "4" or probe == "1" else ["--cal-vdiv", vdiv]
    print(subprocess.run([sys.executable, T + r"/bemf_coast.py", "--csv", *files, "--wiring", "line", "--pp", "7", *cal, "--out", f"{D}/{name}"], capture_output=True, text=True).stdout)
