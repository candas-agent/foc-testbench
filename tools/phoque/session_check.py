"""Is a Phoque2 bench session complete and readable? Run right after session.py, before the owner leaves the bench (#124).

  python tools/phoque/session_check.py <log> [<log2> ...]

Reads <log> (steps asked, steps reached, results line) and its CSV files; no board access. For each step: files there, enough samples,
no NaN, time increasing without holes, motor enabled where it must be. Then the values measured several ways side by side (dead time,
KV) and the motor values against the reference ones. Exit code 1 when something is missing (a step to run again), 0 otherwise; a value out of
its range is printed as `a verifier` (to look at: may be the board, not the measurement) and does not change the exit code."""
import sys, os, re, glob
import numpy as np

# step: ((file part, number of files, fewest samples, motor enabled at some point), ...), results the step must leave
FILES = dict(
    outputs=((), ("out_slope_u", "out_slope_v", "out_slope_w")),
    vstep=((("vstep_up", 6, 700, 1), ("vstep_down", 6, 700, 1)), ("vstep_up_tau_us", "vstep_down_tau_us")),
    qstep=((("qstep_p", 5, 700, 1), ("qstep_m", 5, 700, 1)), ("lq_uH",)),
    kvrun=((("kvrun_+", 3, 700, 1), ("kvrun_-", 3, 700, 1), ("kvrun", 1, 6, None)), ("kv_applied", "inv_err_V", "inv_err_per_rad_s")),
    cstep=((("cstep_fwd", 3, 300, 1), ("cstep_rev", 3, 300, 1)), ("cstep_tau_us",)),
    rotate=((("rotate_fwd", 1, 400, 1), ("rotate_rev", 1, 400, 1)), ("rotate",)),
    kv=((("kv_fwd", 1, 400, 1), ("kv_rev", 1, 400, 1)), ("kv_board",)),
    wstep=((("wstep_fwd", 1, 400, 1), ("wstep_rev", 1, 400, 1)), ()),
    inertia=((("inertia_fwd", 6, 100, 1), ("inertia_rev", 6, 100, 1)), ("J", "tc")),
    cogging=((("cogging_fwd", 1, 400, 1), ("cogging_rev", 1, 400, 1), ("cogging_profile", 1, 360, None)), ("cog14",)),
    tune=((), ("P", "I")), verify=((("verify_fwd", 1, 400, 1), ("verify_rev", 1, 400, 1)), ("verify",)),
    adcnoise=((("adcnoise_EC", 2, 700, None),), ("noise_off_mA", "noise_pwm_mA")),
    deadtime_div=((("deadtime_div", 1, 3, None),), ("ud_div",)), deadtime=((), ("comp",)), hold=((), ("hold", "hold_lo", "hold_hi")))
# motor values, whatever the supply voltage: low, high, reference (12 V session without the module + scope, 23/12)
REF = dict(J=(7e-5, 1.1e-4, "8.3e-05 (corrige du frottement)"), tc=(0.012, 0.020, "0.016"), cog14=(0.40, 0.58, "0.49"), kv_board=(250, 335, "294 a l'oscilloscope"),
           rotate=(0, 0.6, "0.40"), noise_off_mA=(0, 40, "20"), noise_pwm_mA=(0, 40, "18"), zero_err_deg=(-6, 6, "0"),
           kv_applied=(280, 308, "294 a l'oscilloscope"), lq_uH=(9, 20, "12.7 a 13.2 lus par la meme etape sur le modele (LCR 16.5)"))

def check(log):
    bad, look = [], []; t = open(log, encoding="utf-8", errors="replace").read()
    t = t[t.rindex("session ["):]   # last run written in this log
    steps = re.findall(r"'([^']+)'", t[:t.index("]")]); began = re.findall(r"^\S+ \[([\w:]+)\]", t, re.M)
    m = re.search(r"results: ([^\n]*)", t); R = {}
    for x in (m[1].split(", ") if m else []):
        k, _, v = x.rpartition(" ")
        try: R[k] = float(v)
        except ValueError: pass
    stop = re.search(r"STOP: ([^\n]*)", t)
    print(f"== {os.path.basename(log)}: {len(began)} etapes commencees sur {len(steps)}" + (f" ; ARRET : {stop[1]}" if stop else ""))
    if not m: bad.append("fin de seance absente du journal")
    if stop: bad.append(f"arret pendant [{began[-1] if began else '?'}]")
    for s in steps:
        if s not in began: bad.append(f"{s} : pas faite"); continue
        if s in ("vstep", "qstep", "deadtime_div") and "hold_ext" in R: print(f"  {s} : sautee, prevu quand la seconde montee a servi"); continue
        for part, n, rows, en in FILES.get(s, ((), ()))[0]:
            fs = sorted(glob.glob(glob.escape(f"{log}.{part}") + ("*.csv" if n > 1 else ".csv")))
            if len(fs) < n: bad.append(f"{s} : {len(fs)} fichier(s) {part} sur {n}")
            for f in fs:
                name = os.path.basename(f)[len(os.path.basename(log)) + 1:]
                try: d = np.loadtxt(f, delimiter=",", ndmin=2)
                except ValueError as e: bad.append(f"{s} : {name} illisible ({str(e)[:50]})"); continue
                if len(d) < rows: bad.append(f"{s} : {name} n'a que {len(d)} points (au moins {rows})"); continue
                if not np.isfinite(d).all(): bad.append(f"{s} : {name} contient des valeurs vides"); continue
                if part in ("cogging_profile", "deadtime_div", "kvrun"): continue
                dt = np.diff(d[:, 0])
                if (dt <= 0).any() or dt.max() > 5 * np.median(dt): bad.append(f"{s} : {name} a un trou dans le temps")
                if en and not (d[:, 5] > 0).any(): bad.append(f"{s} : {name} moteur jamais actif")
        for k in FILES.get(s, ((), ()))[1]:
            if not np.isfinite(R.get(k, np.nan)): bad.append(f"{s} : resultat {k} absent")
    for k, (lo, hi, ref) in REF.items():
        if k in R:
            ok = lo <= R[k] <= hi; print(f"  {k:13} {R[k]:<10.4g} reference {ref}" + ("" if ok else "   <- a verifier"))
            if not ok: look.append(k)
    # dead time: library calibration, dividers, and the ramp (threshold on a phase axis = 4/3 of the loss per phase)
    dead = {n: R[k] for n, k in (("calibration", "comp"), ("tensions de phase", "ud_div")) if k in R}
    if "hold_lo" in R and "hold_hi" in R: dead["montee lente"] = 0.75 * (R["hold_lo"] - 0.8 * (R["hold_hi"] - R["hold_lo"]) / 1.2)
    if dead:
        v = list(dead.values()); gap = (max(v) - min(v)) / np.mean(v)
        print("  temps mort [V] : " + ", ".join(f"{k} {x:.3f}" for k, x in dead.items()) + (f" ; ecart {100 * gap:.0f} %" if len(v) > 1 else ""))
        if gap > 0.15: look.append("temps mort (les methodes ne concordent pas)")
    print("  MANQUE : " + " ; ".join(bad) if bad else "  Complet : toutes les etapes et tous les fichiers sont la et lisibles.")
    if look: print("  A verifier : " + ", ".join(look))
    return not bad

if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"): sys.exit(__doc__)
    sys.exit(0 if all([check(x) for x in sys.argv[1:]]) else 1)
