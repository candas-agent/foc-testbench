#!/usr/bin/env python3
"""Velocity PI vs ADRC (XD, virtual bench only) on the native firmware: transients, true velocity of the model.

  load step : steady 2 rad/s, braking load torque of 0.5 x the dry friction applied at once: largest dip of the
              200 ms mean [rad/s] and time after which it stays within 10 % of the target [s]
  (start and reversal on the 100 ms mean)
  start     : from rest (motor enabled at target 0, then the target 1 rad/s): time to 0.9 rad/s, overshoot
  reversal  : steady +2 rad/s, target -2: time to reach -1.8 rad/s

  ./adrc_compare.py [--profile f103|gd32f130]      (each case: mean of 3 noise seeds)
"""
import argparse, os
from concurrent.futures import ThreadPoolExecutor
import numpy as np
import charac_check as C

CFG = {
    'f103': dict(base=['ST1', 'SV5', 'D0.38', 'DT0.2', 'MVP0.2', 'MVI0.3', 'MVF0.01'], ff=0.25),
    'gd32f130': dict(base=['D0.6', 'MVP0.2', 'MVI0.3', 'MVF0.01'], ff=0.10),
}


def smooth(t, w, ms=50):
    k = max(1, int(ms / (1000 * np.median(np.diff(t)))))
    return np.convolve(w, np.ones(k) / k, 'same')


def scenario(fw, setup, P, seed=12345):
    prm = dict(seed=seed)
    s0 = C.BASE + setup + ['MT2', 'MC1']
    # load step
    _, (a,) = C.run(fw, s0 + ['M2', 'ME1', '@5', 'TRACE', '@0.5', f'set tl={0.5 * P["tc"]}', '@3', 'TRACEOFF', 'ME0'], prm, trace_ms=1)
    t, w = a['t'], smooth(a['t'], np.abs(a['tw']), 200)
    t0 = t[0] + 0.5
    after = t >= t0
    ok = (t > t[0] + 0.1) & (t < t[-1] - 0.1)  # the 200 ms mean is not valid at the ends of the trace
    after = after & ok
    dip = 2 - w[after].min()
    out = np.where(after & (np.abs(w - 2) > 0.2))[0]
    rec = (t[out[-1]] - t0) if len(out) else 0.0
    # start from rest
    _, (b,) = C.run(fw, s0 + ['M0', 'ME1', '@1', 'TRACE', 'M1', '@3', 'TRACEOFF', 'ME0'], prm, trace_ms=1)
    tb, wb = b['t'] - b['t'][0], smooth(b['t'], b['tw'], 100)
    i = np.where(wb >= 0.9)[0]
    t_start = tb[i[0]] if len(i) else float('nan')
    over = wb.max() - 1
    # reversal
    _, (c,) = C.run(fw, s0 + ['M2', 'ME1', '@5', 'TRACE', 'M-2', '@3', 'TRACEOFF', 'ME0'], prm, trace_ms=1)
    tc_, wc = c['t'] - c['t'][0], smooth(c['t'], c['tw'], 100)
    j = np.where(wc <= -1.8)[0]
    t_rev = tc_[j[0]] if len(j) else float('nan')
    return dip, rec, t_start, over, t_rev


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--profile', default='f103', choices=CFG)
    a = ap.parse_args()
    P = C.PROFILES[a.profile]
    fw = os.path.join(C.HERE, P['fw'])
    base, b0 = CFG[a.profile]['base'], C.KT / P['J']
    cases = {
        'PI (soft, as on the bench)': base,
        f'PI + friction ff XF{CFG[a.profile]["ff"]}': base + [f'XF{CFG[a.profile]["ff"]}'],
        'ADRC 5,40': base + [f'XD5,40,{b0:.1f}'],
        'ADRC 10,40': base + [f'XD10,40,{b0:.1f}'],
        f'ADRC 10,40 + friction ff XF{CFG[a.profile]["ff"]}': base + [f'XD10,40,{b0:.1f}', f'XF{CFG[a.profile]["ff"]}'],
        'ADRC 10,40, J +30 %': base + [f'XD10,40,{b0 / 1.3:.1f}'],
        'ADRC 10,40, J -30 %': base + [f'XD10,40,{b0 / 0.7:.1f}'],
    }
    pool = ThreadPoolExecutor(max_workers=os.cpu_count() or 4)
    seeds = (12345, 2, 3)
    fut = {k: [pool.submit(scenario, fw, v, P, sd) for sd in seeds] for k, v in cases.items()}
    print(f'# {a.profile}: true velocity, mean of 3 noise seeds, b0 = Kt/J = {b0:.1f}, load step 0.5 x tc = {0.5 * P["tc"]:.3f} Nm\n')
    print('| control | load step at 2 rad/s: dip [rad/s] / back within 10 % [s] | start 0 -> 1 rad/s: time to 0.9 [s] / overshoot | reversal +2 -> -2: time to -1.8 [s] |')
    print('|---|---|---|---|')
    for k, f in fut.items():
        dip, rec, ts, ov, tr = np.mean([x.result() for x in f], axis=0)
        print(f'| {k} | {dip:.2f} / {rec:.2f} | {ts:.2f} / {ov:+.2f} | {tr:.2f} |')


if __name__ == '__main__':
    main()
