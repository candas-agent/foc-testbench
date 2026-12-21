"""Phoque2 (#124) THE MOTOR TURNS: one bench session as ONE named sequence (one go line, CLAUDE.md 2026-12-22).
Each step starts only if the previous one succeeded; any failed step, board protection (overcurrent 4 A, overspeed,
wrong direction, heartbeat, 30 s run timeout, DRV8323 fault) or tool limit (3.8 A, --vmax) stops the sequence with ME0.

Steps (--steps, in this order):
  status    DRV8323 without fault, board temperature, bus voltage (nothing moves)
  phasecal  back-EMF dividers (U PA0, V PA1, W PA3) calibrated: the 3 phases at the same duty 10..90 % (EC, no current,
            motor disabled), divider reading against duty x Vbus -> gain / offset per phase
  adcnoise  current sense offsets (start-up calibration, EO) and noise, motor disabled (nothing moves): phase currents logged (EN) with the transistors off,
            then with the 3 phases at 50 % duty (EC0.5, no current: PWM running as in a run); sd in mA and in ADC steps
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
  tune      velocity PI from J and Kt: P = J wc / Kt, I = P wc / 4, wc = 2 pi --fc (capped at the tested P2 / I40)
  verify    2 rad/s each way with the tuned PI, speed ripple against `rotate`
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
p.add_argument("log"); p.add_argument("--port", default="COM7")
p.add_argument("--steps", default="status,adcnoise,phasecal,zero,deadtime,deadtime_div,rotate,kv,inertia,tune,verify")
p.add_argument("--speeds", default="3,5,7,9"); p.add_argument("--hold", type=float, default=5.0)
p.add_argument("--ej-amps", type=float, default=2.0); p.add_argument("--ej-ms", type=int, default=400)
p.add_argument("--ej-vmax", type=float, default=8.0); p.add_argument("--ej-period", type=int, default=250)
p.add_argument("--fc", type=float, default=10.0, help="velocity loop bandwidth [Hz] for `tune`")
p.add_argument("--vmax", type=float, default=12.0); p.add_argument("--imax", type=float, default=3.8)
p.add_argument("--dry", action="store_true"); p.add_argument("--no-voice", action="store_true")
a = p.parse_args()
STEPS = a.steps.split(",")
SPEEDS = [float(x) for x in a.speeds.split(",")]
assert max(SPEEDS) <= 9 and a.hold * len(SPEEDS) < 26 and 0 < abs(a.ej_amps) <= 3 and a.ej_vmax <= 9 and a.ej_ms <= 1000
NAMES = dict(status="Vérification de la carte.", zero="Zéro de l'encodeur.", align="Alignement de l'encodeur, le moteur bouge.",
             deadtime="Mesure du temps mort, le moteur va bouger un peu.", rotate="Rotation lente dans les deux sens.",
             kv="Mesure du KV, le moteur va tourner de plus en plus vite.", inertia="Mesure de l'inertie, lancers et roues libres.",
             tune="Calcul du réglage de vitesse.", adcnoise="Mesure du bruit de mesure du courant, le moteur ne bouge pas.", phasecal="Calibration des mesures de tension de phase, le moteur ne bouge pas.",
             deadtime_div="Temps mort mesuré par les tensions de phase, le moteur bouge un peu.",
             bemf="Fais tourner la cloche à la perceuse, maintenant, pendant quinze secondes.", verify="Rotation lente avec le nouveau réglage.")
S = dict(ok="Étape réussie.", bad="Étape ratée, séquence arrêtée, moteur coupé.", end="Séquence terminée, moteur coupé.",
         start="Début de la séquence.")
if a.dry or a.no_voice:
    say = lambda *x, **k: None
else:
    from speech import Speaker
    say = Speaker(); say.prepare([NAMES[s] for s in STEPS] + list(S.values()))
log = open(a.log, "a", encoding="utf-8")
def out(s):
    s = time.strftime("%H:%M:%S ") + s; print(s, flush=True); log.write(s + "\n"); log.flush()

class Stop(RuntimeError): pass

class Board:
    def __init__(self, port):
        import serial
        self.s = serial.Serial(port, 115200, timeout=0.02)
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
        """board log (ED) -> array t_s, pos_rad, a, b, c, en (a, b, c: iq A, uq V, target for EL / EJ)"""
        t = self.ask("ED", r"EL_END", 30)
        rows = [l.split(",") for l in t.split("EL_BEGIN")[1].split("EL_END")[0].strip().splitlines()[1:]]
        d = np.array(rows, dtype=float)
        if not len(d): raise Stop("empty board log")
        return np.c_[d[:, 0] * 1e-6, d[:, 1] * 2 * np.pi / CPR, d[:, 2:5] * 1e-3, d[:, 5]]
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

def drive(b, name, targets, hold, period_us, gains):
    """closed loop velocity, plateaus `targets` [rad/s] of `hold` s each, board log -> data"""
    b.cmd("ME0", "M0", "MC1", f"MVP{gains[0]}", f"MVI{gains[1]}", f"EL{period_us}", "XH1")
    if not a.dry: b.cmd("ME1")
    peak = 0.0
    try:
        for v in targets: b.cmd(f"M{v}"); peak = max(peak, b.watch(hold))
    finally: b.off(); b.cmd("M0", "XH0")
    d = b.dump(); np.savetxt(f"{a.log}.{name}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,iq_A,uq_V,target,en")
    return d, peak

def ripple(name, d, peak):
    v = speed(d); k = (d[:, 0] > d[0, 0] + 1.5) & ~np.isnan(v); v, t = v[k], d[k, 0]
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

def step_zero(b): out("  " + b.ask("EZ", r"direction: -?\d", 5).strip().replace("\n", " | "))
def step_align(b): out("  " + b.ask("EA", r"direction: -?\d", 30).strip().replace("\n", " | ")[-300:])

def step_deadtime(b):
    t = b.ask("DC2", r"Ratio to[^\n]*\n", 30); u = float(re.search(r"Measured compensation \[V\]: ([\d.]+)", t)[1])
    m = re.search(r"R[^\n]*?([\d.]+) ?(Ohm|ohm|Ω)", t)
    out(f"  compensation {u:.4f} V" + (f", R {m[1]} Ohm" if m else "") + " | " + t.strip().splitlines()[-1])
    if not 0.1 < u < 0.4: raise Stop(f"compensation {u} V out of 0.1-0.4")
    R["comp"] = u; b.cmd(f"D{u:.4f}")

def step_rotate(b, gains=(1, 20), name="rotate"):
    sd = []
    for sg in (1, -1):
        d, peak = drive(b, f"{name}_{'fwd' if sg > 0 else 'rev'}", [2.0 * sg], 8.0, 10000, gains)
        sd.append(ripple(f"{name} {'+' if sg > 0 else '-'}", d, peak)); time.sleep(0.7)
    R[name] = float(np.mean(sd))

def step_kv(b):
    res = []
    for sg in (1, -1):
        d, peak = drive(b, f"kv_{'fwd' if sg > 0 else 'rev'}", [sg * v for v in SPEEDS], a.hold, 25000, (1, 20))
        t0 = d[0, 0]
        for j, v in enumerate(SPEEDS):   # plateau j: from 1.5 s after its start to its end
            k = (d[:, 0] > t0 + j * a.hold + 1.5) & (d[:, 0] < t0 + (j + 1) * a.hold - 0.1) & (d[:, 5] > 0)
            if k.sum() < 20: raise Stop(f"plateau {sg * v}: {k.sum()} samples")
            w = np.polyfit(d[k, 0], d[k, 1], 1)[0]; res.append((w, d[k, 3].mean(), d[k, 2].mean()))
            out(f"  w {w:+.2f} rad/s Uq {res[-1][1]:+.4f} V Iq {res[-1][2]:+.3f} A")
        out(f"  peak {peak:.2f} A"); time.sleep(1.0)
    w, u, i = np.array(res).T
    A = np.c_[w * PP, np.sign(w), i]; c, *_ = np.linalg.lstsq(A, u, rcond=None)
    psi = c[0]; kv = 60 / (2 * np.pi * np.sqrt(3) * PP * psi); kt = 1.5 * PP * psi
    out(f"  psi {1e3 * psi:.3f} mWb, U0 {c[1]:+.3f} V, R {c[2]:.3f} Ohm -> KV {kv:.0f} rpm/V (peak line-line), Kt {kt:.4f} N.m/A, "
        f"friction Iq {np.mean(abs(i)):.2f} A")
    if not 100 < kv < 600: raise Stop(f"KV {kv:.0f} not plausible")
    R.update(kt=kt, kv=kv, psi=psi)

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
    for sg in (1, -1):
        b.cmd("ME0", "M0", "XH0"); b.s.reset_input_buffer()
        if a.dry: out("  dry: EJ skipped"); return
        b.cmd(f"EL{a.ej_period}"); b.cmd(f"EJ{sg * a.ej_amps:.2f},{a.ej_ms},{a.ej_vmax}")
        t = b.read(r"EJ done[^\n]*\n", 10); out("  " + re.search(r"EJ done[^\n]*", t)[0])
        if "protection" in t: raise Stop("EJ stopped by a protection")
        d = b.dump(); runs.append(d)
        np.savetxt(f"{a.log}.inertia_{'fwd' if sg > 0 else 'rev'}.csv", d, delimiter=",", fmt="%.6g", header="t_s,pos_rad,iq_A,uq_V,target,en")
        v = speed(d, 0.004); out(f"  {'+' if sg > 0 else '-'}: {len(d)} samples over {d[-1, 0] - d[0, 0]:.3f} s, top speed {np.nanmax(abs(v)):.1f} rad/s, "
                                  f"driven {np.sum(d[:, 5] > 0)} / coast {np.sum(d[:, 5] == 0)} samples"); time.sleep(0.7)
    J, tc, rel, n = fit_inertia(runs, R["kt"])
    out(f"  J {J:.3e} kg.m2, friction {tc:.4f} N.m ({tc / R['kt']:.2f} A), rel. residual {rel:.2f}, {n} windows")
    if not J > 0: raise Stop(f"J {J} not plausible")
    R.update(J=J, tc=tc)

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
            time.sleep(0.2); adc, _ = ev_means(b); pts.append((float(m[1]), adc))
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
    if np.any(abs(g / ADC_NOM[0] - 1) > 0.1) or max(rms) > 0.1: raise Stop("divider calibration out of +-10 % or not linear")
    R["cal"] = (g, o)

LSB_MA = 3.3 / 4096 / (0.003 * 40) * 1e3   # one ADC step [mA]: 3 mOhm shunt, gain 40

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
    if "cal" not in R: raise Stop("deadtime_div needs phasecal first")
    rows = []
    b.cmd("ME0", "XH1", "MC4", "MT0", "D0", "MLV1", "DB0")
    t = b.ask("MMG6", r"angle: (-?[\d.]+)", 2); ang = float(re.search(r"angle: (-?[\d.]+)", t)[1])
    b.cmd(f"M{ang:.4f}")
    if not a.dry: b.cmd("ME1")
    try:
        for u in (0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6):
            b.cmd(f"DB{u}"); b.watch(0.4)
            e = b.ask("EU", r"U [^\n]*\n", 2); x = [float(v) for v in re.search(r"U ([^\n]*)", e)[1].split()]
            if x[-1] == 0 and not a.dry: raise Stop("motor disabled by the board")
            adc, _ = ev_means(b, "EW"); vm = volts(adc); ucmd, cur = np.array(x[:3]), np.array(x[4:7])
            if max(abs(cur)) > a.imax: raise Stop(f"current {max(abs(cur)):.2f} A")
            rows.append((u, ucmd, vm, cur))
            out(f"  {u:.2f} V: I " + " ".join(f"{c:+.2f}" for c in cur) + " A, commanded - measured "
                + " ".join(f"{d:+.3f}" for d in ucmd - vm) + " V")
    finally: b.off(); b.cmd("DB0.03", "MC1", "XH0")
    # line-to-line differences remove the common error; loss per phase against its current sign
    loss = np.array([(r[1] - r[2]) - (r[1] - r[2]).mean() for r in rows]); cur = np.array([r[3] for r in rows])
    big = abs(cur) > 1.0
    if big.sum() < 3: raise Stop("deadtime_div: no phase above 1 A")
    ud = np.mean(loss[big] * np.sign(cur[big]))
    out(f"  dead-time loss per phase (|i| > 1 A, line-to-line referenced): {ud:.3f} V; calibration DC2: {R.get('comp', float('nan')):.3f} V")
    np.savetxt(f"{a.log}.deadtime_div.csv", np.array([np.r_[r[0], r[1], r[2], r[3]] for r in rows]), delimiter=",", fmt="%.5g",
               header="u_V,ua_cmd,ub_cmd,uc_cmd,ua_meas,ub_meas,uc_meas,ia,ib,ic")
    if "comp" in R: b.cmd(f"D{R['comp']:.4f}")
    R["ud_div"] = ud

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

STEP_FN = dict(status=step_status, zero=step_zero, align=step_align, deadtime=step_deadtime, rotate=step_rotate,
               kv=step_kv, inertia=step_inertia, tune=step_tune, verify=step_verify,
               phasecal=step_phasecal, adcnoise=step_adcnoise, deadtime_div=step_deadtime_div, bemf=step_bemf)
assert all(s in STEP_FN for s in STEPS), STEPS
b = Board(a.port); good = False
out(f"session {STEPS}{' (dry)' if a.dry else ''}")
try:
    b.off(); say(S["start"], wait=True)
    for s in STEPS:
        say(NAMES[s], wait=True); out(f"[{s}]"); STEP_FN[s](b); say(S["ok"])
    good = True
except Stop as e: out(f"STOP: {e}")
finally:
    b.off(); b.cmd("M0", "XH0", "MVP0.5", "MVI10"); time.sleep(0.2); b.s.reset_input_buffer(); b.s.write(b"EI300\n"); time.sleep(0.6)
    out("after ME0: " + b.s.read(4096).decode(errors="replace").strip()); b.s.close()
    out("results: " + ", ".join(f"{k} {v:.4g}" for k, v in R.items() if np.isscalar(v)))
    say(S["end"] if good else S["bad"], wait=True)
