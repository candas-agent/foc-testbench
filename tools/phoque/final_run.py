"""#124 final sequence, one go: 24 V session, check, supply to 12 V, 12 V session, check. Any stop ends it, motor off (no way to 12 V when 24 V stops). python final_run.py <outdir> [--mock] [--only12] (--only12: 24 V already done, supply check then the 12 V part)"""
import subprocess, sys, os, re, time
T = r"C:\Dev\foc-testbench-124"; P = r"C:\Dev\foc-testbench\.venv\Scripts\python.exe"; FW = ".pio/cloud/51322793765"
out = sys.argv[1]; mock = "--mock" in sys.argv; os.makedirs(out, exist_ok=True)
def p(*x): print(time.strftime("%H:%M:%S"), *x, flush=True)
def say(t):
    p("VOIX:", t)
    if not mock: subprocess.run([P, "tools/speech.py", t], cwd=T, capture_output=True, timeout=90)
def session(name, v, steps, env=None):
    log = os.path.join(out, name + ".log"); e = dict(os.environ, **(env or {}))
    if mock: e.setdefault("MOCK_VBUS", str(v))
    r = subprocess.run([P, "-X", "utf8", "-u", "tools/phoque/session.py", log, "--vbus", str(v), "--wiring", "direct", "--vlim", "30", "--steps", steps, "--fw", FW] + (["--umax", "1.5"] if v == 24 else [])
                       + (["--mock"] if mock else []), cwd=T, env=e, capture_output=True, text=True, encoding="utf-8", errors="replace")
    t = open(log, encoding="utf-8", errors="replace").read() if os.path.isfile(log) else ""; i = t.rfind("session ["); t = t[max(i, 0):]
    m = re.search(r"STOP: ([^\n]*)", t); stop = m[1] if m else (None if "results: " in t and r.returncode == 0 else "tool error: " + (r.stderr or r.stdout)[-300:])
    p(name, "STOP " + stop if stop else "ok"); return log, stop
def check(log):
    r = subprocess.run([P, "-X", "utf8", "tools/phoque/session_check.py", log], cwd=T, capture_output=True, text=True, encoding="utf-8", errors="replace"); p("\n" + r.stdout + r.stderr[-300:]); return r.returncode == 0
def end(ok, t): say(t); p("SUITE", "FINIE" if ok else "ARRETEE"); sys.exit(0 if ok else 1)
only12 = "--only12" in sys.argv; ok24 = True; stop = None
if not only12: log, stop = session("final_24v", 24, "final", dict(x.split("=") for x in os.environ.get("T24", "").split()))
if not only12: ok24 = check(log)
if stop: end(False, "La séance s'est arrêtée. Le moteur est coupé. Coupe l'alimentation et regarde le message.")
if not only12: say("La séance à vingt-quatre volts est terminée. Le moteur est coupé. Règle l'alimentation à douze volts, sans toucher aux fils.")
bad = int(os.environ.get("TWAIT", 0)); t0 = time.time()
while True:   # flash + supply check only: no current. Wrong supply = not set yet, tried again
    if not mock: time.sleep(20)
    _, s = session("supply_12v", 12, "flash:phoque2_enc_fast,status,vbus", {"MOCK_VBUS": "24"} if mock and bad > 0 else None); bad -= 1
    if not s: break
    if not re.search(r"supply value|instead of|EM refused", s): end(False, "Un contrôle a échoué. Le moteur est coupé. Regarde le message.")
    if time.time() - t0 > 900: end(False, "Je n'ai pas vu les douze volts. Le moteur est coupé. La séance est arrêtée.")
    say("Je ne vois pas encore douze volts. Règle l'alimentation à douze volts.")
say("Douze volts, c'est bon. Ne touche plus à l'alimentation. La séance à douze volts commence.")
log, stop = session("final_12v", 12, "final", dict(x.split("=") for x in os.environ.get("T12", "").split())); ok12 = check(log)
if stop: end(False, "La séance à douze volts s'est arrêtée. Le moteur est coupé. Regarde le message.")
end(True, "Les mesures sont terminées. Le moteur est coupé. " + ("Tout est complet." if ok24 and ok12 else "Il manque des mesures. Reste au banc et regarde le message."))
