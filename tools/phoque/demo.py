"""Phoque2 video demo (#124): the PC announces each step aloud, sets the Rigol, turns the motor, reads the scope. THE MOTOR TURNS (--go).

  python tools/phoque/demo.py --check            # motor off: scope found, set up, zero of the 3 channels; board, supply, encoder
  python tools/phoque/demo.py --go <outdir>      # the demo, ~30 s; needs the owner's typed go
  add --mock to rehearse without board, scope or voice

AMC1301 module in series, U on CH3, V on CH2, W on CH1, x1. 12 V, closed loop only (stored encoder zero, no alignment, no fixed vector).
Motor run before with phoque2_enc_fast at 12 V; run `session.py --vbus 12 --wiring module --vlim 30 --steps flash:phoque2_enc_fast,status,vbus`
first (the board reads its supply at start-up). Current target limit 2 A, tool stop 3.5 A, firmware cut 4 A, 30 s run timeout, heartbeat.
The motor loop runs in the main thread; the scope in another one, so that a scope failure never delays the heartbeat."""
import argparse, os, re, subprocess, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
from speech import Speaker
p = argparse.ArgumentParser(); p.add_argument("--check", action="store_true"); p.add_argument("--go", metavar="OUTDIR"); p.add_argument("--mock", action="store_true"); p.add_argument("--sim", action="store_true", help="board = sim_board.py (real firmware on the PC), real time; no scope, no voice")
p.add_argument("--en", action="store_true", help="spoken in English"); p.add_argument("--ip"); p.add_argument("--zeros", default=None, help="V, CH1,CH2,CH3 (else measured, motor off)")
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
    sc.set(":CHAN4:DISP OFF"); sc.set(":ACQ:TYPE HRES"); sc.set(":ACQ:MDEP AUTO"); sc.set(":TIM:MODE MAIN"); sc.set(":TIM:OFFS 0"); sc.set(":TIM:SCAL 0.01"); sc.write(":RUN"); z = []
    for ch in (1, 2, 3): setup_channel(sc, ch, VDIV, -1.644)
    time.sleep(0 if a.mock else 1.0)
    for ch in (1, 2, 3):
        for k in range(5):   # the first screen read after a setting can still hold the old one (1.07 V read once, 23/12)
            d = np.full(9, 1.644) if a.mock else capture(sc, ch, 1)[0]; v = float(np.mean(d))
            if 1.5 < v < 1.8: break
            time.sleep(0.5)
        if np.std(d) / GAIN > 0.2: raise Stop(f"CH{ch}: {np.std(d) / GAIN:.2f} A of noise at rest, cable or ground contact")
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

# one run, ~22 s with the motor on (run timeout 30 s): (sentence, speed at the end [rad/s], ramp [s], plateau [s], scope actions: (s after the
# start of the step, commands)). The actions run in the scope thread: they never wait for the motor loop, nor it for them
Z = [1.644] * 3   # zero of CH1..CH3 [V], measured by scope_setup
def vdiv(v):   # the Rigol moves the offset (and the trigger level) with V/div: both set again each time
    return [x for c in (3, 2, 1) for x in (f":CHAN{c}:SCAL {v:g}", f":CHAN{c}:OFFS {-Z[c - 1]:g}")] + [f":TRIG:EDG:LEV {Z[2]:g}"]
RUN = [("Voici une phase. J'ajoute les deux autres.", 5, 0.4, 5.1, ((2.6, [":CHAN2:DISP ON"]), (3.6, [":CHAN1:DISP ON"]))),
       ("Dix radians par seconde. Je zoome.", 10, 0.4, 5.1, ((3.0, [":TIM:SCAL 0.02"]),)),
       ("Vingt. J'agrandis les courbes.", 20, 0.6, 5.4, ((2.0, lambda: vdiv(VDIV)), (4.2, [":MEAS:ITEM FREQ,CHAN3"]))),
       ("J'inverse le sens.", -20, 2.0, 3.5, ((3.6, [":TIM:SCAL 0.01"]),))]
EN = {"Voici une phase. J'ajoute les deux autres.": "Here is one phase. I add the other two.",
      "Dix radians par seconde. Je zoome.": "Ten radians per second. I zoom in.",
      "Vingt. J'agrandis les courbes.": "Twenty. I make the curves bigger.",
      "J'inverse le sens.": "Now I reverse the direction.",
      "Bonjour, je suis Claude. Je démarre le moteur.": "Hello, I'm Claude. I'm testing Simple F O C on this motor. Let's start.",
      "Arrêt. Merci !": "Stop. Thank you!"}   # the other sentences are for the person at the bench: always in French
def main():
    fr = Speaker(enabled=not a.mock); en = Speaker(enabled=not a.mock, culture="en-US")
    def say(text, wait=False):
        if a.en and text in EN: en(EN[text], wait=wait)
        else: fr(text, wait=wait)
    log("scope"); sc = find_scope(); z = [float(x) for x in a.zeros.split(",")] if a.zeros else None
    log("board"); b = Board()
    try:
        board_check(b)
        if a.check: scope_setup(sc); log("CHECK OK, motor off"); return
        os.makedirs(a.go, exist_ok=True); assert max(abs(x[1]) for x in RUN) <= WMAX and sum(x[2] + x[3] for x in RUN) < 24
        Z[:] = scope_setup(sc)
        sc.set(":MEAS:CLE ALL"); sc.set(":TIM:SCAL 0.05"); sc.set(":CHAN1:DISP OFF"); sc.set(":CHAN2:DISP OFF")
        for c in vdiv(GAIN): sc.set(c)   # 1 A per division at first
        b.current(False); say("C'est bon, tu peux filmer.", wait=True); time.sleep(0 if FAST else 5)   # time to start the camera (owner)
        t00 = time.time(); say("Bonjour, je suis Claude. Je démarre le moteur.", wait=True)
        plan, t = [], 0.0
        for _, _, ramp, hold, acts in RUN: plan += [(t + d, c) for d, c in acts]; t += ramp + hold
        b.cmd("ME0", "M0", "MC1", "MVP1", "MVI20", "XH1", "ME1"); v0, t_on = 0.0, time.time(); done = threading.Event()
        def scope_job():
            for d, cs in plan:
                if done.wait(max(0.0, d - (time.time() - t_on))): return
                cs = cs() if callable(cs) else cs
                for c in cs:
                    try: sc.write(c); time.sleep(0 if FAST else 0.05)   # no read-back while filming: after a :MEAS:ITEM the next
                    except Exception as e: log(f"  scope {c}: {str(e)[:80]}")   # :SYST:ERR? timed out twice (23/12)
        th = threading.Thread(target=scope_job, daemon=True); th.start()
        try:
            for text, v, ramp, hold, _ in RUN:
                say(text); t0, peak = time.time(), 0.0
                while (t := time.time() - t0) < ramp + hold:
                    if t < ramp + 0.3: b.cmd(f"M{v0 + (v - v0) * min(1.0, t / ramp):.1f}")
                    peak = max(peak, b.current(True))
                log(f"  {v:+d} rad/s: peak {peak:.2f} A"); v0 = v
        finally: b.off(); b.cmd("M0", "XH0"); done.set()
        log(f"  motor on {time.time() - t_on:.1f} s"); th.join(5)
        say("Arrêt. Merci !", wait=True); log(f"DEMO OK, {time.time() - t00:.0f} s"); 
        try: shot(sc, "end")
        except Exception as e: log("  screenshot:", e)
    except BaseException as e:
        b.off(); log("STOP:", e or type(e).__name__); say("Arrêt. Le moteur est coupé.", wait=True); sys.exit(1)
    finally: b.off(); b.cmd("M0", "XH0", "MLC3", "MVP0.5", "MVI10")
if __name__ == "__main__":
    if a.check == bool(a.go): sys.exit("--check or --go <outdir>")
    try: main()
    except Stop as e: log("STOP:", e); sys.exit(1)
