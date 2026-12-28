"""Phoque2 (#124) THE MOTOR TURNS: one bench session as ONE named sequence (one go line, CLAUDE.md 2026-12-22).
Each step starts only if the previous one succeeded; any failed step, board protection (overcurrent 4 A, overspeed,
wrong direction, heartbeat, 30 s run timeout, DRV8323 fault) or tool limit (3.8 A, --vmax) stops the sequence with ME0.

Steps (--steps, in this order):
  status    DRV8323 without fault, board temperature, bus voltage (nothing moves)
  phasecal  back-EMF dividers (U PA0, V PA1, W PA3) calibrated: the 3 phases at the same duty 10..90 % (EC, no current,
            motor disabled), divider reading against duty x Vbus -> gain / offset per phase
  adcnoise  current sense offsets (start-up calibration, EO) and noise, motor disabled (nothing moves): phase currents logged (EN) with the transistors off,
            then with the 3 phases at 50 % duty (EC0.5, no current: PWM running as in a run); sd in mA and in ADC steps
  vbus      fixed supply value of the firmware, its voltage ceiling and the bus read at start-up match --vbus (nothing moves)
  hold      0.01 V ramp on phase U to 2 A (cut running): the voltage DC2 may hold the rotor with; needed at 24 V
  vstep     (after hold) voltage steps between the 0.8 A and 2 A points, rotor held: L / R from the phase currents
  cstep     current loop step 0 -> 1.5 A (EJ, 50 ms) each way, logged at 50 us
  wstep     speed steps 5, 20, 8, 25 rad/s each way, current limited to 2 A
  zero      EZ: encoder zero / direction stored in the firmware (nothing moves); `align` instead runs EA (BLOCKING:
            the protections do not run, ~5 s at ALIGN_VOLTAGE)
  deadtime  DC2: library dead-time calibration at 2 A (BLOCKING, ~6 s, rotor held at ALIGN_VOLTAGE first); the measured
            compensation stays on for the next steps
  deadtime_div  dead time from the dividers (after phasecal): static vectors 0.1..0.6 V (open loop, compensation 0),
            each phase's measured voltage against the commanded one (EU) as a function of its current
  rotate    2 rad/s each way, velocity PI P1 / I20 (reference for `verify`)
  kv        closed loop 3, 5, 7, 9 rad/s each way: fit Uq = U0 sign + R Iq + psi we -> KV, Kt = 1.5 pp psi
  inertia   EJ: torque step (--ej-amps) until --ej-vmax, then transistors off (coast), each way, logged by the board:
            fit J dw/dt = Kt iq - Tc sign(w) -> J, Tc
  cogging   one turn each way at --cog-speed (1 rad/s), iq against the mechanical angle: cogging profile (mean of the
            two ways) and friction (half difference), 360-bin profile saved for the simulator
  tune      velocity PI from J and Kt: P = J wc / Kt, I = P wc / 4, wc = 2 pi --fc (capped at the tested P2 / I40)
  verify    2 rad/s each way with the tuned PI, speed ripple against `rotate`
Designer's code (env phoque2_designer*, src/phoque2cs: his Phoque2 current sense unchanged, no motor object):
  dstatus   Vbus (his formula / bench gain), temperature (his table / both NTC topologies), nFAULT, his offsets
  dnoise    his current reads with the transistors off and at 50 % equal duty (no current): sd per phase in ADC steps
  dvectors  static vector U, V, W at --dvec volts for 1 s each (MOTOR CURRENT, the bell moves to the vector): the two other
            phases should read -I/2 each and the sum 0 (W sampled right after V on ADC2: crosstalk shows here)
  flash:<env>  restart into DFU (EB), flash <--fw>/<env>/firmware.bin (gh run download layout), reopen the port. Part of
            the named sequence: the go line names the firmwares.
--steps full: the measurements most useful to the simulator first (in case the session is cut short):
            flash:phoque2_enc,status,zero,deadtime,rotate,kv,inertia,cogging,tune,verify,adcnoise,phasecal,deadtime_div,
            then the designer firmwares (dstatus,dnoise,dvectors each), back to phoque2_enc, and `bemf` with --drill.
--prepare-voice (with --kokoro only): compute the sentences beforehand, nothing sent to the board. Default voice: Windows.
--mock: a simulated board (mock_board.py) instead of the COM port, to rehearse a sequence (no flash, no voice).
  bemf      (not in the default list, motor disabled, no go needed) KV from the back-EMF: the person turns the bell with a
            drill, the board logs the dividers and the encoder (EV); line-line amplitude against the encoder angle
Results: printed, appended to <log>, raw board logs saved as <log>.<step>.csv. Spoken: step names and pass / fail only
(sentences prepared before the motor starts; the numbers are in the thread). --dry: the motor is never enabled
(no voice). The board log (EL / ED / EJ) needs the firmware of PR 44 from 22/12 (board_phoque2.cpp)."""
import argparse, os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np

PP, CPR = 7, 4096
p = argparse.ArgumentParser()
p.add_argument("log"); p.add_argument("--port", default="auto", help="auto: the Phoque2 by its USB serial number "
               "(as dfu_cycle.py), whatever hub or COM number; it can change after a flash")
p.add_argument("--steps", default="status,adcnoise,phasecal,zero,deadtime,deadtime_div,rotate,kv,inertia,tune,verify")
p.add_argument("--speeds", default=None, help="KV plateaus [rad/s]; default 3,5,7,9 (--vlim 9) or 10,20,30 (--vlim 30)"); p.add_argument("--hold", type=float, default=5.0)
p.add_argument("--ej-amps", type=float, default=None); p.add_argument("--ej-ms", type=int, default=None)
p.add_argument("--ej-repeat", type=int, default=6, help="EJ runs each way (each moves ~25 deg, about one cogging step: averaged over several start angles)")
p.add_argument("--ej-vmax", type=float, default=None); p.add_argument("--ej-period", type=int, default=None)
p.add_argument("--fc", type=float, default=10.0, help="velocity loop bandwidth [Hz] for `tune`")
p.add_argument("--rdiv-logs", type=int, default=12, help="EW logs averaged per rdiv point")
p.add_argument("--rdiv-imax", type=float, default=2.5, help="rdiv tool stop [A]")
p.add_argument("--vlim", type=float, default=9.0, help="highest speed allowed [rad/s]: 9 with phoque2_enc, 30 with phoque2_enc_fast (VELOCITY_LIMIT 30, cut 40)")
p.add_argument("--vmax", type=float, default=None); p.add_argument("--imax", type=float, default=3.8)
p.add_argument("--dry", action="store_true"); p.add_argument("--no-voice", action="store_true")
p.add_argument("--dvec", type=float, default=0.45, help="static vector voltage of `dvectors` [V], <= 0.6")
p.add_argument("--fw", default=".pio/cloud", help="folder of the downloaded builds: <fw>/<env>/firmware.bin")
p.add_argument("--mock", action="store_true")
p.add_argument("--sim", default=None, metavar="ENV", help="the real bench firmware on the PC against the motor model "
               "(sim_board.py, test_native/benchfw simfw_phoque2*): ENV = the env flashed at the start; a flash step restarts it "
               "with its env. Nothing goes to a board; no voice")
p.add_argument("--sim-vbus", type=float, default=12.0, help="--sim: bus voltage of the model (the lab supply) [V]")
p.add_argument("--kokoro", action="store_true", help="Kokoro voice (BENCH_VOICE=kokoro, also for dfu_cycle.py); "
               "default: the Windows voice, nothing to prepare before the start")
p.add_argument("--drill", action="store_true", help="--steps full ends with `bemf`: the person turns the bell with a drill")
p.add_argument("--cog-speed", type=float, default=1.0, help="`cogging`: speed [rad/s], one turn and a bit each way")
p.add_argument("--umax", type=float, default=None, help="session voltage maximum named in the go line [V] (<= 1.0); "
               "default: the plan's closed-loop voltage + 0.15 V")
p.add_argument("--ustep", type=float, default=0.05, help="voltage step when a step fails for lack of voltage [V]")
p.add_argument("--prepare-voice", action="store_true", help="only compute the spoken sentences (Kokoro, ~20 s each "
               "the first time) and exit: run it before the go, nothing is sent to the board")
p.add_argument("--wiring", choices=["direct", "module"], default="direct", help="module: the AMC1301 module in series, as for all the "
               "static vectors of motor2.json; direct: less resistance, fixed-voltage steps refused")
p.add_argument("--vbus", type=float, default=12.0, help="supply voltage named in the go line [V], 9-30. The firmware (every "
               "Phoque2 env since 23/12) reads the bus at start-up and scales its voltages by it; this tool computes every voltage from "
               "it and motor2.json (measured at 12 V: the dead-time part scales with the bus). Flash with the supply ON")
p.add_argument("--plan-only", action="store_true", help="print the computed voltages and the go question, then exit")
a = p.parse_args()
if a.vmax is None: a.vmax = a.vlim + 3   # tool overspeed stop
# Owner 23/12: plan from the start the speed that gives the precision (KV read 220 at 10 rad/s, 281-290 at 30, scope 294;
# J over several turns). With phoque2_enc_fast (--vlim 30) the defaults are those of the 23/12 fast session.
FAST = a.vlim >= 30
for k, slow, fast in (("speeds", "3,5,7,9", "10,20,30"), ("ej_amps", 2.0, 1.5), ("ej_ms", 400, 1000),
                      ("ej_vmax", 8.0, 25.0), ("ej_period", 250, 800)):
    if getattr(a, k) is None: setattr(a, k, fast if FAST else slow)
if a.kokoro: os.environ["BENCH_VOICE"] = "kokoro"   # before speech is imported; inherited by dfu_cycle.py
DEFAULT = p.get_default("steps")
VB = a.vbus
if not 9 <= VB <= 30: sys.exit("--vbus: 9 to 30 V (firmware BENCH_SUPPLY_MIN / MAX)")
KB = VB / 12.0     # motor2.json dead-time values were measured at 12 V; the dead-time loss is a fraction of the bus
HIGH = VB > 18     # firmware EM ceiling 1.5 V above 18 V (owner's OK at 24 V, 23/12), 1.0 V below
if a.steps == "final":   # last bench session (#124): everything the motor + board model is checked against, same list at 12 and 24 V
    a.steps = ("flash:phoque2_enc_fast,status,vbus,phasecal,outputs,zero,hold,deadtime,vstep,qstep,cstep,rotate,kv,wstep,"
               "inertia,cogging,tune,verify,adcnoise,deadtime_div")
if a.steps == "full" and HIGH:   # no designer firmware here: his fixed vectors would need a new ramp
    a.steps = "flash:phoque2_enc_fast,status,vbus,phasecal,zero,hold,deadtime,rotate,kv,inertia,cogging,tune,verify,adcnoise,deadtime_div"
if a.steps == "full":   # most useful for the simulator first, in case the session is cut short
    a.steps = ("flash:phoque2_enc,status,zero,deadtime,rotate,kv,inertia,cogging,tune,verify,adcnoise,phasecal,deadtime_div,"
               "flash:phoque2_designer,dstatus,dnoise,dvectors,flash:phoque2_designer_smp24,dstatus,dnoise,dvectors,"
               "flash:phoque2_enc" + (",bemf" if a.drill else ""))
STEPS = a.steps.split(",")
if any(s_ in ("flash:phoque2_enc_24v",) for s_ in STEPS): sys.exit("phoque2_enc_24v removed 23/12: phoque2_enc_fast reads the supply")
if HIGH:
    if a.wiring != "direct" or not FAST: sys.exit(f"--vbus {VB:g}: only with --wiring direct --vlim 30")
    if any(s_.startswith("flash:") and s_ != "flash:phoque2_enc_fast" for s_ in STEPS): sys.exit(f"--vbus {VB:g}: only phoque2_enc_fast may be flashed")
    if any(s_ in ("align", "rdiv", "dvectors") for s_ in STEPS): sys.exit(f"--vbus {VB:g}: no align, rdiv or dvectors")
    if "vbus" not in STEPS or any(STEPS.index(s_) < STEPS.index("vbus") for s_ in STEPS if s_ in ("hold", "vstep", "qstep", "cstep", "wstep", "deadtime", "deadtime_div", "rotate", "kv", "kvrun", "inertia", "cogging", "verify")):
        sys.exit("`vbus` must run before any step with current")
    if "deadtime" in STEPS and ("hold" not in STEPS or STEPS.index("hold") > STEPS.index("deadtime")): sys.exit("`hold` before `deadtime`")
# 23/12: 0.45 V tripped the 4 A cut without the module. Voltages without it: line measured by rdiv. `align` (EA) stays refused there: it
# sweeps the angle, no cut runs, and between two phase axes the same voltage gives about twice the current; use `zero`.
FIXED_V = [s_ for s_ in STEPS if s_ == "align"]
if a.wiring == "direct" and FIXED_V: sys.exit(f"refused without the module (--wiring module if it is in series): {', '.join(FIXED_V)}")
if a.sim: a.no_voice = True
if a.mock:   # rehearsal: no voice, a virtual clock (the waits of the real bench cost nothing)
    a.no_voice = True; _clk = [time.time()]
    def _sleep(x): _clk[0] += x
    def _time(): _clk[0] += 0.002; return _clk[0]
    time.sleep, time.time = _sleep, _time
assert 0 < a.dvec <= 0.6

# ---- plan: voltages computed from the measured motor + board (tools/phoque/motor2.json), not by trial and error ----
# Alignment: the static-vector line seen by the board (dead time + board resistance) at the alignment current.
# Closed loop: back-EMF at the top speed + board resistance x current limit + dead time (whether the compensation
# is on or not), rounded up to 0.05 V. R = the LCR value (0.030 Ohm; the 0.095 printed by the library dead-time
# routine is not a motor value, its characterisation routines are known wrong, #110); psi from the scope back-EMF (KV 294, 23/12).
# The current stays limited by the current loop (CURRENT_LIMIT 3 A) and the 4 A cut; a missing volt is the safety net's job.
import json
M = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "motor2.json"), encoding="utf-8"))
if a.wiring == "direct": M.update(M["direct"])   # static-vector line without the module
CUR_LIMIT, CUT = 3.0, 4.0
# dead-time values of motor2.json (12 V) scaled by the bus; at 24 V the closed-loop plan takes 10 % more (the first 24 V
# ramp of 23/12 gave 0.02 A at 0.72 V: more than twice the 12 V threshold is possible); `deadtime` measures it
M["deadtime_comp_V"] *= KB * (1.1 if HIGH else 1.0)
if a.wiring == "direct": M["vector_u0_V"] *= KB
CEIL = 1.5 if HIGH else 1.0   # firmware ceiling PHOQUE_SESSION_MAX_V (1.0 V up to 18 V, 1.5 V above)
# hold ramp: from 0.59 x the phase-axis threshold to 1.34 x (12 V: 0.20 -> 0.45 V; 24 V: 0.40 -> 0.90 V)
HOLD_U0, HOLD_UMAX, HOLD_I = round(0.59 * M["vector_u0_V"], 2), min(round(1.34 * M["vector_u0_V"], 2), CEIL), (0.8, 1.3, 2.0)
# 23/12 Candas: a 24 V ramp that gives no current must be understood at 24 V, not left for 12 V. No current on any of the
# 4 axes at HOLD_UMAX: the 4 axes are ramped again, same 0.01 V steps, same 2.5 A stop and 4 A cut, up to HOLD_UMAX2
# (1.8 x the threshold: 24 V 1.20 V, 12 V 0.60 V), commanded and measured phase voltages logged on the way
HOLD_UMAX2 = min(round(1.8 * M["vector_u0_V"], 2), CEIL)
up = lambda u: float(np.ceil(u / 0.05 - 1e-9) * 0.05)
w_top = max([float(x) for x in a.speeds.split(",")] + [a.ej_vmax])
PLAN = dict(
    align=(float(np.floor((M["vector_u0_V"] + M["vector_r_ohm"] * M["align_current_A"]) / 0.01 + 1e-9) * 0.01) if a.wiring == "direct"   # 0.01 V = 0.3 A
           else up(M["vector_u0_V"] + M["vector_r_ohm"] * M["align_current_A"])),
    foc=up(M["psi_Wb"] * M["pp"] * w_top + M["r_lcr_ohm"] * CUR_LIMIT + M["deadtime_comp_V"]),
    vec=up(M["vector_u0_V"] + M["vector_r_ohm"] * 1.0))   # designer vectors: ~1 A
if a.dvec != p.get_default("dvec"): PLAN["vec"] = a.dvec
UMAX = a.umax if a.umax is not None else min(CEIL, PLAN["foc"] + 0.15)
assert 0 < UMAX <= CEIL and max(PLAN.values()) <= UMAX, (PLAN, UMAX)
# Without the current loop (alignment: not stoppable by the cut; designer vectors) a voltage is a current: never above
# the one that gives CUR_LIMIT on the static-vector line. Only the closed-loop voltage (current loop + cut) may go up to UMAX.
down = lambda u: float(np.floor(u / 0.05 + 1e-9) * 0.05)
KMAX = dict(align=down(M["vector_u0_V"] + M["vector_r_ohm"] * CUR_LIMIT), vec=down(M["vector_u0_V"] + M["vector_r_ohm"] * CUR_LIMIT),
            foc=UMAX)
assert PLAN["align"] <= KMAX["align"] and PLAN["vec"] <= KMAX["vec"], (PLAN, KMAX)
U = dict(PLAN)   # voltages in use (raised by the safety net)
GO = (f"alignement {PLAN['align']:.2f} V (~{M['align_current_A']:.1f} A, au plus {KMAX['align']:.2f} V), "
      f"boucle fermée {PLAN['foc']:.2f} V (jusqu'à {w_top:g} rad/s à {CUR_LIMIT:g} A), vecteurs du code concepteur "
      f"{PLAN['vec']:.2f} V (~1 A, au plus {KMAX['vec']:.2f} V), courant max {CUR_LIMIT:g} A, coupure {CUT:g} A ; si une étape "
      f"manque de tension : +{a.ustep:.2f} V par essai, boucle fermée au plus {UMAX:.2f} V")
if "hold" in STEPS:
    GO = (f"{VB:g} V ; montée surveillée de {HOLD_U0:.2f} V à {HOLD_UMAX:.2f} V, puis si aucun courant jusqu'à {HOLD_UMAX2:.2f} V au plus, jusqu'à 2 A, arrêt {a.rdiv_imax} A ; blocage du temps mort à la tension "
          f"mesurée pour 1.3 A ; boucle fermée {PLAN['foc']:.2f} V, au plus {UMAX:.2f} V, {w_top:g} rad/s ; courant max {CUR_LIMIT:g} A, coupure {CUT:g} A")
if not a.sim:   # also with --mock / --plan-only: a rehearsal must not pass on a build that is not there (23/12)
    _miss = [f for f in (os.path.join(a.fw or ".", x.split(":")[1], "firmware.bin") for x in STEPS if x.startswith("flash:")) if not os.path.isfile(f)]
    if _miss: sys.exit("missing firmware (wrong --fw?): " + ", ".join(_miss))
if a.plan_only:
    print("plan:", ", ".join(f"{k} {v:.2f} V" for k, v in PLAN.items()), f"| max {UMAX:.2f} V"); print("go:", GO); sys.exit(0)
SPEEDS = [float(x) for x in a.speeds.split(",")]
assert a.vlim in (9.0, 30.0) and max(SPEEDS) <= a.vlim and a.hold * len(SPEEDS) < 26 and 0 < abs(a.ej_amps) <= 3 and a.ej_vmax <= a.vlim and a.ej_ms <= 1000
NAMES = dict(status="Vérification de la carte.", zero="Zéro de l'encodeur.", align="Alignement de l'encodeur, le moteur bouge.",
             deadtime="Mesure du temps mort, le moteur va bouger un peu.", rotate="Rotation lente dans les deux sens.",
             kv="Mesure du KV, le moteur va tourner de plus en plus vite.", inertia="Mesure de l'inertie, lancers et roues libres.",
             tune="Calcul du réglage de vitesse.", adcnoise="Mesure du bruit de mesure du courant, le moteur ne bouge pas.", phasecal="Calibration des mesures de tension de phase, le moteur ne bouge pas.",
             deadtime_div="Temps mort mesuré par les tensions de phase, le moteur bouge un peu.",
             vbus="Vérification de la tension d'alimentation, le moteur ne bouge pas.",
             outputs="Test de chaque sortie seule, sans courant dans le moteur.",
             vstep="Petits échelons de tension, moteur bloqué.",
             cstep="Échelons de courant, le moteur part par à-coups.",
             wstep="Changements brusques de vitesse, dans les deux sens.",
             hold="Montée lente du courant, le moteur bouge d'un cran.",
             qstep="Petits sauts d'angle de la tension, moteur bloqué.",
             kvrun="Tensions de phase réelles en rotation, le moteur va tourner de plus en plus vite.",
             rdiv="Mesure de la résistance par les tensions de phase, le moteur bouge d'un cran.",
             dstatus="Vérification de la carte, code du concepteur.",
             dnoise="Bruit de mesure du courant, code du concepteur, le moteur ne bouge pas.",
             dvectors="Courant fixe sur chaque phase, code du concepteur, le moteur bouge un peu.",
             cogging="Profil de couple sur un tour, rotation très lente dans les deux sens.",
             bemf="Fais tourner la cloche à la perceuse, maintenant, pendant quinze secondes.", verify="Rotation lente avec le nouveau réglage.")
FWNAME = dict(phoque2_designer="Flash du firmware du concepteur.",
              phoque2_designer_smp24="Flash du firmware du concepteur, avec l'échantillonnage long.",
              phoque2_enc="Flash du firmware du banc.")
for s_ in STEPS:
    if s_.startswith("flash:"): NAMES[s_] = FWNAME.get(s_[6:], "Flash d'un autre firmware.")
def fr(v): return f"{v:.2f}".replace(".", ",")
LEVELS = [round(x, 2) for x in np.arange(min(PLAN.values()), UMAX + 1e-6, a.ustep)] + [round(UMAX, 2)]
RAISE = {v: f"Tension insuffisante, je passe à {fr(v)} volt et je recommence l'étape." for v in sorted(set(LEVELS))}
RAISE[None] = "Tension insuffisante, j'augmente un peu et je recommence l'étape."
S = dict(ok="Étape réussie.", bad="Étape ratée, séquence arrêtée, moteur coupé.", end="Séquence terminée, moteur coupé.",
         start="Début de la séquence.")
if a.dry or a.no_voice:
    say = lambda *x, **k: None
else:
    from speech import Speaker
    say = Speaker(); say.prepare([NAMES[s] for s in STEPS] + list(S.values()) + list(RAISE.values()))
    if a.prepare_voice: print("voice ready"); sys.exit(0)
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()

class Stop(RuntimeError): pass
class NeedVolt(Stop):
    """the step failed for lack of voltage: kind = align, foc (closed loop / calibration) or vec (designer vectors)"""
    def __init__(self, kind, why): super().__init__(f"{why} (lack of voltage: {kind} {U[kind]:.2f} V)"); self.kind = kind

PHOQUE_SERIAL = "207732684845"   # USB serial number of the Phoque2 (dfu_cycle.py SERIAL_NR)

def phoque_port():
    """COM port of the Phoque2 among the boards plugged in (ESC1 / F103 ST-Links are other devices)"""
    from serial.tools import list_ports
    for q in list_ports.comports():
        if q.vid == 0x0483 and q.pid == 0x5740 and q.serial_number == PHOQUE_SERIAL: return q.device
    import serial; raise serial.SerialException("Phoque2 (USB serial 207732684845) not found")

class Tee:
    """serial port that also keeps every exchange, raw, in <log>.serial.txt (#124, owner 23/12: keep as much data as possible).
    '>' = sent. A write error of the file never stops the session"""
    def __init__(self, s): self.s = s
    def note(self, t):
        try:
            with open(f"{a.log}.serial.txt", "a", encoding="utf-8", newline="") as f: f.write(t)
        except OSError: pass
    def write(self, b): r = self.s.write(b); self.note(f"\n{time.perf_counter():.3f} > {b.decode(errors='replace').strip()}\n"); return r
    def read(self, n):
        r = self.s.read(n)
        if r: self.note(r.decode(errors="replace").replace("\r", ""))
        return r
    def __getattr__(self, k): return getattr(self.s, k)

class Board:
    def __init__(self, port):
        self.port = port; self.open()
    def open(self):
        self.open_port(); self.s = Tee(self.s)
    def open_port(self):
        if a.sim:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            from sim_board import SimSerial
            self.s = SimSerial(FW[0] if FW[0] != "?" else a.sim, a.sim_vbus); return
        if a.mock:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            from mock_board import MockSerial
            fw = getattr(getattr(self, "s", None), "fw", "phoque2_enc"); self.s = MockSerial(); self.s.fw = fw; return
        import serial
        end = time.time() + 20
        while True:
            try: self.s = serial.Serial(phoque_port() if self.port == "auto" else self.port, 115200, timeout=0.02); return
            except serial.SerialException:
                if time.time() > end: raise Stop(f"{self.port} not back")
                time.sleep(0.5)
    def cmd(self, *cs):
        for c in cs: self.s.write((c + "\n").encode()); time.sleep(0.06)
    def off(self): self.cmd("ME0", "ME0")
    def read(self, until, timeout, fail=r"MOTOR DISABLED|ALIGNMENT FAILED|Calibration failed|refused"):
        """text until the regex `until` (or `fail`, or the timeout)"""
        t, end = "", time.time() + timeout
        while time.time() < end:
            t += self.s.read(4096).decode(errors="replace")
            if re.search(fail, t): raise Stop(t.strip().splitlines()[-1])
            if re.search(until, t): return t
        raise Stop(f"no answer ({until}) in {timeout} s: {t.strip()[-200:]}")
    def ask(self, c, until, timeout=2.0):
        self.s.reset_input_buffer(); self.cmd(c); return self.read(until, timeout)
    def dump(self):
        """board log (ED) -> array t_s, pos_rad, a, b, c, en (a, b, c: iq A, uq V, target for EL / EJ). pos_rad in the motor's
        direction (encoder direction of EA / EZ). The log stays in the board: a dump cut short over USB (seen 23/12, half
        of it, cause not reproduced; a normal one takes 0.1 s) is asked again, after 1.2 s: with the motor on (kvrun, deadtime_div) a longer
        silence is a lost heartbeat (2 s) and stops the session"""
        for k in range(8):
            try:
                t = self.ask("ED", r"EL_END", 1.2)
                rows = [l.split(",") for l in t.split("EL_BEGIN")[1].split("EL_END")[0].strip().splitlines()[1:]]
                d = np.array(rows, dtype=float)
                if len(d) and d.shape[1] != 6: raise ValueError("columns")
                break
            except (Stop, ValueError, IndexError) as e:
                if k == 7 or re.search(r"MOTOR DISABLED|refused", str(e)): raise Stop(f"board log not read: {str(e)[:120]}")
                out(f"  board log incomplete, asked again ({k + 1})")
        if not len(d): raise Stop("empty board log")
        return np.c_[d[:, 0] * 1e-6, R.get("dir", 1) * d[:, 1] * 2 * np.pi / CPR, d[:, 2:5] * 1e-3, d[:, 5]]
    def watch(self, hold):
        """keeps the heartbeat, checks the enabled flag and the peak current every 0.4 s for `hold` s"""
        end, peak, buf = time.time() + hold, 0.0, ""
        while time.time() < end:
            self.s.write(b"EI300\n"); t0 = time.time()
            while time.time() - t0 < 0.4:
                buf += self.s.read(4096).decode(errors="replace")
                if "DISABLED" in buf: raise Stop(re.search(r"MOTOR DISABLED[^\n]*", buf)[0])
                for m in re.finditer(r"I (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+) \d+ ([01])", buf):
                    peak = max(peak, float(m[4]))
                    if peak > a.imax: raise Stop(f"current {peak:.2f} A")
                    if not a.dry and m[5] == "0": raise Stop("motor disabled by the board")
                buf = buf[buf.rfind("\n") + 1:]
        return peak

def speed(d, w_s=0.02):
    """speed [rad/s] from the encoder positions, central difference over ~w_s"""
    t, x = d[:, 0], d[:, 1]; dt = np.median(np.diff(t)); k = max(1, int(round(w_s / dt / 2)))
    v = np.full(len(t), np.nan); v[k:-k] = (x[2 * k:] - x[:-2 * k]) / (t[2 * k:] - t[:-2 * k]); return v

R = dict()   # results shared between the steps
R["kt"] = 1.5 * PP * M["psi_Wb"]   # Kt from the scope flux (motor2.json), not from the board KV fit

def drive(b, name, targets, hold, period_us, gains, log="EL"):
    """closed loop velocity, plateaus `targets` [rad/s] of `hold` s each, board log -> data (log "EK": Ud in the
    target column)"""
    b.cmd("ME0", "M0", "MC1", f"MVP{gains[0]}", f"MVI{gains[1]}", f"{log}{period_us}", "XH1")
    if not a.dry: b.cmd("ME1")
    peak = 0.0
    try:
        for v in targets: b.cmd(f"M{v}"); peak = max(peak, b.watch(hold))
    finally: b.off(); b.cmd("M0", "XH0")
    d = b.dump(); np.savetxt(f"{a.log}.{name}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,iq_A,uq_V," + ("ud_V" if log == "EK" else "target") + ",en")
    return d, peak

def ripple(name, d, peak, target=None):
    v = speed(d); k = (d[:, 0] > d[0, 0] + 1.5) & ~np.isnan(v); v, t = v[k], d[k, 0]
    if target is not None and not a.dry and abs(v.mean()) < 0.7 * abs(target):
        uq = np.mean(abs(d[k, 3]))
        if uq > 0.9 * U["foc"]: raise NeedVolt("foc", f"{name}: {v.mean():+.2f} rad/s for {target:+g}, Uq {uq:.3f} V at the limit")
        raise Stop(f"{name}: {v.mean():+.2f} rad/s for {target:+g} (Uq {uq:.3f} V, not at the voltage limit)")
    if target is not None and not a.dry and v.mean() * target < 0: raise Stop(f"{name}: turns the wrong way")
    turns = abs(d[k, 1][-1] - d[k, 1][0]) / (2 * np.pi)
    out(f"  {name}: mean {v.mean():+.2f} rad/s, sd {v.std():.2f}, min {v.min():+.2f}, max {v.max():+.2f}, "
        f"stopped {100 * np.mean(abs(v) < 0.2):.0f} %, {turns:.1f} turns, peak {peak:.2f} A")
    return v.std()

def step_status(b):
    t = b.ask("E", r"NTC low side[^\n]*\n", 3)
    if not re.search(r"fault 0", t): raise Stop("DRV8323 fault: " + t)
    m = re.search(r"NTC high side (-?[\d.]+) C", t); temp = float(m[1]) if m else float("nan")
    out(f"  DRV8323 OK, board {temp:.1f} C")
    if not temp < 60: raise Stop(f"board temperature {temp}")

def got_zero(t):
    out("  " + t.strip().replace("\n", " | ")[-300:]); R["dir"] = int(re.findall(r"direction: (-?\d)", t)[-1])

def step_zero(b): got_zero(b.ask("EZ", r"direction: -?\d", 5))
def step_align(b):
    try: got_zero(b.ask("EA", r"direction: -?\d", 30))
    except NeedVolt: raise
    except Stop as e:
        if re.search(r"ALIGNMENT FAILED|notice movement", str(e)): raise NeedVolt("align", str(e))
        raise

def step_vbus(b):
    """the firmware's fixed supply value (EC prints duty x SUPPLY_VOLTAGE), its ceiling and the bus read at start-up all match --vbus"""
    t = b.ask(f"EM{U['foc']:.2f},0.30", r"max [\d.]+\s", 2); mx = float(re.search(r"max ([\d.]+)", t)[1])
    t = b.ask("EC0.1", r"EC duty[^\n]*\n", 2); b.cmd("EC"); m = re.search(r"phase ([\d.]+) V vbus ([\d.]+)", t)
    sup, vb = float(m[1]) / 0.1, float(m[2])
    out(f"  firmware supply value {sup:.1f} V, session ceiling {mx:.2f} V, bus read at start-up {vb:.2f} V")
    if abs(sup / vb - 1) > 0.01 or abs(mx - CEIL) > 0.01: raise Stop(f"firmware supply value {sup:.1f} V / ceiling {mx:.2f} V: not the generic firmware (bus read at start-up) or wrong ceiling")
    if abs(vb / a.vbus - 1) > 0.06: raise Stop(f"bus {vb:.2f} V instead of {a.vbus} V")

def ol_angle(b):
    """present shaft angle, moved by whole electrical turns to 1 rad or more: same electrical angle, so the same axis"""
    t = b.ask("MMG6", r"angle: (-?[\d.]+)[^\n]*\n", 2); x = float(re.search(r"angle: (-?[\d.]+)", t)[1]); turn = 2 * np.pi / PP
    return x + max(0, np.ceil((1.0 - x) / turn)) * turn

def ol_start(b, m, mlv=1):
    """open-loop angle mode, voltage mode, at angle m [rad] (> 0), motor disabled at the end. In open loop the library gives the
    angle to _sin() without normalizing it, and a negative float converted to unsigned is 0 on the Cortex-M4 (it wraps on a PC):
    sin = cos = 0, the 3 phases at the same voltage (#124, 23/12: no current at 24 V, shaft angle -4.33 rad). The open-loop
    angle starts at the sensor angle, so it is brought to m at 0 V, fast, before any voltage is asked"""
    if m <= 0.1: raise Stop(f"open-loop angle {m:.3f} rad: must be positive")
    b.cmd("ME0", "XH1", "MC4", "MT0", "D0", "MLV50", "DB0", f"M{m:.4f}")
    if not a.dry: b.cmd("ME1")
    try: b.watch(0.8)
    finally: b.off()
    x = float(re.search(r"angle: (-?[\d.]+)", b.ask("MMG6", r"angle: (-?[\d.]+)[^\n]*\n", 2))[1])
    if abs(x - m) > 0.01 and not a.dry: raise Stop(f"open-loop angle {x:.3f} rad for {m:.3f}")
    b.cmd(f"MLV{mlv}")

def ol_check(b, u):
    """the 3 commanded voltages must differ when u volts are asked: else no current can flow, whatever the voltage"""
    e = [float(v) for v in re.search(r"U ([^\n]*)", b.ask("EU", r"U [^\n]*\n", 2))[1].split()[:3]]
    if max(e) - min(e) < 0.5 * u and not a.dry: raise Stop(f"{u:.2f} V asked but the 3 phases are commanded at {e} V: no voltage on the motor (tool or firmware fault, not the board)")

def step_hold(b):
    """voltage that holds the rotor on phase U, as DC2 does (U against V and W), found by a 0.01 V ramp with the 4 A cut running:
    23/12, without the module 0.01 V is ~0.3 A and the computed values were wrong by up to 0.9 A. U['align'] = the voltage of the 1.3 A point"""
    pts = []
    ang = ol_angle(b); ol_start(b, ang)
    def go(el):   # shaft angle nearest to the present one with this electrical angle
        x = el / PP; return x + round((ang - x) * PP / (2 * np.pi)) * 2 * np.pi / PP
    b.cmd(f"M{ang:.4f}")
    if not a.dry: b.cmd("ME1")
    dark = {}   # axes without current at the ceiling (23/12 10:11, 24 V: 0.02 A at 0.72 V on the first axis): the other axes
                # are still tried, so that a half bridge that puts nothing out (no current on the two U axes, current
                # between V and W) is told apart from a dead-time threshold above the ceiling (no current anywhere)
    try:
      for ceil, ufrom in ((HOLD_UMAX, HOLD_U0), (HOLD_UMAX2, HOLD_UMAX - 0.10)):
        if ceil != HOLD_UMAX:
            if not a.dry: b.off(); time.sleep(0.3); b.cmd("ME1")
            R["hold_ext"] = 1; out(f"  phase U axis not held at {HOLD_UMAX:.2f} V: the 4 axes again from {ufrom:.2f} V up to {ceil:.2f} V"); dark = {}
        for el in (-np.pi / 2, np.pi / 2, 0.0, np.pi):   # which one is phase U is read on the currents
            b.cmd("DB0"); time.sleep(0.2)
            if dark and not a.dry: b.off(); time.sleep(0.3); b.cmd("ME1")   # one run per axis (~17 s): 4 in a row pass the 30 s run timeout
            b.cmd(f"M{go(el):.4f}"); b.watch(1.2)
            u = ufrom; b.cmd(f"DB{u:.2f}"); time.sleep(0.3); ol_check(b, u); pts = []; short = False
            for it in HOLD_I:
                while True:
                    m = [float(v) for v in re.search(r"I ([^\n]*)\n", b.ask("EI100", r"I [^\n]*\n", 1.5))[1].split()]; pk = max(abs(v) for v in m[:3])
                    if m[5] == 0 and not a.dry: raise Stop("motor disabled by the board")
                    if max(pk, m[3]) > a.rdiv_imax: raise Stop(f"{u:.2f} V: current {pk:.2f} A, peak {m[3]:.2f} A (tool limit {a.rdiv_imax} A)")
                    if u < 0.82 * M["vector_u0_V"] and pk > 1.0: raise Stop(f"{u:.2f} V already gives {pk:.2f} A: check the motor wiring")
                    if pk >= it or a.dry: break
                    if u + 0.01 > ceil + 1e-6 or round(100 * u) % 8 == 0:   # commanded voltages in the log (23/12: 0.02 A at 0.72 V)
                        e = re.search(r"U ([^\n]*)", b.ask("EU", r"U [^\n]*\n", 2))[1].split(); out(f"  {u:.2f} V: commanded U V W {' '.join(e[:3])} V, I {m[0]:+.2f} {m[1]:+.2f} {m[2]:+.2f} A")
                    if u + 0.01 > ceil + 1e-6 and "cal" in R:   # still no current at the ceiling: what the outputs really give
                        vm = np.mean([volts(ev_means(b, "EW")[0]) for _ in range(6)], axis=0); out("  measured - mean: " + " ".join(f"{x:+.3f}" for x in vm - vm.mean()) + " V")
                        t = b.ask("E", r"nFAULT[^\n]*\n", 2); out("  driver while driven: " + re.search(r"(DRV8323[^\n]*)", t)[1])
                    if u + 0.01 > ceil + 1e-6:
                        if it != HOLD_I[0]: raise Stop(f"{it} A not reached at {u:.2f} V ({pk:.2f} A)")   # current came, then stalled
                        dark[round(np.degrees(el))] = (pk, m[:3]); short = True
                        out(f"  axis {np.degrees(el):+.0f} deg el: {HOLD_I[0]} A not reached at {u:.2f} V, next axis"); break
                    u += 0.01; b.cmd(f"DB{u:.2f}"); time.sleep(0.1)
                if short: break
                on_u = abs(m[0]) == pk and all(0.5 < -2 * m[k] / m[0] < 1.5 for k in (1, 2))
                if not on_u and not a.dry: break
                pts.append((u, abs(m[0]))); out(f"  {u:.2f} V: I {m[0]:+.2f} {m[1]:+.2f} {m[2]:+.2f} A")
            if len(pts) == len(HOLD_I): break
        else:
            if ceil != HOLD_UMAX2: continue   # also with current on the V-W axes only: they need less than the U axes (24 V model, tsw +0.4 us)
            if not dark: raise Stop("phase U axis not found")
            txt = ", ".join(f"{k:+d} deg: {v[0]:.2f} A (I {' '.join(f'{x:+.2f}' for x in v[1])})" for k, v in dark.items())
            if len(dark) == 4: raise Stop(f"no current on any axis at {ceil:.2f} V ({txt}): dead-time threshold above the ceiling, or no output at all")
            raise Stop(f"current on some axes only ({txt}): an output (half bridge or its gate drive) does not follow{' (alone it did: step outputs)' if 'out_slope_u' in R else ''}, check before any other step")
        break
    finally: b.off(); b.cmd("DB0.03", "MC1", "XH0")
    U["align"] = round(pts[1][0], 2); R["hold"] = U["align"]; R.update(hold_lo=pts[0][0], hold_hi=pts[2][0], hold_m=go(el))
    out(f"  holding voltage for DC2: {U['align']:.2f} V ({pts[1][1]:.2f} A)")

def step_deadtime(b):
    if "hold" in STEPS and "hold" not in R: raise Stop("`hold` first")
    try: t = b.ask("DC2", r"Ratio to[^\n]*\n", 30)
    except NeedVolt: raise
    except Stop as e:
        if "Calibration failed" in str(e): raise NeedVolt("foc", str(e))
        raise
    u = float(re.search(r"Measured compensation \[V\]: ([\d.]+)", t)[1])
    m = re.search(r"R[^\n]*?([\d.]+) ?(Ohm|ohm|Ω)", t)
    out(f"  compensation {u:.4f} V" + (f", R {m[1]} Ohm" if m else "") + " | " + t.strip().splitlines()[-1])
    # upper bound: 0.4 V at 12 V scaled by the bus, or the measured holding voltage (compensation + R x 1.3 A) when the
    # hold ramp had to go above its first ceiling (#124: a dead time larger than proportional at 24 V is a result, not a fault)
    if not 0.1 < u < max(0.4 * max(1.0, 0.875 * KB), R.get("hold", 0)): raise Stop(f"compensation {u} V out of range")
    R["comp"] = u; b.cmd(f"D{u:.4f}")

def step_rotate(b, gains=(1, 20), name="rotate"):
    sd = []
    for sg in (1, -1):
        d, peak = drive(b, f"{name}_{'fwd' if sg > 0 else 'rev'}", [2.0 * sg], 8.0, 10000, gains)
        sd.append(ripple(f"{name} {'+' if sg > 0 else '-'}", d, peak, 2.0 * sg)); time.sleep(0.7)
    R[name] = float(np.mean(sd))

def step_kvrun(b):
    """voltage the board really applies while turning (#124, owner 23/12: compare the methods). Closed loop at the KV
    plateaus, each way; at each one an EW log (phase dividers + encoder) is fitted at the electrical angle (line-line,
    no common mode) and compared with the commanded |Udq| (MMG1/2, read during the log). Gives (1) the KV from the
    applied voltage (motor value, does not depend on the inverter: should equal the scope 294) and (2) the inverter
    error in rotation (applied - commanded, the dead-time compensation left over), the cause of the board's Uq slope
    gap with the model (KV per plateau 266-309 from the commanded voltage)"""
    if "cal" not in R: raise Stop("kvrun needs phasecal first")
    rows = []
    # one run per plateau and the log read with the motor off: ED blocks the control loop for ~0.1 s, the voltage vector stays
    # still while the rotor turns 6 rad el. at 10 rad/s -> overcurrent cut (24 V, 23/12 13:51)
    for sg in (1, -1):
        for i, v in enumerate(SPEEDS):
            b.cmd("ME0", "M0", "MC1", "MVP1", "MVI20", "XH1")
            if not a.dry: b.cmd("ME1")
            try:
                for x in SPEEDS[:i]: b.cmd(f"M{sg * x}"); b.watch(0.8)   # same speed steps as `kv`
                b.cmd(f"M{sg * v}"); b.watch(1.5)
                uq, ud, iq = [], [], []
                for _ in range(3):   # before the log: an ask would swallow its "EL full"
                    uq.append(float(re.search(r"Vq: (-?[\d.]+)", b.ask("MMG1", r"Vq: -?[\d.]+", 2))[1]))
                    ud.append(float(re.search(r"Vd: (-?[\d.]+)", b.ask("MMG2", r"Vd: -?[\d.]+", 2))[1]))
                    iq.append(float(re.search(r"Cq: (-?[\d.]+)", b.ask("MMG3", r"Cq: -?[\d.]+", 2))[1]))
                b.s.reset_input_buffer(); b.cmd(f"EW{EV_PERIOD}"); b.read(r"EL full", 3)
            finally: b.off(); b.cmd("M0", "XH0")
            d = b.dump()
            if not a.dry and d[:, 5].min() < 1: raise Stop("motor disabled during the kvrun log")
            ph = volts(d[:, 2:5] * 1e3); th = PP * d[:, 1]; X = np.c_[np.ones(len(th)), np.cos(th), np.sin(th)]
            amp = [np.hypot(*np.linalg.lstsq(X, ph[:, j] - ph[:, (j + 1) % 3], rcond=None)[0][1:]) for j in range(3)]
            w = np.polyfit(d[:, 0], d[:, 1], 1)[0]
            rows.append((w, np.mean(amp) / np.sqrt(3), np.hypot(np.mean(uq), np.mean(ud)), np.mean(uq), np.mean(ud), np.mean(iq), np.std(amp) / np.mean(amp)))
            np.savetxt(f"{a.log}.kvrun_{sg * v:+g}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,u_adc,v_adc,w_adc,en")
            r = rows[-1]
            out(f"  w {r[0]:+.2f} rad/s: applied {r[1]:.4f} V (phase peak, line spread {100 * r[6]:.1f} %), commanded {r[2]:.4f} V "
                f"(Uq {r[3]:+.4f} Ud {r[4]:+.4f}), applied - commanded {r[1] - r[2]:+.4f} V, Iq {r[5]:+.3f} A")
            time.sleep(1.0)
    w, va, vc, uq, ud, iq, _ = np.array(rows).T
    e = np.sqrt(np.maximum(va ** 2 - ud ** 2, 0)) - M["r_lcr_ohm"] * np.abs(iq)   # back-EMF on q from the applied voltage
    kv = 60 / (2 * np.pi * np.sqrt(3) * PP * (e / (np.abs(w) * PP)))
    for wj, kj, dv in zip(w, kv, va - vc): out(f"  plateau {wj:+.1f} rad/s: KV from the applied voltage {kj:.0f} rpm/V, inverter error {dv:+.4f} V")
    top = abs(w) >= abs(w).max() * 0.9; g = np.polyfit(abs(w), va - vc, 1)
    out(f"  KV from the applied voltage (fastest plateaus) {np.mean(kv[top]):.0f} rpm/V (scope {M.get('kv_scope', 0)}); "
        f"inverter error {g[1]:+.4f} V + {g[0] * 1000:+.2f} mV per rad/s")
    np.savetxt(f"{a.log}.kvrun.csv", np.array(rows), delimiter=",", fmt="%.6g", header="w_rad_s,applied_V,commanded_V,uq_V,ud_V,iq_A,line_spread")
    R.update(kv_applied=float(np.mean(kv[top])), inv_err_V=float(g[1]), inv_err_per_rad_s=float(g[0]))

def step_kv(b):
    res = []
    for sg in (1, -1):
        d, peak = drive(b, f"kv_{'fwd' if sg > 0 else 'rev'}", [sg * v for v in SPEEDS], a.hold, 25000, (1, 20), "EK")
        t0 = d[0, 0]
        for j, v in enumerate(SPEEDS):   # plateau j: from 1.5 s after its start to its end
            k = (d[:, 0] > t0 + j * a.hold + 1.5) & (d[:, 0] < t0 + (j + 1) * a.hold - 0.1) & (d[:, 5] > 0)
            if k.sum() < 20: raise Stop(f"plateau {sg * v}: {k.sum()} samples")
            w = np.polyfit(d[k, 0], d[k, 1], 1)[0]; res.append((w, d[k, 3].mean(), d[k, 2].mean(), d[k, 4].mean()))
            if not a.dry and abs(w) < 0.7 * v:
                if abs(res[-1][1]) > 0.9 * U["foc"]: raise NeedVolt("foc", f"plateau {sg * v:+g}: {w:+.2f} rad/s, Uq at the limit")
                raise Stop(f"plateau {sg * v:+g}: {w:+.2f} rad/s (Uq {res[-1][1]:+.3f} V, not at the voltage limit)")
            out(f"  w {w:+.2f} rad/s Uq {res[-1][1]:+.4f} V Iq {res[-1][2]:+.3f} A Ud {res[-1][3]:+.4f} V")
        out(f"  peak {peak:.2f} A"); time.sleep(1.0)
    w, u, i, ud = np.array(res).T
    # Ud per plateau (#124, 23/12): an error of the zero angle e gives Ud ~ -E sin(e) (grows with speed, sign with the
    # direction); the model with e = 0.3 rad el. reproduces half of the board's Uq slope gap
    g = np.polyfit(abs(w), np.sign(w) * ud, 1)[0]; E = np.polyfit(abs(w), np.abs(u - M["r_lcr_ohm"] * i), 1)[0]
    out(f"  Ud slope {g * 1000:+.2f} mV per rad/s against Uq {E * 1000:.2f}: zero-angle error ~{np.degrees(np.arctan2(-g, E)):+.1f} deg el.")
    R["zero_err_deg"] = float(np.degrees(np.arctan2(-g, E)))
    # R fixed to the LCR value: with Iq nearly constant, R, U0 and psi cannot be told apart (23/12: free fit gave
    # R -0.34 Ohm, KV 220). Kt for the next steps comes from the scope flux of motor2.json (KV 294, 23/12), not from
    # this fit; the board KV is only reported (with the dead-time compensation on, U0 should be small)
    # KV per plateau (23/12: the voltage error left by the dead-time compensation changes with speed, so a linear fit
    # across plateaus is wrong (335); per plateau the board read 220 at 10 rad/s and 281-290 at 30, scope 294).
    # The fastest plateau is retained.
    kvs = 60 / (2 * np.pi * np.sqrt(3) * PP * (np.abs(u - M["r_lcr_ohm"] * i) / (np.abs(w) * PP)))   # abs: encoder sign may be opposite to the motor
    for wj, kj in zip(w, kvs): out(f"  plateau {wj:+.1f} rad/s: KV {kj:.0f} rpm/V")
    top = abs(w) >= abs(w).max() * 0.9
    kv = float(np.mean(kvs[top])); psi = 60 / (2 * np.pi * np.sqrt(3) * PP * kv)
    out(f"  board KV at the fastest plateau {kv:.0f} rpm/V (R {M['r_lcr_ohm']} Ohm; scope {M.get('kv_scope', 0)}, "
        f"used for Kt {R['kt']:.4f} N.m/A); friction Iq {np.mean(abs(i)):.2f} A")
    if not 100 < kv < 600: out(f"  board KV {kv:.0f} not plausible (not used)")
    R.update(kv_board=kv, psi_board=psi)

def fit_inertia(runs, kt, step=20, wmin=1.0):
    """dw = (1/J) Kt int(iq dt) - (Tc/J) int(sign(w) dt) over 20-sample windows, |w| > 1 rad/s. dw is the output (its
    encoder noise does not bias J, as it would as a regressor; checked on a synthetic run: J and Tc within 2 %).
    The viscous term is left out: from 0 to 8 rad/s it cannot be told apart from Tc"""
    rows, rhs = [], []
    for d in runs:
        t, w = d[:, 0], speed(d, 0.004); iq = np.where(d[:, 5] > 0, d[:, 2], 0.0)
        for j in range(0, len(t) - step):
            s = slice(j, j + step + 1)
            if np.isnan(w[s]).any() or np.min(abs(w[s])) < wmin: continue
            dt = np.diff(t[s]); mid = lambda x: (x[s][1:] + x[s][:-1]) / 2
            rows.append([kt * (mid(iq) * dt).sum(), -(np.sign(mid(w)) * dt).sum()]); rhs.append(w[j + step] - w[j])
    A, y = np.array(rows), np.array(rhs)
    if len(y) < 20: raise Stop(f"inertia: only {len(y)} windows above {wmin} rad/s")
    c, *_ = np.linalg.lstsq(A, y, rcond=None); e = y - A @ c
    return 1 / c[0], c[1] / c[0], np.sqrt(e @ e / len(y)) / max(1e-12, np.sqrt(np.mean(y ** 2))), len(y)

def step_inertia(b):
    if "kt" not in R: raise Stop("inertia needs Kt: run the kv step first")
    runs = []
    for k_run, sg in enumerate([1, -1] * a.ej_repeat):
        b.cmd("ME0", "M0", "XH0"); b.s.reset_input_buffer()
        if a.dry: out("  dry: EJ skipped"); return
        b.cmd(f"EL{a.ej_period}"); b.cmd(f"EJ{sg * a.ej_amps:.2f},{a.ej_ms},{a.ej_vmax}")
        t = b.read(r"EJ done[^\n]*\n", 10); out("  " + re.search(r"EJ done[^\n]*", t)[0])
        if "protection" in t: raise Stop("EJ stopped by a protection")
        d = b.dump(); runs.append(d)
        np.savetxt(f"{a.log}.inertia_{'fwd' if sg > 0 else 'rev'}{k_run // 2}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,iq_A,uq_V,target,en")
        v = speed(d, 0.004); out(f"  {'+' if sg > 0 else '-'}: {len(d)} samples over {d[-1, 0] - d[0, 0]:.3f} s, top speed {np.nanmax(abs(v)):.1f} rad/s, "
                                  f"driven {np.sum(d[:, 5] > 0)} / coast {np.sum(d[:, 5] == 0)} samples"); time.sleep(0.7)
    J, tc, rel, n = fit_inertia(runs, R["kt"])
    out(f"  J {J:.3e} kg.m2, friction {tc:.4f} N.m ({tc / R['kt']:.2f} A), rel. residual {rel:.2f}, {n} windows")
    if not J > 0: raise Stop(f"J {J} not plausible")
    R.update(J=J, tc=tc)

VSTEP_N, CSTEP_N = 6, 3

def rise(t, y):
    """delay t0, time constant, first and last level of y(t): y0 + (y1 - y0)(1 - exp(-(t - t0) / tau)), grid search"""
    best = (np.inf,)
    T0 = np.arange(t[0], t[-1] * 0.6, 50e-6)[:, None]; ym = y - y.mean()
    for tau in np.geomspace(50e-6, 5e-3, 60):   # linear in (y0, y1 - y0): closed form for all the delays at once
        x = np.where(t > T0, 1 - np.exp(-np.maximum(t - T0, 0) / tau), 0.0); xm = x - x.mean(axis=1, keepdims=True)
        sxx = np.maximum((xm ** 2).sum(axis=1), 1e-12); k = (xm @ ym) / sxx; e = (ym ** 2).sum() - k ** 2 * sxx; j = int(np.argmin(e))
        if e[j] < best[0]: y0 = y.mean() - k[j] * x[j].mean(); best = (e[j], T0[j, 0], tau, y0, y0 + k[j])
    return best[1:]

def step_vstep(b):
    """open-loop voltage steps on phase U between the 0.8 A and 2 A points of `hold` (rotor held, cut running), phase currents logged every
    loop or two (EN50): di/dt gives L / R of the real motor + board; the model must give the same curves"""
    if "hold_hi" not in R: raise Stop("vstep needs hold first")
    if R.get("hold_ext"): out("  skipped: the hold needed the second ramp, the current rises too steeply there for fixed-voltage steps"); return
    lo, hi = R["hold_lo"], R["hold_hi"]; logs = []
    ol_start(b, R["hold_m"])
    try:
        for k in range(2 * VSTEP_N):   # one short run per step, log read with the motor off: a dump cut short over USB (4 s) must not
            u0, u1 = (lo, hi) if k % 2 == 0 else (hi, lo)   # keep the current on nor reach the 30 s run timeout
            b.cmd(f"DB{lo:.2f}")
            if not a.dry: b.cmd("ME1")
            b.watch(0.8 if k == 0 else 0.4)
            if u0 != lo: b.cmd(f"DB{u0:.2f}"); b.watch(0.2)
            b.s.reset_input_buffer(); b.s.write(f"EN50\nDB{u1:.2f}\n".encode()); b.read(r"EL full", 3); b.off(); d = b.dump()
            if not a.dry and d[-1, 5] == 0: raise Stop("motor disabled by the board")
            if abs(d[:, 2:5]).max() > a.imax: raise Stop(f"vstep current {abs(d[:, 2:5]).max():.2f} A")
            np.savetxt(f"{a.log}.vstep_{'up' if u1 > u0 else 'down'}{k // 2}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,ia_A,ib_A,ic_A,en")
            logs.append((k % 2, d))
    finally: b.off(); b.cmd("DB0.03", "MC1", "XH0")
    res = []   # fitted once the motor is off: the search takes a while
    for dn, d in logs:
        q = d[:, 0] < 15e-3; t0, tau, i0, i1 = rise(d[q, 0], abs(d[q, 2])); res.append((dn, tau, i0, i1, i1 - i0))
    r = np.array(res)
    for dn, name in ((0, "up"), (1, "down")):
        x = r[r[:, 0] == dn]; tau = np.median(x[:, 1]); di = np.median(abs(x[:, 4])); rr = (hi - lo) / max(di, 1e-3)
        out(f"  {name}: {np.median(x[:, 2]):.2f} -> {np.median(x[:, 3]):.2f} A for {lo:.2f} / {hi:.2f} V, time constant {1e6 * tau:.0f} us "
            f"(sd {1e6 * x[:, 1].std():.0f}), slope {1e3 * rr:.0f} mOhm, L {1e6 * tau * rr:.1f} uH")
        R[f"vstep_{name}_tau_us"] = 1e6 * tau
    if "comp" in R: b.cmd(f"D{R['comp']:.4f}")

QSTEP_N, QSTEP_DEG = 5, 2.9

def step_qstep(b):
    """Lq at standstill (#124, owner 23/12: measure it on the board, the LCR gives 16.5 uH at almost no current). Rotor held on
    phase U at the hold voltage (as vstep), then the open-loop angle jumps by QSTEP_DEG electrical (MLV30: no slew), in the same
    write as the start of the current log: the voltage gains a q part V sin(d) and iq = (ib - ic)/sqrt(3) rises with the time
    constant Lq / R_q (R_q includes the dead-time slope). Lq = tau x V sin(d) / delta iq, each way, QSTEP_N runs each.
    Same voltage as hold (no new limit), the cut runs, the rotor does not move in the 2.5 ms fitted"""
    if R.get("hold_ext"): out("  skipped: the hold needed the second ramp, the current rises too steeply there for fixed-voltage steps"); return
    if "hold_m" not in R: raise Stop("qstep needs hold first")
    u, m0 = R["hold"], R["hold_m"]; dm = np.radians(QSTEP_DEG) / PP; logs = []
    ol_start(b, m0, 30)
    try:
        for k in range(2 * QSTEP_N):
            sg = 1 if k % 2 == 0 else -1
            b.cmd(f"DB{u:.2f}", f"M{m0:.4f}")
            if not a.dry: b.cmd("ME1")
            b.watch(0.8 if k == 0 else 0.4)
            b.s.reset_input_buffer(); b.s.write(f"EN50\nM{m0 + sg * dm:.5f}\n".encode()); b.read(r"EL full", 3); b.off(); d = b.dump()
            if not a.dry and d[-1, 5] == 0: raise Stop("motor disabled by the board")
            if abs(d[:, 2:5]).max() > a.imax: raise Stop(f"qstep current {abs(d[:, 2:5]).max():.2f} A")
            np.savetxt(f"{a.log}.qstep_{'p' if sg > 0 else 'm'}{k // 2}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,ia_A,ib_A,ic_A,en")
            logs.append((sg, d))
    finally: b.off(); b.cmd("DB0.03", "MLV1", "MC1", "XH0", f"M{m0:.4f}")
    res = []
    for sg, d in logs:
        q = d[:, 0] < 2.5e-3; iq = (d[q, 3] - d[q, 4]) / np.sqrt(3)
        t0, tau, i0, i1 = rise(d[q, 0], iq); res.append((sg, tau, i1 - i0, abs(d[q, 2]).mean()))
    r = np.array(res); dv = u * np.sin(np.radians(QSTEP_DEG)); lq = []
    for sg in (1, -1):
        x = r[r[:, 0] == sg]; tau, di = np.median(x[:, 1]), np.median(x[:, 2]); l = tau * dv / max(abs(di), 1e-4); lq.append(l)
        out(f"  {'+' if sg > 0 else '-'}{QSTEP_DEG} deg: delta iq {di:+.3f} A (sd {x[:, 2].std():.3f}), time constant {1e6 * tau:.0f} us "
            f"(sd {1e6 * x[:, 1].std():.0f}), id {np.median(x[:, 3]):.2f} A, Lq {1e6 * l:.1f} uH")
    R["lq_uH"] = 1e6 * float(np.mean(lq)); out(f"  Lq {R['lq_uH']:.1f} uH (LCR 16.5, Ld from vstep)")
    if "comp" in R: b.cmd(f"D{R['comp']:.4f}")

def step_cstep(b):
    """current loop step: EJ torque step logged at 50 us (iq, uq), 50 ms, each way; then coast"""
    tau = []
    for k, sg in enumerate([1, -1] * CSTEP_N):
        b.cmd("ME0", "M0", "XH0"); b.s.reset_input_buffer()
        if a.dry: out("  dry: EJ skipped"); return
        b.cmd("EL50"); b.cmd(f"EJ{sg * 1.5:.2f},50,25")
        t = b.read(r"EJ done[^\n]*\n", 10)
        if "protection" in t: raise Stop("cstep stopped by a protection")
        d = b.dump(); np.savetxt(f"{a.log}.cstep_{'fwd' if sg > 0 else 'rev'}{k // 2}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,iq_A,uq_V,target,en")
        q = (d[:, 5] > 0) & (d[:, 0] < 15e-3)
        if q.sum() > 20: tau.append(rise(d[q, 0], sg * d[q, 2])[1])
        time.sleep(1.0)
    if not tau: raise Stop("cstep: no samples")
    R["cstep_tau_us"] = 1e6 * float(np.median(tau)); out(f"  current loop, 0 -> 1.5 A: time constant {R['cstep_tau_us']:.0f} us (300 Hz loop: 530)")

def step_wstep(b):
    """speed steps with P1 / I20, current limited to 2 A (MLC2: the steps saturate it; margin to the 4 A cut), logged at 2.5 ms"""
    try:
        for sg in (1, -1):
            b.cmd("MLC2"); d, peak = drive(b, f"wstep_{'fwd' if sg > 0 else 'rev'}", [sg * v for v in (5, 20, 8, 25)], 0.4, 2500, (1, 20))
            v = sg * speed(d, 0.01); k = d[:, 5] > 0
            if not a.dry and np.nanmax(v[k]) < 15: raise Stop(f"wstep: only {np.nanmax(v[k]):.1f} rad/s")
            out(f"  {'+' if sg > 0 else '-'}: top speed {np.nanmax(v[k]):.1f} rad/s for 25, iq {abs(d[k, 2]).max():.2f} A max, peak {peak:.2f} A"); time.sleep(1.0)
    finally: b.off(); b.cmd(f"MLC{CUR_LIMIT:g}")

def angle_origin(b):
    """enc_pos of the logs starts at 0 at each restart (23/12: same cogging profile twice, 181 deg apart). Motor off and still, closed-loop
    mode: the shaft angle of the encoder read with it ties the logs to the absolute angle, so to the electrical angle"""
    time.sleep(1.0); e = re.search(r"encoder pos (-?\d+)", b.ask("E", r"NTC low side[^\n]*\n", 3)); t = re.search(r"angle: (-?[\d.]+)", b.ask("MMG6", r"angle: (-?[\d.]+)", 2))
    if not e: return   # simulated board
    R.update(org_pos=int(e[1]), org_shaft=float(t[1])); out(f"  angle origin: log position {e[1]} counts = shaft angle {float(t[1]):.4f} rad (stored electrical zero {ZERO_EL})")

def step_cogging(b):
    """iq against the mechanical angle over one turn each way, slow closed loop: cogging = mean of the two directions,
    friction = half their difference; amplitude of the 14 / turn line (14 = magnets) and of the first harmonics.
    Profile saved for the simulator (<log>.cogging_profile.csv, 360 bins)"""
    if "kt" not in R: raise Stop("cogging needs Kt: run the kv step first")
    T = 2 * np.pi / a.cog_speed + 1.5 + 0.5; prof = []
    for sg in (1, -1):
        d, peak = drive(b, f"cogging_{'fwd' if sg > 0 else 'rev'}", [sg * a.cog_speed], T, int(T / 790 * 1e6), (1, 20))
        ripple(f"cogging {'+' if sg > 0 else '-'}", d, peak, sg * a.cog_speed)
        k = (d[:, 0] > d[0, 0] + 1.5) & (d[:, 5] > 0)
        th = np.mod(d[k, 1] * (1 if sg > 0 else 1), 2 * np.pi); bins = (th / (2 * np.pi) * 360).astype(int) % 360
        cnt = np.bincount(bins, minlength=360); iq = np.bincount(bins, d[k, 2], minlength=360) / np.maximum(cnt, 1)
        if (cnt == 0).mean() > 0.1: raise Stop(f"cogging: {(cnt == 0).mean() * 100:.0f} % of the turn not seen")
        iq[cnt == 0] = np.interp(np.flatnonzero(cnt == 0), np.flatnonzero(cnt), iq[cnt > 0]); prof.append(iq); time.sleep(0.7)
    cog = (prof[0] + prof[1]) / 2; fr = (prof[0] - prof[1]) / 2
    sp = np.abs(np.fft.rfft(cog - cog.mean())) * 2 / 360
    top = sorted(range(1, 60), key=lambda h: -sp[h])[:4]
    out(f"  cogging (mean of both ways): {np.ptp(cog):.3f} A pp, 14/turn line {sp[14]:.3f} A ({sp[14] * R['kt'] * 1e3:.2f} mN.m); "
        f"largest lines " + ", ".join(f"{h}/turn {sp[h]:.3f} A" for h in top) + f"; friction {fr.mean():.3f} A ({fr.mean() * R['kt'] * 1e3:.1f} mN.m)")
    np.savetxt(f"{a.log}.cogging_profile.csv", np.c_[np.arange(360), prof[0], prof[1], cog, fr], delimiter=",", fmt="%.5g",
               header="deg_mech,iq_fwd_A,iq_rev_A,cogging_A,friction_A")
    R.update(cog_pp=float(np.ptp(cog)), cog14=float(sp[14]))
    angle_origin(b)

def step_tune(b):
    if "J" not in R: raise Stop("tune needs J: run the inertia step first")
    t = b.ask("MVF", r"[\d.]+", 2); tf = float(re.findall(r"[\d.]+", t)[-1])
    wc = 2 * np.pi * a.fc
    if tf > 0: wc = min(wc, 1 / (3 * tf))   # the velocity filter's phase lag
    P = R["J"] * wc / R["kt"]; I = P * wc / 4
    out(f"  velocity filter Tf {tf} s, bandwidth {wc / 2 / np.pi:.1f} Hz -> P {P:.3f} A.s/rad, I {I:.2f} A/rad")
    if P > 2 or I > 40: P, I = min(P, 2.0), min(I, 40.0); out(f"  capped to the tested range: P {P:.3f}, I {I:.2f}")
    R.update(P=P, I=I)

def step_verify(b):
    if "P" not in R: raise Stop("verify needs the tune step")
    step_rotate(b, (round(R["P"], 3), round(R["I"], 2)), "verify")
    if "rotate" in R: out(f"  speed sd: P1/I20 {R['rotate']:.2f} -> tuned {R['verify']:.2f} rad/s")

ADC_NOM = (21 * 3.3 / 4095, -33.0)   # manual 5.3: Vphase = Vpin * 21 - 33
# rdiv voltages on the static-vector line of motor2.json (U = u0 + r I): ~1.3, 2.1, 2.75 A, all <= the 0.60 V cap (3 A)
RDIV_I, RDIV_U0, RDIV_UMAX = (1.0, 1.5, 2.0), 0.20, 0.58   # current points [A], ramp start and ceiling [V]
EV_PERIOD = 213                      # [us] not a multiple of the 40 us PWM period: the samples sweep the PWM cycle

def ev_means(b, c="EV"):
    """mean ADC counts of U, V, W over one board log (800 samples, EV / EW)"""
    b.s.reset_input_buffer(); b.cmd(f"{c[0]}{c[1]}{EV_PERIOD}"); b.read(r"EL full", 3)
    d = b.dump(); return d[:, 2:5].mean(axis=0) * 1e3, d   # dump scales a, b, c by 1e-3

def volts(adc):
    g, o = R.get("cal", (np.full(3, ADC_NOM[0]), np.full(3, ADC_NOM[1]))); return np.asarray(adc) * g + o

def step_phasecal(b):
    pts = []
    try:
        for f in (0.1, 0.3, 0.5, 0.7, 0.9):
            t = b.ask(f"EC{f}", r"EC duty[^\n]*\n", 2); m = re.search(r"phase ([\d.]+) V vbus ([\d.]+)", t)
            time.sleep(0.2)   # 24 V: the log samples a square wave twice as high, so twice the scatter: 5 logs averaged
            adc = np.mean([ev_means(b)[0] for _ in range(5 if HIGH else 1)], axis=0); pts.append((float(m[1]), adc))
            out(f"  duty {f:.1f}: {float(m[1]):.3f} V, ADC U V W " + " ".join(f"{x:.1f}" for x in adc))
    finally: b.cmd("EC")
    time.sleep(0.2); adc0, _ = ev_means(b); out("  transistors off (floating): ADC " + " ".join(f"{x:.1f}" for x in adc0))
    u = np.array([q[0] for q in pts]); g, o, rms = [], [], []
    for k in range(3):
        c = np.polyfit([q[1][k] for q in pts], u, 1); g.append(c[0]); o.append(c[1])
        rms.append(np.sqrt(np.mean((np.polyval(c, [q[1][k] for q in pts]) - u) ** 2)))
    g, o = np.array(g), np.array(o)
    out("  gain [mV/count] " + " ".join(f"{1e3 * x:.3f}" for x in g) + f" (nominal {1e3 * ADC_NOM[0]:.3f}), offset [V] "
        + " ".join(f"{x:+.2f}" for x in o) + f" (nominal {ADC_NOM[1]:+.0f}), fit rms [mV] " + " ".join(f"{1e3 * x:.0f}" for x in rms))
    if np.any(abs(g / ADC_NOM[0] - 1) > 0.1) or max(rms) > 0.1 * a.vbus / 12: raise Stop("divider calibration out of +-10 % or not linear")
    R["cal"] = (g, o)

LSB_MA = 3.3 / 4096 / (0.003 * 40) * 1e3   # one ADC step [mA]: 3 mOhm shunt, gain 40

def step_outputs(b):
    """each half bridge alone (EC<duty>,<k>, the two others high impedance), motor disabled: the motor ties the three nodes
    together but no current can flow, so a silent output (23/12 24 V: 0.02 A at 0.72 V) shows as nodes that do not follow
    the duty. Slope of the measured node voltage against the commanded one, per node: ~1 if the output switches"""
    if "cal" not in R: raise Stop("outputs needs phasecal first")
    bad = []
    try:
        for k in range(3):
            pts = []
            for f in (0.2, 0.5, 0.8):
                t = b.ask(f"EC{f},{k}", r"EC [^\n]*duty[^\n]*\n", 2); m = re.search(r"phase ([\d.]+) V vbus ([\d.]+)", t)
                if not re.search(r"EC only", t): raise Stop("firmware without EC<duty>,<phase> (one output only): wrong build")
                time.sleep(0.2); v = volts(np.mean([ev_means(b)[0] for _ in range(5 if HIGH else 2)], axis=0)); pts.append((float(m[1]), v))
                out(f"  only {'UVW'[k]}, duty {f:.1f}: commanded {float(m[1]):.2f} V, nodes U V W " + " ".join(f"{x:.2f}" for x in v) + " V")
            u = np.array([q[0] for q in pts]); sl = [np.polyfit(u, [q[1][j] for q in pts], 1)[0] for j in range(3)]
            out(f"  only {'UVW'[k]}: slope of the nodes U V W " + " ".join(f"{x:.2f}" for x in sl) + " (1 = the output follows)")
            R[f"out_slope_{'uvw'[k]}"] = float(np.mean(sl))
            if not 0.5 < sl[k] < 1.5: bad.append("UVW"[k])   # the driven node; the two others follow through the motor if it is connected
            b.cmd("EC"); time.sleep(0.2)
    finally: b.cmd("EC")
    if bad: raise Stop(f"output(s) {' '.join(bad)} do not follow their duty alone (motor disabled): half bridge or its gate drive, check before any current")

def step_adcnoise(b):
    t = b.ask("EO", r"O [^\n]*\n", 2); o = [float(x) for x in re.search(r"O ([^\n]*)", t)[1].split()]
    out(f"  start-up offsets V W: {o[1]:.4f} {o[2]:.4f} V (mid-scale 1.65 V: {1e3 * (o[1] - 1.65):+.1f} / {1e3 * (o[2] - 1.65):+.1f} mV); "
        "the means below are the residual zero errors after the calibration")
    R.update(offset_v=o[1], offset_w=o[2])
    for name, c in (("transistors off", "EC"), ("PWM 50 %, no current", "EC0.5")):
        b.ask(c, r"EC [^\n]*\n", 2); time.sleep(0.3)
        b.s.reset_input_buffer(); b.cmd(f"EN{EV_PERIOD}"); b.read(r"EL full", 3); d = b.dump()
        sd = d[:, 3:5].std(axis=0) * 1e3; mean = d[:, 3:5].mean(axis=0) * 1e3
        out(f"  {name}: V mean {mean[0]:+.1f} sd {sd[0]:.1f} mA ({sd[0] / LSB_MA:.2f} steps), W mean {mean[1]:+.1f} sd {sd[1]:.1f} mA "
            f"({sd[1] / LSB_MA:.2f} steps), U = -V-W sd {d[:, 2].std() * 1e3:.1f} mA; 1 step = {LSB_MA:.1f} mA")
        np.savetxt(f"{a.log}.adcnoise_{c}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,ia_A,ib_A,ic_A,en")
        R[f"noise_{'off' if c == 'EC' else 'pwm'}_mA"] = float(sd.mean())
    b.cmd("EC")

def step_deadtime_div(b):
    if "cal" not in R or ("hold" in STEPS and "hold" not in R): raise Stop("deadtime_div needs phasecal (and hold) first")   # between two phases the same voltage gives more current: 0.9 x hold
    if R.get("hold_ext"): out("  skipped: second hold ramp used, these fixed levels reach the 4 A cut there (PC model); dead time from DC2, hold and kvrun"); return
    rows = []
    ang = ol_angle(b); ol_start(b, ang)
    b.cmd(f"M{ang:.4f}")
    if not a.dry: b.cmd("ME1")
    try:
        # from the hold voltage (1.3 A on a phase axis, the highest threshold): the 24 V PC model gave < 0.1 A up to 0.9 x hold
        for u in ([round(R["hold"] * k, 3) for k in (0.80, 0.86, 0.90, 0.94, 0.97, 1.0, 1.03)] if "hold" in R else (0.2, 0.25, 0.3, 0.33, 0.35, 0.36, 0.37) if a.wiring == "direct" else (0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6)):   # direct: 0.37 V = 2.1 A measured on the worst axis
            b.cmd(f"DB{u}"); b.watch(0.4)
            e = b.ask("EU", r"U [^\n]*\n", 2); x = [float(v) for v in re.search(r"U ([^\n]*)", e)[1].split()]
            if x[-1] == 0 and not a.dry: raise Stop("motor disabled by the board")
            adc, _ = ev_means(b, "EW"); vm = volts(adc); ucmd, cur = np.array(x[:3]), np.array(x[4:7])
            if max(abs(cur)) > a.imax: raise Stop(f"current {max(abs(cur)):.2f} A")
            rows.append((u, ucmd, vm, cur))
            out(f"  {u:.2f} V: I " + " ".join(f"{c:+.2f}" for c in cur) + " A, commanded - measured "
                + " ".join(f"{d:+.3f}" for d in ucmd - vm) + " V")
            if max(abs(cur)) >= 2.0: break   # enough: between two phases the hold voltage gave 3.6 A, then the 4 A cut (24 V, 23/12 14:34)
    finally: b.off(); b.cmd("DB0.03", "MC1", "XH0")
    # line-to-line differences remove the common error; loss per phase against its current sign
    loss = np.array([(r[1] - r[2]) - (r[1] - r[2]).mean() for r in rows]); cur = np.array([r[3] for r in rows])
    big = abs(cur) > (0.5 if a.wiring == "direct" else 1.0)
    if big.sum() < 3: raise Stop("deadtime_div: currents too low")
    ud = np.mean(loss[big] * np.sign(cur[big]))
    out(f"  dead-time loss per phase (|i| > 1 A, line-to-line referenced): {ud:.3f} V; calibration DC2: {R.get('comp', float('nan')):.3f} V")
    np.savetxt(f"{a.log}.deadtime_div.csv", np.array([np.r_[r[0], r[1], r[2], r[3]] for r in rows]), delimiter=",", fmt="%.5g",
               header="u_V,ua_cmd,ub_cmd,uc_cmd,ua_meas,ub_meas,uc_meas,ia,ib,ic")
    if "comp" in R: b.cmd(f"D{R['comp']:.4f}")
    R["ud_div"] = ud

def step_rdiv(b):
    """Phase resistance from the phase-voltage dividers (owner 23/12: a board R measurement that works). The rotor is held
    on one vector at 3 currents (ramp 0.01 V from RDIV_U0, current read at each step: 23/12 a direct jump to 0.45 V
    tripped the 4 A cut); for each, a.rdiv_logs EW logs are averaged (800 samples each, swept over the PWM
    cycle). Model per phase k and point j: V_kj - mean_k(V_kj) = R * I_kj + c_k (star point at the mean, no back-EMF
    at standstill, c_k = divider offset left after phasecal). The dividers sit at the board outputs: R = motor + wires +
    connectors, without MOSFETs, shunts and dead time (which make the 0.09 Ohm the commanded voltage shows).
    23/12 session2 deadtime_div data (1 log per point) gave 0.072 +- 0.008 Ohm this way."""
    if "cal" not in R: raise Stop("rdiv needs phasecal first")
    rows = []
    ang = ol_angle(b); ol_start(b, ang)
    b.cmd(f"M{ang:.4f}")
    if not a.dry: b.cmd("ME1")
    try:
        u = RDIV_U0; b.cmd(f"DB{u:.2f}"); time.sleep(0.3)
        for it in RDIV_I:
            while True:
                m = [float(v) for v in re.search(r"I ([^\n]*)\n", b.ask("EI100", r"I [^\n]*\n", 1.5))[1].split()]; pk = max(abs(v) for v in m[:3])
                if m[5] == 0 and not a.dry: raise Stop("motor disabled by the board")
                if max(pk, m[3]) > a.rdiv_imax: raise Stop(f"{u:.2f} V: current {pk:.2f} A, peak {m[3]:.2f} A (tool limit {a.rdiv_imax} A)")
                if pk > 0.5 + max(0.0, u - 0.25) / 0.05: raise Stop(f"{u:.2f} V already gives {pk:.2f} A: check the motor wiring (short?)")
                if pk >= it or a.dry: break
                if u + 0.01 > RDIV_UMAX + 1e-6: raise Stop(f"{it} A not reached at {u:.2f} V ({pk:.2f} A)")
                u += 0.01; b.cmd(f"DB{u:.2f}"); time.sleep(0.1)
            vs, cs = [], []
            for k in range(a.rdiv_logs):
                e = b.ask("EU", r"U [^\n]*\n", 2); x = [float(v) for v in re.search(r"U ([^\n]*)", e)[1].split()]
                if x[-1] == 0 and not a.dry: raise Stop("motor disabled by the board")
                cur = np.array(x[4:7])
                if max(abs(cur)) > a.rdiv_imax: raise Stop(f"current {max(abs(cur)):.2f} A (tool limit {a.rdiv_imax} A)")
                adc, _ = ev_means(b, "EW"); vs.append(volts(adc)); cs.append(cur)
            vm, cm = np.mean(vs, axis=0), np.mean(cs, axis=0); rows.append((u, vm, cm, np.std(vs, axis=0) / np.sqrt(len(vs))))
            out(f"  {u:.2f} V: I " + " ".join(f"{c:+.2f}" for c in cm) + " A, V-mean " + " ".join(f"{d:+.4f}" for d in vm - vm.mean())
                + f" V (+-{rows[-1][3].max() * 1e3:.1f} mV)")
    finally: b.off(); b.cmd("DB0.03", "MC1", "XH0")
    x = np.concatenate([r[1] - r[1].mean() for r in rows]); i = np.concatenate([r[2] for r in rows])
    A = np.c_[i, np.tile(np.eye(3), (len(rows), 1))]; c, *_ = np.linalg.lstsq(A, x, rcond=None); res = x - A @ c
    se = res.std() * np.sqrt(np.linalg.inv(A.T @ A)[0, 0]) if len(x) > 4 else float("nan")
    out(f"  R from the phase dividers: {c[0] * 1e3:.1f} +- {se * 1e3:.1f} mOhm per phase (LCR {M['r_lcr_ohm'] * 1e3:.0f}, "
        f"commanded-voltage slope {M['vector_r_ohm'] * 1e3:.0f}); residual {res.std() * 1e3:.1f} mV")
    np.savetxt(f"{a.log}.rdiv.csv", np.array([np.r_[r[0], r[1], r[2], r[3]] for r in rows]), delimiter=",", fmt="%.6g",
               header="u_V,ua_meas,ub_meas,uc_meas,ia,ib,ic,sem_a,sem_b,sem_c")
    if "comp" in R: b.cmd(f"D{R['comp']:.4f}")
    R["r_div"] = c[0]

def step_bemf(b):
    b.cmd("ME0"); time.sleep(3.0); res = []
    for k in range(3):
        _, d = ev_means(b)
        v = volts(d[:, 2:5] * 1e3); th = PP * d[:, 1]; uv = v[:, 0] - v[:, 1]
        A = np.c_[np.cos(th), np.sin(th), np.ones_like(th)]; c, *_ = np.linalg.lstsq(A, uv, rcond=None)
        w = np.polyfit(d[:, 0], d[:, 1], 1)[0]; amp = np.hypot(c[0], c[1]); fit = A @ c
        res.append((w, amp)); out(f"  {w:+.1f} rad/s: U-V {amp:.3f} V peak, fit rms {np.sqrt(np.mean((uv - fit) ** 2)):.3f} V")
        np.savetxt(f"{a.log}.bemf{k}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,u_adc/1e3,v_adc/1e3,w_adc/1e3,en")
        time.sleep(1.0)
    w, amp = np.array(res).T; k = abs(w) > 20
    if not k.any(): raise Stop("bemf: the bell turned slower than 20 rad/s")
    psi = np.mean(amp[k] / (np.sqrt(3) * PP * abs(w[k]))); kv = 60 / (2 * np.pi * np.sqrt(3) * PP * psi)
    out(f"  back-EMF: psi {1e3 * psi:.3f} mWb, KV {kv:.0f} rpm/V (peak line-line)" + (" (dividers NOT calibrated)" if "cal" not in R else ""))
    R.update(psi_bemf=psi, kv_bemf=kv)

FW = ["?"]   # firmware flashed by the sequence (result names)

def apply_voltages(b, s):
    """session voltages U into the firmware before each step (lost at each flash): designer L, bench EM"""
    if s in ("dvectors",): b.ask(f"L{U['vec']:.2f}", r"L [\d.]+", 2)
    elif s in ("align", "hold", "vstep", "wstep", "cstep", "deadtime", "rotate", "kv", "inertia", "verify", "deadtime_div", "rdiv", "cogging"):
        b.ask(f"EM{U['foc']:.2f},{U['align']:.2f}", r"EM foc[^\n]*\n", 2)

def step_flash(b, env):
    b.off()
    if a.mock: b.s.fw = env; FW[0] = env; out(f"  (mock) {env}"); return
    if a.sim: b.s.close(); FW[0] = env; b.open(); out(f"  (sim) {env} restarted"); return
    binf = os.path.join(a.fw, env, "firmware.bin")
    if not os.path.isfile(binf): raise Stop(f"missing {binf}")
    b.s.close()
    import subprocess
    r = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "dfu_cycle.py"),
                        binf, a.log + ".flash.txt", "eb", "quiet"], capture_output=True, text=True, errors="replace")
    out("  " + " | ".join(r.stdout.strip().splitlines()[-3:]))
    if r.returncode: raise Stop(f"flash {env}: dfu_cycle exit {r.returncode}")
    time.sleep(1.0); b.open(); FW[0] = env

def num(t, pat):
    m = re.search(pat, t); return float(m[1]) if m else float("nan")

def step_dstatus(b):
    t = b.ask("S", r"offsets V [^\n]*\n", 3)
    vb, vbb = num(t, r"vbus his (-?[\d.]+)"), num(t, r"bench gain (-?[\d.]+)")
    th, hi, lo = num(t, r"temp his (-?\d+)"), num(t, r"NTC high side (-?[\d.na]+)"), num(t, r"NTC low side (-?[\d.na]+)")
    off = [float(x) for x in re.search(r"offsets V ([-\d. ]+)", t)[1].split()[:3]]
    out(f"  {FW[0]}: Vbus {vb:.2f} V (his factor 23; meter 12.05 V on 23/12); temperature his table {th:.0f} C, "
        f"NTC to 3.3 V {hi:.1f} C, NTC to ground {lo:.1f} C; offsets " + " ".join(f"{1e3 * (o - 1.65):+.1f}" for o in off)
        + " mV from 1.65 V")
    if "nFAULT 1" not in t: raise Stop("DRV8323 nFAULT low")
    if hi >= 60: raise Stop(f"board temperature {hi}")
    R[f"{FW[0]}.vbus"] = vb; R[f"{FW[0]}.temp_his"] = th

def step_dnoise(b):
    for name, c in (("transistors off", "P"), ("50 % equal duty", "P0.5")):
        b.ask(c, r"P [^\n]*\n", 2); time.sleep(0.3)
        t = b.ask("N2000", r"W mean[^\n]*steps\s*\n", 6)
        st = {m[1]: (float(m[2]), float(m[3]), float(m[4])) for m in
              re.finditer(r"([UVW]) mean ([-+]?[\d.]+) sd ([\d.]+) .*?sd ([\d.]+) steps", t)}
        out(f"  {FW[0]} {name}: " + ", ".join(f"{k} mean {v[0]:+.1f} sd {v[1]:.1f} mA ({v[2]:.2f} steps)" for k, v in st.items()))
        R[f"{FW[0]}.noise_{'off' if c == 'P' else 'pwm'}_steps"] = float(np.mean([v[2] for v in st.values()]))
    b.cmd("P")

def step_dvectors(b):
    b.ask("T1000", r"T \d+", 2); worst = 0.0
    for ph in "UVW":
        t = b.ask(f"{ph}{U['vec']:.2f}", r"VEC [^\n]*\n", 5)
        f = re.search(r"VEC [UVW] ([^\n]*)", t)[1].split()
        i = np.array([float(x) for x in f[2:5]]); imax, reason = float(f[5]), f[7]
        if reason != "done": raise Stop(f"vector {ph}: {reason}")
        if abs(i["UVW".index(ph)]) < 0.3 and not a.dry: raise NeedVolt("vec", f"vector {ph}: {i['UVW'.index(ph)]:+.2f} A")
        if imax > a.imax: raise Stop(f"vector {ph}: {imax:.2f} A")
        k = "UVW".index(ph); others = [j for j in range(3) if j != k]
        ratio = [i[j] / (-i[k] / 2) for j in others]
        worst = max(worst, max(abs(r - 1) for r in ratio))
        out(f"  {FW[0]} vector {ph} {U['vec']:.2f} V: I " + " ".join(f"{x:+.3f}" for x in i) + f" A, sum {1e3 * i.sum():+.0f} mA, "
            + ", ".join(f"{'UVW'[j]}/(-I{ph}/2) {r:.3f}" for j, r in zip(others, ratio)) + f", peak {imax:.2f} A")
        time.sleep(0.3)
    R[f"{FW[0]}.vec_worst_ratio_err"] = worst

ZERO_EL = 3.7368   # PHOQUE_ENC_ZERO
STEP_FN = dict(vstep=step_vstep, cstep=step_cstep, wstep=step_wstep, vbus=step_vbus, hold=step_hold, status=step_status, zero=step_zero, align=step_align, deadtime=step_deadtime, rotate=step_rotate,
               kv=step_kv, kvrun=step_kvrun, qstep=step_qstep, inertia=step_inertia, tune=step_tune, verify=step_verify,
               phasecal=step_phasecal, outputs=step_outputs, adcnoise=step_adcnoise, deadtime_div=step_deadtime_div, rdiv=step_rdiv, bemf=step_bemf,
               dstatus=step_dstatus, cogging=step_cogging, dnoise=step_dnoise, dvectors=step_dvectors)
assert all(s in STEP_FN or s.startswith("flash:") for s in STEPS), STEPS
b = Board(a.port); good = False
out(f"session {STEPS}{' (dry)' if a.dry else ''}, port {b.s.port if hasattr(b.s, 'port') else 'mock'}")
out("plan: " + ", ".join(f"{k} {v:.2f} V" for k, v in PLAN.items()) + f", maximum {UMAX:.2f} V | go: {GO}")
try:
    b.off(); say(S["start"], wait=True)
    for s in STEPS:
        say(NAMES[s], wait=True); out(f"[{s}]")
        if s.startswith("flash:"): step_flash(b, s[6:]); say(S["ok"]); continue
        for tries in range(4):
            try:
                apply_voltages(b, s); STEP_FN[s](b); break
            except NeedVolt as e:
                b.off(); nxt = round(U[e.kind] + a.ustep, 2)
                if tries == 3 or nxt > KMAX[e.kind] + 1e-6: raise Stop(f"{e}; maximum {KMAX[e.kind]:.2f} V reached")
                out(f"  {e} -> {e.kind} {nxt:.2f} V, step again"); U[e.kind] = nxt
                say(RAISE.get(nxt, RAISE[None]), wait=True); time.sleep(1.0)
        say(S["ok"])
    good = True
except Stop as e: out(f"STOP: {e}")
finally:
    b.off(); b.cmd("M0", "XH0", "MVP0.5", "MVI10"); time.sleep(0.2); b.s.reset_input_buffer(); b.s.write(b"EI300\n"); time.sleep(0.6)
    out("after ME0: " + b.s.read(4096).decode(errors="replace").strip()); b.s.close()
    out("results: " + ", ".join(f"{k} {v:.4g}" for k, v in R.items() if np.isscalar(v)))
    out("voltages used: " + ", ".join(f"{k} {v:.2f} V" for k, v in U.items()) + " (plan: " + ", ".join(f"{k} {v:.2f}" for k, v in PLAN.items()) + ")")
    say(S["end"] if good else S["bad"], wait=True)
