"""Phoque2 video demo (#124): the PC announces each step aloud, sets the Rigol, turns the motor, reads the scope. THE MOTOR TURNS (--go).

  python tools/phoque/demo.py --check            # motor off: scope found, set up, zero of the 3 channels; board, supply, encoder
  python tools/phoque/demo.py --go <outdir>      # the demo, ~2 min; needs the owner's typed go
  add --mock to rehearse without board, scope or voice

AMC1301 module in series, U on CH3, V on CH2, W on CH1, x1. 12 V, closed loop only (stored encoder zero, no alignment, no fixed vector).
Motor run before with phoque2_enc_fast at 12 V; run `session.py --vbus 12 --wiring module --vlim 30 --steps flash:phoque2_enc_fast,status,vbus`
first (the board reads its supply at start-up). Current target limit 2 A, tool stop 3.5 A, firmware cut 4 A, 30 s run timeout, heartbeat.
The motor loop runs in the main thread; the scope in another one, so that a scope failure never delays the heartbeat."""
import argparse, os, re, subprocess, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("--check", action="store_true"); p.add_argument("--go", metavar="OUTDIR"); p.add_argument("--mock", action="store_true"); p.add_argument("--sim", action="store_true", help="board = sim_board.py (real firmware on the PC), real time; no scope, no voice")
p.add_argument("--ip"); p.add_argument("--zeros", default=None, help="V, CH1,CH2,CH3 (else measured, motor off)")
a = p.parse_args(); FAST = a.mock and not a.sim; a.mock = a.mock or a.sim; PP, GAIN, VDIV, ISTOP, WMAX = 7, 0.41, 0.205, 3.5, 20.0
class Stop(Exception): pass
def log(*x): print(time.strftime("%H:%M:%S"), *x, flush=True)

# ---- scope ----
class FakeScope:
    f = 0.0
    def set(self, c): log("  scope", c)
    write = set
    def query(self, c): return "169 mock" if "IDN" in c else "9.9E37" if not self.f else str(self.f)
    def query_block(self, c): time.sleep(0 if FAST else 2.5); return b"PNG"
def find_scope():
    if a.mock: return FakeScope()
    from rigol_visa import RigolVisa
    ips = [a.ip] if a.ip else []
    if not ips:
        import pyvisa
        ips = [f"169.254.58.{k}" for k in (172, 173, 174, 171)]
        try: ips = [r.split("::")[1] for r in pyvisa.ResourceManager("@py").list_resources("TCPIP?*::INSTR")] + ips
        except Exception as e: log("  discovery:", e)
    for ip in dict.fromkeys(ips):
        try:
            sc = RigolVisa(ip, timeout=4); n = sc.query("*IDN?")
            if "RIGOL" in n.upper(): log(f"  scope {ip}: {n}"); return sc
        except Exception as e: log(f"  {ip}: {str(e)[:70]}")
    raise Stop("oscilloscope not found (switched on? network cable?)")
def scope_setup(sc):
    """3 channels on the same centre line, 0.5 A per division; returns the zero of each channel (motor off)"""
    from amc_scope import setup_channel, capture
    import numpy as np
    sc.set(":CHAN4:DISP OFF"); sc.set(":ACQ:TYPE NORM"); sc.set(":ACQ:MDEP AUTO"); sc.set(":TIM:MODE MAIN"); sc.set(":TIM:SCAL 0.01"); sc.write(":RUN"); z = []
    for ch in (1, 2, 3): setup_channel(sc, ch, VDIV, -1.644)
    time.sleep(0 if a.mock else 1.0)
    for ch in (1, 2, 3):
        v = 1.644 if a.mock else float(np.mean(capture(sc, ch, 2)[0]))
        if not 1.5 < v < 1.8: raise Stop(f"CH{ch}: {v:.3f} V at rest, 1.64 expected: module supply, cable or probe switch (x1)")
        z.append(v); sc.set(f":CHAN{ch}:OFFS {-v:g}")
    sc.set(":TRIG:MODE EDGE"); sc.set(":TRIG:EDG:SOUR CHAN3"); sc.set(":TRIG:EDG:SLOP POS"); sc.set(f":TRIG:EDG:LEV {z[2]:g}"); sc.set(":TRIG:SWE AUTO")
    log("  zeros [V] " + " ".join(f"{v:.4f}" for v in z)); return z
def shot(sc, name):
    if not a.go: return
    d = sc.query_block(":DISP:DATA? ON,OFF,PNG")
    with open(os.path.join(a.go, name + ".png"), "wb") as f: f.write(d)

# ---- board ----
class Board:
    def __init__(self):
        if a.sim:
            from sim_board import SimSerial
            self.s = SimSerial("phoque2_enc_fast", 12.0)
        elif a.mock:
            from mock_board import MockSerial
            self.s = MockSerial()
        else:
            import serial
            from serial.tools import list_ports
            c = [x.device for x in list_ports.comports() if x.serial_number == "207732684845"]
            if not c: raise Stop("Phoque2 not found on USB")
            self.s = serial.Serial(c[0], 115200, timeout=0.02)
    def cmd(self, *cs):
        for c in cs: self.s.write((c + "\n").encode()); time.sleep(0.06)
    def off(self): self.cmd("ME0", "ME0")
    def ask(self, c, until, timeout=2.0):
        self.s.reset_input_buffer(); self.cmd(c); t, end = "", time.time() + timeout
        while time.time() < end:
            t += self.s.read(4096).decode(errors="replace")
            m = re.search(until, t)
            if m: return m
            if "DISABLED" in t: raise Stop(re.search(r"MOTOR DISABLED[^\n]*", t)[0])
        raise Stop(f"no answer to {c}: {t[-100:]}")
    def current(self, on):
        m = self.ask("EI200", r"I (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) \d+ ([01])[^\n]*\n", 1.2)
        if on and m[5] != "1": raise Stop("motor disabled by the board")
        if float(m[4]) > ISTOP: raise Stop(f"current {m[4]} A")
        return float(m[4])
def board_check(b):
    b.off(); m = b.ask("E", r"nFAULT pin (\d) fault (\d)", 3)
    if (m[1], m[2]) != ("1", "0"): raise Stop("driver fault")
    m = b.ask("EC0.1", r"phase ([\d.]+) V vbus ([\d.]+)"); b.cmd("EC")
    if not 11.3 < float(m[2]) < 12.8 or abs(float(m[1]) / 0.1 / float(m[2]) - 1) > 0.01: raise Stop(f"bus read at start-up {m[2]} V, 12 expected (supply first, then restart)")
    b.ask("EM0.95,0.30", r"EM foc"); z = b.ask("EZ", r"zero el\. angle: ([\d.]+)\s+direction: (-?\d)", 5); b.cmd("D0.2493", "MLC2")
    log(f"  board OK, bus {m[2]} V, encoder zero {z[1]}, direction {z[2]}, rest current {b.current(False):.2f} A")

# (sentence before, time base [s/div], ((speed [rad/s], s), ...), sentence once it turns, name)
STEPS = [
    ("Première étape. Je fais tourner le moteur lentement, à deux radians par seconde.", 0.1, ((2, 9),), "Les trois courants sont décalés d'un tiers de période.", "1_2rads"),
    ("J'accélère, à cinq radians par seconde. Je règle la base de temps de l'oscilloscope en même temps.", 0.05, ((5, 7),), None, "2_5rads"),
    ("Maintenant, dix radians par seconde.", 0.02, ((5, 0.8), (10, 7)), None, "3_10rads"),
    ("Et vingt radians par seconde, soit environ trois tours par seconde.", 0.01, ((5, 0.8), (10, 0.8), (20, 8)), "Les sinusoïdes sont plus rapides, mais leur hauteur change peu : le moteur ne fait que vaincre ses frottements.", "4_20rads"),
    ("Dernière étape. J'inverse le sens de rotation en pleine marche.", 0.05, ((10, 5), (-10, 6)), "Le moteur est reparti dans l'autre sens.", "5_reverse"),
]
def main():
    say = Speaker(enabled=not a.mock)
    log("scope"); sc = find_scope(); z = [float(x) for x in a.zeros.split(",")] if a.zeros else None
    log("board"); b = Board()
    try:
        board_check(b)
        if a.check: scope_setup(sc); log("CHECK OK, motor off"); return
        os.makedirs(a.go, exist_ok=True)
        say("Bonjour. Je suis Claude. Depuis l'ordinateur, je pilote l'oscilloscope, la carte et le moteur.", wait=True)
        say("Je règle l'oscilloscope. Trois voies, une par fil du moteur, un demi ampère par carreau."); scope_setup(sc); shot(sc, "0_rest"); say("Le moteur est arrêté. Les trois lignes sont plates, il n'y a pas de courant.", wait=True)
        for before, tdiv, prof, during, name in STEPS:
            assert max(abs(v) for v, _ in prof) <= WMAX and sum(t for _, t in prof) < 20
            log(f"[{name}]"); sc.set(f":TIM:SCAL {tdiv:g}"); say(before, wait=True); res = {}
            def scope_job():
                try:
                    f = sc.query(":MEAS:ITEM? FREQ,CHAN3"); res["f"] = float(f); shot(sc, name)
                except Exception as e: res["err"] = str(e)[:80]
            b.cmd("ME0", "M0", "MC1", "MVP1", "MVI20", "XH1", "ME1"); peak = 0.0; th = None
            try:
                for k, (v, dt) in enumerate(prof):
                    b.cmd(f"M{v}"); end = time.time() + (0.3 if FAST else dt); last = k == len(prof) - 1; t0 = time.time()
                    if a.mock: FakeScope.f = abs(v) * PP / 6.2832
                    if last and during: say(during)
                    while time.time() < end:
                        peak = max(peak, b.current(True))
                        if last and th is None and (FAST or time.time() - t0 > max(2.0, 14 * tdiv)): th = threading.Thread(target=scope_job, daemon=True); th.start()
            finally: b.off(); b.cmd("M0", "XH0")
            if th: th.join(8)
            v = abs(prof[-1][0]); f = res.get("f", 0); log(f"  peak {peak:.2f} A, scope {f:.2f} Hz, {v * PP / 6.2832:.2f} Hz expected {res.get('err', '')}")
            if name == "4_20rads" and 20 < f < 25: say(f"L'oscilloscope mesure {str(round(f, 1)).replace('.', ' virgule ')} hertz. Le calcul donne 22 virgule 3. C'est cohérent.", wait=True)
        sc.set(":TIM:SCAL 0.02"); say("Terminé. Le moteur est arrêté. Merci d'avoir regardé.", wait=True); log("DEMO OK")
    except BaseException as e:
        b.off(); log("STOP:", e or type(e).__name__); say("Arrêt. Le moteur est coupé.", wait=True); sys.exit(1)
    finally: b.off(); b.cmd("M0", "XH0", "MLC3", "MVP0.5", "MVI10")
if __name__ == "__main__":
    if a.check == bool(a.go): sys.exit("--check or --go <outdir>")
    try: main()
    except Stop as e: log("STOP:", e); sys.exit(1)
