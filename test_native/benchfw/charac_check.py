#!/usr/bin/env python3
"""Checks the characterisation routines of the bench firmware against the model's true values (no board).

Runs the native firmware (./build.sh) on the board model, one fresh start per measurement, and compares:
  1. current offsets  XO (re-centre, open loop 0 V)            truth: offa, offb (left after the start-up calibration)
  2. dead time        DC1.5 (compensation [V], Est. R)         truth: Vbus (td + tsw) fpwm, R + rds
  3. R, L             XM<V>[,<comp>] (characteriseMotor)       truth: R + rds, Ld = Lq
  4. sensor zero      SA, then closed loop 5 rad/s             truth: angle error = atan2(true id, true iq) (id* = 0)
  5. KV               closed loop at 3 speeds, uq vs we        truth: kv (single point and slope of uq over we)
  6. friction         torque mode, steady speed at 4 currents  truth: tc, B   (Kt from the true KV)
  7. inertia          zero torque coast-down (MC0 M0)          truth: J       (with the measured tc)
then repeats 4-7 with one upstream step left wrong (offsets not re-centred, no dead-time compensation, sensor
zero off by 20 deg el.) to see what each error does downstream.

  ./charac_check.py [--fw ./simfw] [--profile gd32f130|f103] [--quick]
"""
import argparse, math, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
# true model values per profile (simfw.cpp defaults: SIM_MECH J, tc, B; SIM_TSW; SIM_VBUS; R 0.48, rds = CS_SHUNT 0.008 on the R_ds_on boards, L)
PROFILES = {
    'gd32f130': dict(fw='simfw', J=0.01, tc=0.05, B=0.002, tsw=0.75e-6, vbus=26.0, fpwm=16000, dz=0.01335),
    # F103: as the page's "Hall F103 (table)": measured hall table, SV5 observer, soft velocity PI
    'f103': dict(fw='simfw_f103_combo', J=0.004, tc=0.12, B=0.003, tsw=0.5e-6, vbus=26.0, fpwm=16000, dz=0.01335,
                 init=['ST1', 'SV5', 'MVP0.2', 'MVI0.3']),
}
R, RDS, L, KV, PP = 0.48, 0.008, 0.36858e-3, 17.0, 15  # RDS: R_ds_on boards, = CS_SHUNT (simfw rds_sense)
PSI = 1 / (KV * math.sqrt(3) * 0.104719755) / PP   # rotor flux [Wb], as plant.cpp (ext/arduino-foc-sim/sim/model)
KT = 1.5 * PP * PSI                                # torque constant [Nm/A]
BASE = ['XT0', 'XS0', 'XI0']                        # page start-up: no run timeout / overspeed / overcurrent cut
COLS = 't en fault ia ib ic iq id uq ud angle vel sens hall tia tib tid tiq tw tang'.split()


def run(fw, lines, params=None, trace_ms=None):
    """Runs the firmware with a script; each 'TRACE' ... 'TRACEOFF' writes one CSV trace. -> (log, [traces])"""
    with tempfile.TemporaryDirectory() as d:
        script, files = [], []
        for l in lines:
            if l == 'TRACE':
                files.append(os.path.join(d, f'tr{len(files)}.csv')); script.append(f'trace {files[-1]} {trace_ms}')
            else:
                script.append('trace off' if l == 'TRACEOFF' else l)
        sp = os.path.join(d, 's.txt')
        open(sp, 'w').write('\n'.join(script + ['quit']) + '\n')
        args = [fw, f'script={sp}'] + [f'{k}={v}' for k, v in (params or {}).items()]
        out = subprocess.run(args, capture_output=True, text=True, timeout=900).stdout
        tr = []
        for f in files:
            a = np.loadtxt(f, delimiter=',', skiprows=1, ndmin=2)
            tr.append({c: a[:, i] for i, c in enumerate(COLS)})
        return out, tr


def num(pat, s, n=1):
    m = re.findall(pat, s)
    if not m: return [float('nan')] * n if n > 1 else float('nan')
    m = m[-1]
    return [float(x) for x in m] if isinstance(m, tuple) else float(m)


# ---- the routines -----------------------------------------------------------------------------------------------
def offsets(fw, prm):
    out, _ = run(fw, BASE + ['DB0', 'MC4', 'MT0', 'ME1', '@0.05', 'XO', 'ME0'], prm)
    return dict(zip(('a', 'b'), num(r'offset error removed \[A\]: a (-?[\d.]+) b (-?[\d.]+)', out, 2)))


def deadtime(fw, prm):
    out, _ = run(fw, BASE + ['DC1.5', '@0.2'], prm)
    return dict(comp=num(r'Measured compensation \[V\]: (-?[\d.]+)', out), R=num(r'Est\. R: (-?[\d.]+)', out))


def charac(fw, prm, v, comp=0):
    # as on the bench (2026-11-22): motor enabled in torque mode, target 0
    out, _ = run(fw, BASE + ['MT2', 'MC0', 'M0', 'ME1', '@0.5', f'XM{v},{comp}' if comp else f'XM{v}', '@0.2', 'ME0'], prm)
    r = num(r'characterise: result (-?\d+), R \[Ohm\] (-?[\d.]+), Ld \[mH\] (-?[\d.nainf]+), Lq \[mH\] (-?[\d.nainf]+)', out, 4)
    return dict(res=r[0], R=r[1], Ld=r[2], Lq=r[3])


def closed_loop(pre, speeds, settle=6, meas=4):
    """script: closed loop velocity (foc_current) at each speed, trace of the last meas seconds of each"""
    s = list(pre) + ['MT2', 'MC1', f'M{speeds[0]}', 'ME1']
    for v in speeds:
        s += [f'M{v}', f'@{settle}', 'TRACE', f'@{meas}', 'TRACEOFF']
    return s + ['ME0']


def zero_and_kv(fw, prm, pre, speeds=(3, 6, 9)):
    """angle error at each speed, KV from one point (highest speed) and from the uq / we slope"""
    _, trs = run(fw, closed_loop(pre, speeds), prm, trace_ms=2)
    res = dict(err=[], kv1=[], w=[], uq=[])
    for t in trs:
        tid, tiq = t['tid'].mean(), t['tiq'].mean()
        res['err'].append(math.degrees(math.atan2(tid, abs(tiq))) * (1 if tiq >= 0 else -1))
        we = abs(t['vel'].mean()) * PP
        uq = abs(t['uq'].mean()) - R * abs(t['iq'].mean())
        res['w'].append(we); res['uq'].append(uq); res.setdefault('wt', []).append(abs(t['tw'].mean()) * PP)
        res['kv1'].append(1 / (uq / we * PP * math.sqrt(3) * 0.104719755) if we > 0 else float('nan'))
    slope = np.polyfit(res['w'], res['uq'], 1)[0]
    res['kv_slope'] = 1 / (slope * PP * math.sqrt(3) * 0.104719755)
    res['vel_err'] = 100 * (res['w'][-1] / res['wt'][-1] - 1)   # firmware vs true velocity at the top speed [%]
    return res


def friction(fw, prm, pre, P, kt=KT):
    """torque mode: steady speed at 4 currents (speeds ~2..8 rad/s with the true values), fit kt*iq = tc + B w"""
    cur = [(P['tc'] + P['B'] * w) / KT for w in (2, 4, 6, 8)]
    s = list(pre) + ['MT2', 'MC0', f'M{cur[-1] * 1.5:.3f}', 'ME1', '@1']
    settle = max(6, 6 * P['J'] / P['B'])
    for c in cur:
        s += [f'M{c:.4f}', f'@{settle:.0f}', 'TRACE', '@4', 'TRACEOFF']
    _, trs = run(fw, s + ['ME0'], prm, trace_ms=5)
    w, i = [], []
    for t in trs:
        w.append(abs(t['vel'].mean())); i.append(abs(t['iq'].mean()))
    B, tc = np.polyfit(w, kt * np.array(i), 1)
    return dict(tc=tc, B=B, w=w)


def inertia(fw, prm, pre, tc_est, B_est):
    """velocity 8 rad/s, then torque mode target 0: coast-down, fit a = -(tc + B w - Kt iq) / J"""
    s = list(pre) + ['MT2', 'MC1', 'M8', 'ME1', '@6', 'MC0', 'M0', 'TRACE', '@6', 'TRACEOFF', 'ME0']
    _, trs = run(fw, s, prm, trace_ms=2)
    t = trs[0]
    # the current PI lags the falling back-EMF: iq is not 0 during the coast-down (~0.017 A, 16 % of the friction
    # on the GD32F130 model), so its torque, from the measured iq, is in the fit
    sgn = np.sign(np.mean(t['vel']))
    iq = t['iq'] * sgn
    return dict(J=_coast(t['t'], np.abs(t['vel']), iq, tc_est, B_est), Jtrue_w=_coast(t['t'], np.abs(t['tw']), iq, tc_est, B_est))


def _coast(tt, w, iq, tc_est, B_est):
    k = 25  # 50 ms mean, then the slope over 100 ms
    ws = np.convolve(w, np.ones(k) / k, 'valid'); ts = tt[k // 2: k // 2 + len(ws)]
    iqs = np.convolve(iq, np.ones(k) / k, 'valid')
    m = ws > 0.5
    a = np.gradient(ws, ts)
    sel = m & (np.arange(len(ws)) % 10 == 0)
    if sel.sum() < 5: return float('nan')
    # -a = (tc + B w - Kt iq) / J: least squares of J over the points, with the estimated friction
    f = tc_est + B_est * ws[sel] - KT * iqs[sel]
    return float(np.sum(f * f) / np.sum(f * -a[sel]))


# ---- report -------------------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--profile', default='gd32f130', choices=PROFILES)
    ap.add_argument('--fw', help='firmware (default: the profile\'s native build)')
    ap.add_argument('--quick', action='store_true', help='skip the error propagation runs')
    a = ap.parse_args()
    P = PROFILES[a.profile]
    fw = a.fw or os.path.join(HERE, P['fw'])
    vdt = P['vbus'] * (P['dz'] / P['fpwm'] + P['tsw']) * P['fpwm']
    print(f'# {a.profile} ({os.path.basename(fw)}): R {R + RDS:.3f} Ohm, L {L * 1e3:.3f} mH, KV {KV:.1f}, '
          f'Kt {KT:.3f} Nm/A, J {P["J"]}, tc {P["tc"]} Nm, B {P["B"]}, dead-time voltage Vbus(td+tsw)fpwm {vdt:.3f} V\n')
    pool = ThreadPoolExecutor(max_workers=os.cpu_count() or 4)

    # 1-3: static routines, with and without current noise / offsets
    jobs = {
        'XO, offsets a +0.05 b -0.03': pool.submit(offsets, fw, dict(offa=0.05, offb=-0.03)),
        'XO, same, noise 0': pool.submit(offsets, fw, dict(offa=0.05, offb=-0.03, noise=0)),
        'DC1.5': pool.submit(deadtime, fw, {}),
        'DC1.5, noise 0': pool.submit(deadtime, fw, dict(noise=0)),
        'DC1.5, noise 0, coss 0 (ideal commutation)': pool.submit(deadtime, fw, dict(noise=0, coss=0)),
        'DC1.5, offsets a +0.05 b -0.03': pool.submit(deadtime, fw, dict(offa=0.05, offb=-0.03)),
    }
    # XM<V>,<comp>: the library applies the compensation only in motor_ready, characteriseMotor runs in
    # motor_calibrating: the option has no effect (same numbers)
    for v, c in ((0.8, 0), (0.8, round(vdt, 2)), (1.5, 0)):
        jobs[f'XM{v}' + (f',{c}' if c else '')] = pool.submit(charac, fw, {}, v, c)
        jobs[f'XM{v}' + (f',{c}' if c else '') + ', noise 0'] = pool.submit(charac, fw, dict(noise=0), v, c)
    nodt = dict(tsw=-P['dz'] / P['fpwm'], coss=0)  # the switching delay cancels the dead time: ideal inverter
    jobs['XM0.8, no dead time'] = pool.submit(charac, fw, nodt, 0.8)
    jobs['XM0.8, no dead time, noise 0'] = pool.submit(charac, fw, dict(nodt, noise=0), 0.8)
    print('| routine | result | truth |\n|---|---|---|')
    for k, j in jobs.items():
        r = j.result()
        if k.startswith('XO'):
            print(f'| {k} | removed a {r["a"]:+.4f} b {r["b"]:+.4f} A | a +0.0500 b -0.0300 |')
        elif k.startswith('DC'):
            print(f'| {k} | comp {r["comp"]:.3f} V, Est. R {r["R"]:.3f} | {vdt:.3f} V (high current), R {R + RDS:.3f} |')
        else:
            print(f'| {k} | result {r["res"]:.0f}, R {r["R"]:.3f}, Ld {r["Ld"]:.3f}, Lq {r["Lq"]:.3f} mH | R {R + RDS:.3f} '
                  f'(formula 2R/1.5: {2 * (R + RDS) / 1.5:.3f}), L {L * 1e3:.3f} mH |')

    # 4-7: the chain, right and with one upstream error
    comp = round(jobs['DC1.5'].result()['comp'], 3)
    good = P.get('init', []) + [f'D{comp}']
    cases = {'all steps right (D from DC1.5, true zero)': (dict(offa=0, offb=0), good)}
    if not a.quick:
        cases.update({
            'offsets not re-centred (a +0.05 b -0.03)': (dict(offa=0.05, offb=-0.03), good),
            'no dead-time compensation (D0)': (dict(offa=0, offb=0), P.get('init', []) + ['D0']),
            'sensor zero 20 deg el. off (halls shifted, no SA)': (dict(offa=0, offb=0, hoff=20), good),
            'sensor zero 20 deg el. off, then SA': (dict(offa=0, offb=0, hoff=20), good + ['SA', '@0.3']),
        })
    print(f'\n| upstream state | angle error [deg el.] 3/6/9 rad/s | KV 1 point / slope | velocity error at 9 rad/s | tc [Nm] | B | J (true speed) |\n|---|---|---|---|---|---|---|')
    print(f'| truth | 0 | {KV:.1f} | 0 | {P["tc"]} | {P["B"]} | {P["J"]} |')
    fut = {k: (pool.submit(zero_and_kv, fw, prm, BASE + pre), pool.submit(friction, fw, prm, BASE + pre, P)) for k, (prm, pre) in cases.items()}
    for k, (fz, ff) in fut.items():
        z, fr = fz.result(), ff.result()
        j = inertia(fw, cases[k][0], BASE + cases[k][1], fr['tc'], fr['B'])
        print(f'| {k} | {" / ".join(f"{e:+.1f}" for e in z["err"])} | {z["kv1"][-1]:.1f} / {z["kv_slope"]:.1f} | '
              f'{z["vel_err"]:+.1f} % | {fr["tc"]:.3f} | {fr["B"]:.4f} | {j["J"]:.4f} ({j["Jtrue_w"]:.4f}) |')


if __name__ == '__main__':
    main()
