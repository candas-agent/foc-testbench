#!/usr/bin/env python3
"""Candidate characterisation routines, checked on the board model against its true values (no board).

They only use bench commands and the dbg variables (ia, ib, uq, ud, iq, velocity), so the same procedures can run
on the board through RTT (tools/board_mem.py) once checked here.
  1. dead time + R: static voltage vector (MC4 open loop angle, MT0) at 6 angles x 2 directions x 6 amplitudes;
     fit u_ab = R i_ab + Clarke(g(ia), g(ib), g(ic)), g the loss of one phase (it grows with the
     current of each phase: the commutation is slow at low current). Gives R, Ud (plateau) and Ik (knee, the
     compensation threshold in amps).
  2. flux + sensor zero: closed loop velocity at 4 speeds (both directions); slopes of ud and uq over the
     electrical speed: psi = |slope|, angle error = atan2(-slope_d, slope_q) (R i, the dead time and the current
     offsets do not change with the speed and drop out of the slopes). Then MSE<zero corrected>, checked again.
  3. inertia: torque mode, steady speed, current steps up / down; fit w(t) - w(0) = (1/J) int (Kt iq - tc - B w) dt
     - b t over the steps (an integral, not the derivative of a noisy velocity; b absorbs a current sense bias) (friction from the steady speeds, measured iq: the current loop response is in the data).

  ./charac_new.py [--profile gd32f130|f103] [--hoff 20]
"""
import argparse, math, os
from concurrent.futures import ThreadPoolExecutor
import numpy as np
import charac_check as C

S3 = math.sqrt(3)


# ---- 1. dead time + R ---------------------------------------------------------------------------------------------
def g_loss(i, i0, shape):
    """per phase dead-time loss / Ud: 'comm' = finite commutation (node swings in Coss Vbus / i): 1 - i0 / (2|i|)
    above i0, linear below (continuous); 'tanh' = smooth sign"""
    if shape == 'tanh': return np.tanh(i / i0)
    a = np.abs(i)
    return np.sign(i) * np.where(a > i0, 1 - i0 / (2 * np.maximum(a, 1e-9)), a / (2 * i0))


def deadtime_fit(fw, prm, P, imax=2.0, shapes=('comm',)):
    """static vector: angles 0..50 deg el. (+180), amplitudes up to ~imax; returns R, Ud, Ik and the points"""
    u_hi = 0.485 * imax + 0.75 * (P['vbus'] * (P['dz'] / P['fpwm'] + P['tsw']) * P['fpwm'])  # rough: imax reached
    us = np.linspace(0.35 * u_hi, u_hi, 6)
    angles = [k * 10 for k in range(6)] + [180 + k * 10 for k in range(6)]
    s = C.BASE + ['DB0', 'MT0', 'MC4', 'M0', 'ME1', '@0.3']
    for a in angles:
        s += [f'M{math.radians(a) / C.PP:.5f}', 'DB0.6', '@0.4']  # move the vector at a low voltage
        for u in us:
            s += [f'DB{u:.3f}', '@0.25', 'TRACE', '@0.15', 'TRACEOFF']
    out, trs = C.run(fw, s + ['DB0', 'ME0'], prm, trace_ms=1)
    pts = []
    k = 0
    for a in angles:
        th = math.radians(a)  # open loop: Uq at the electrical angle th -> u_alpha = -U sin th, u_beta = U cos th
        for u in us:
            t = trs[k]; k += 1
            ia, ib = t['ia'].mean(), t['ib'].mean()
            pts.append((u, th, ia, ib, -ia - ib))
    pts = np.array(pts)
    best = None
    for shape, ik in [(sh, ik) for sh in shapes for ik in np.geomspace(0.02, 2.0, 120)]:   # nonlinear in Ik only: grid, R and Ud by linear least squares
        A, b = [], []
        for u, th, ia, ib, ic in pts:
            ga, gb, gc = g_loss(np.array([ia, ib, ic]), ik, shape)
            # Clarke (amplitude invariant): alpha = (2a - b - c) / 3, beta = (b - c) / sqrt3
            A.append([ia, (2 * ga - gb - gc) / 3]); b.append(-u * math.sin(th))
            A.append([(ib - ic) / S3, (gb - gc) / S3]); b.append(u * math.cos(th))
        A, b = np.array(A), np.array(b)
        x, res, *_ = np.linalg.lstsq(A, b, rcond=None)
        r = float(np.sum((A @ x - b) ** 2))
        if best is None or r < best[0]: best = (r, x[0], x[1], ik, shape)
    _, R, Ud, Ik, shape = best
    return dict(R=R, Ud=Ud, Ik=Ik, shape=shape, imax=float(np.max(np.abs(pts[:, 2:]))))


def true_loss(fw, P):
    """'true' dead-time plateau: the library calibration on an ideal sense (noise 0) with instant commutation"""
    return C.deadtime(fw, dict(noise=0, coss=0))['comp']


# ---- 2. flux + sensor zero ----------------------------------------------------------------------------------------
def flux_zero(fw, prm, pre, speeds=(3, 6, 9, -3, -6, -9)):
    _, trs = C.run(fw, C.closed_loop(pre, speeds, settle=5, meas=3), prm, trace_ms=2)
    we, ud, uq, err = [], [], [], []
    for t in trs:
        we.append(t['vel'].mean() * C.PP); ud.append(t['ud'].mean()); uq.append(t['uq'].mean())
        err.append(math.degrees(math.atan2(t['tid'].mean(), abs(t['tiq'].mean()))) * (1 if t['tiq'].mean() >= 0 else -1))
    sd, sq = np.polyfit(we, ud, 1)[0], np.polyfit(we, uq, 1)[0]
    psi = math.hypot(sd, sq)
    return dict(psi=psi, kv=1 / (psi * C.PP * S3 * 0.104719755), eps=math.degrees(math.atan2(-sd, sq)),
                true_err=float(np.mean(err)), sd=sd, sq=sq)


# ---- 3. inertia ---------------------------------------------------------------------------------------------------
def inertia_steps(fw, prm, pre, P, tc, B, kt=C.KT):
    """torque mode at ~4 rad/s (friction known): steps up (+1 x the friction current) and down (-0.6 x), 0.6 s each,
    back to the steady speed in between. Fit over all steps: w(t) - w(0) = (1/J) int_0^t (Kt iq - tc - B w) dt - b t
    (b: a current measurement bias, same sign in both step directions, while the torque integral changes sign)"""
    i0 = (tc + B * 4) / kt
    di = tc / kt
    settle = max(4, 3 * P['J'] / P['B'])
    s = list(pre) + ['MT2', 'MC0', f'M{i0 * 1.5:.4f}', 'ME1', '@1', f'M{i0:.4f}', f'@{settle:.0f}']
    for c in (i0 + di, i0 - 0.6 * di, i0 + di, i0 - 0.6 * di):
        s += [f'M{c:.4f}', 'TRACE', '@0.6', 'TRACEOFF', f'M{i0:.4f}', f'@{settle:.0f}']
    _, trs = C.run(fw, s + ['ME0'], prm, trace_ms=2)
    out = {}
    for w_key in ('vel', 'tw'):
        A, Y = [], []
        for t in trs:
            sg = np.sign(t['vel'].mean())
            w = np.abs(t[w_key]); iq = t['iq'] * sg
            dt = np.diff(t['t'], prepend=t['t'][0]); tt = t['t'] - t['t'][0]
            X = np.cumsum((kt * iq - tc - B * w) * dt)
            A.extend(np.c_[X, -tt][::5]); Y.extend((w - w[:10].mean())[::5])
        x = np.linalg.lstsq(np.array(A), np.array(Y), rcond=None)[0]
        out[w_key] = (1 / x[0], x[1] / x[0] / kt)   # J, current bias [A]
    return dict(J=out['vel'][0], Jt=out['tw'][0], bias=out['vel'][1])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--profile', default='gd32f130', choices=C.PROFILES)
    ap.add_argument('--fw')
    ap.add_argument('--hoff', type=float, default=20, help='hall shift for the zero routine [deg el.]')
    a = ap.parse_args()
    P = C.PROFILES[a.profile]
    fw = a.fw or os.path.join(C.HERE, P['fw'])
    init = P.get('init', [])
    pool = ThreadPoolExecutor(max_workers=os.cpu_count() or 4)
    print(f'# {a.profile} ({os.path.basename(fw)}): new routines vs the model\n')

    # 1. dead time + R, against the library routine
    j_true = pool.submit(true_loss, fw, P)
    j = {k: pool.submit(deadtime_fit, fw, prm, P) for k, prm in
         (('default noise', {}), ('noise 0', dict(noise=0)), ('offsets left a +0.05 b -0.03', dict(offa=0.05, offb=-0.03)))}
    j_lib = pool.submit(C.deadtime, fw, {})
    ud_true = j_true.result()
    print('| dead time + R | R [Ohm] | Ud [V] | knee [A] | max phase current [A] |\n|---|---|---|---|---|')
    print(f'| truth | {C.R + C.RDS:.3f} | {ud_true:.3f} (plateau: library fit, noise 0, coss 0) | - | - |')
    lib = j_lib.result()
    print(f'| library DC1.5 (default noise) | {lib["R"]:.3f} | {lib["comp"]:.3f} | DT default 0.2 | 1.5 |')
    for k, f in j.items():
        r = f.result()
        print(f'| new: static vector fit ({r["shape"]}), {k} | {r["R"]:.3f} | {r["Ud"]:.3f} | {r["Ik"]:.3f} | {r["imax"]:.2f} |')
    D = round(j['default noise'].result()['Ud'], 3)
    DT = round(j['default noise'].result()['Ik'], 3)

    # 2. flux + zero, then the corrected zero checked
    pre = C.BASE + init + [f'D{D}', f'DT{DT}']
    prm = dict(offa=0, offb=0, hoff=a.hoff)
    r1 = pool.submit(flux_zero, fw, prm, pre).result()
    z0 = C.num(r'zero el\. angle: ([\d.]+)', C.run(fw, pre + ['S'], prm)[0])  # the zero after the profile set-up (ST1: 0)
    res = {}
    for sgn in (1, -1):
        zc = z0 + sgn * math.radians(r1['eps'])
        res[sgn] = (zc, pool.submit(flux_zero, fw, prm, pre + [f'MSE{zc:.4f}']))
    print(f'\n| flux + zero (halls shifted {a.hoff:+.0f} deg el.) | KV | angle error routine [deg] | true angle error [deg] |\n|---|---|---|---|')
    print(f'| truth | {C.KV:.1f} | - | - |')
    print(f'| start-up zero {z0:.4f} | {r1["kv"]:.2f} | {r1["eps"]:+.1f} | {r1["true_err"]:+.1f} |')
    for sgn, (zc, f) in res.items():
        r = f.result()
        print(f'| MSE{zc:.4f} (zero {"+" if sgn > 0 else "-"} error) | {r["kv"]:.2f} | {r["eps"]:+.1f} | {r["true_err"]:+.1f} |')

    # 3. inertia: friction from the existing routine, then the steps
    prm0 = dict(offa=0, offb=0)
    pre0 = C.BASE + init + [f'D{D}', f'DT{DT}']
    fr = C.friction(fw, prm0, pre0, P)
    js = pool.submit(inertia_steps, fw, prm0, pre0, P, fr['tc'], fr['B'])
    jc = pool.submit(C.inertia, fw, prm0, pre0, fr['tc'], fr['B'])
    r, c = js.result(), jc.result()
    print(f'\n| inertia | J (firmware velocity) | J (true velocity) |\n|---|---|---|')
    print(f'| truth | {P["J"]} | {P["J"]} |')
    print(f'| coast-down (charac_check) | {c["J"]:.4f} | {c["Jtrue_w"]:.4f} |')
    print(f'| new: torque steps up / down, integral fit with a current bias term (bias {r["bias"] * 1000:+.1f} mA) | {r["J"]:.4f} | {r["Jt"]:.4f} |')
    print(f'\n(friction used: tc {fr["tc"]:.3f} Nm, B {fr["B"]:.4f}; compensation used D{D} DT{DT})')


if __name__ == '__main__':
    main()
