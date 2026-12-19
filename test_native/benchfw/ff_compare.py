#!/usr/bin/env python3
"""Feed-forward on the slow F103 loop (505 us), virtual bench only: does it make up for the slow MCU?

Same scenarios on the F103 6427 model (simfw_f103_cal: board 6427, calibrated current sense), true motor state:
  current  locked rotor, torque mode iq 0 -> 0.6 A (F103 torque target max 0.74): true iq rise 10-90 % [ms], overshoot [%], RMS error 0-50 ms [A]
  torque   torque mode 0.6 A from rest for 0.5 s (back-EMF grows to ~3 V): mean iq shortfall 0.1-0.5 s [A]
  vstep    velocity 0 -> 3 -> -3 rad/s: rise 10-90 % [s], overshoot [%], RMS error of the 50 ms mean, last 0.5 s
  vramp    velocity profile 0 -> 4 rad/s (8 rad/s^2), hold, -> -4: RMS speed error along the profile [rad/s]
  load     steady 2 rad/s, braking torque 0.5 x dry friction at once: largest dip of the 100 ms mean [rad/s]
  ripple   steady 2 rad/s: true speed sd [rad/s] and true iq sd [A]
  angle    position ramp at 2 rad/s (bench V command, angle mode): RMS lag of the true angle after 0.5 s [mrad]

Configurations (columns): feed-forward on the slow loop, and the same motor on a fast MCU (loop 100 us) with the
same gains, then with the current loop retuned for it (300 Hz instead of 100 Hz).
  ./ff_compare.py [--fw ./simfw_f103_cal] [--seeds 3] [--jobs 4]
"""
import argparse, math, os, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
COLS = ('t en fault ia ib ic iq id uq ud angle vel sens hall tia tib tid tiq tw tang obs shaft target vb').split()
KV, PP, J, TC = 17.17, 15, 0.0057, 0.177          # model (simfw.cpp F103 profile)
KT = 1.5 * PP / (KV * math.sqrt(3) * math.pi / 30) / PP   # [Nm/A]
IF_FRIC = round(TC / KT, 3)                        # friction feed-forward [A]
BASE = ['XT0', 'XS0', 'XI0', 'D0.38', 'DT0.2', 'MVP0.2', 'MVI0.3', 'MVF0.01', 'MT2']
BW300 = ['MQP0.695', 'MQI313.6', 'MDP0.695', 'MDI313.6', 'XL0.000106']   # tuneCurrentController(300 Hz)

CONFIGS = {   # name: (model params, firmware lines, current feed-forward along velocity profiles)
    'slow':            ({}, ['XK0'], False),
    'slow +U(bemf)':   ({}, ['XK1'], False),
    'slow +U(bemf,Ri)': ({}, ['XK2'], False),
    'slow +I':         ({}, ['XK0', f'XF{IF_FRIC}'], True),
    'slow +U +I':      ({}, ['XK2', f'XF{IF_FRIC}'], True),
    'fast same gains': ({'loop_us': 100, 'loop_comp_us': 6}, ['XK0'], False),
    'fast 300 Hz':     ({'loop_us': 100, 'loop_comp_us': 6}, ['XK0'] + BW300, False),
}


def run(fw, lines, prm, trace_ms=1):
    with tempfile.TemporaryDirectory() as d:
        script, files = [], []
        for l in lines:
            if l == 'TRACE':
                files.append(os.path.join(d, f'tr{len(files)}.csv')); script.append(f'trace {files[-1]} {trace_ms}')
            else:
                script.append('trace off' if l == 'TRACEOFF' else l)
        sp = os.path.join(d, 's.txt')
        open(sp, 'w').write('\n'.join(script + ['quit']) + '\n')
        args = [fw, f'script={sp}'] + [f'{k}={v}' for k, v in prm.items()]
        subprocess.run(args, capture_output=True, text=True, timeout=900)
        out = []
        for f in files:
            a = np.loadtxt(f, delimiter=',', skiprows=1, ndmin=2)
            out.append({c: a[:, i] for i, c in enumerate(COLS)})
        return out


def mean_win(t, x, ms):
    k = max(1, int(round(ms / (1000 * np.median(np.diff(t))))))
    return np.convolve(x, np.ones(k) / k, 'same')


def rise(t, y, y0, y1):
    s = np.sign(y1 - y0)
    a = np.where(s * (y - y0) >= 0.1 * abs(y1 - y0))[0]
    b = np.where(s * (y - y0) >= 0.9 * abs(y1 - y0))[0]
    if not len(a) or not len(b): return float('nan')
    return t[b[0]] - t[a[0]]


def profile(lines_ff, vmax=4.0, acc=8.0, dt=0.01, hold=1.0):
    """velocity target every dt: 0 -> vmax -> hold -> -vmax -> hold; returns (script lines, times, targets)"""
    seg = [(0, vmax, vmax / acc), (vmax, vmax, hold), (vmax, -vmax, 2 * vmax / acc), (-vmax, -vmax, hold)]
    lines, ts, vs, t = [], [], [], 0.0
    for v0, v1, dur in seg:
        n = int(round(dur / dt))
        a = (v1 - v0) / dur
        if lines_ff: lines.append(f'XU1,{J * a / KT:.4f}')
        for k in range(n):
            v = v0 + (v1 - v0) * (k + 1) / n
            lines += [f'M{v:.4f}', f'@{dt}']; ts.append(t + (k + 1) * dt); vs.append(v)
        t += dur
    if lines_ff: lines.append('XU1,0')
    return lines, np.array(ts), np.array(vs)


# the calibrated build reads the model's currents exactly with these sense errors (CS_SHUNT 0.0108 / 0.0114 against
# the model's 0.008): the current loop metrics then compare with the true iq, without the board's gain residue
EXACT_CS = {'gaina': 0.0108 / 0.008 - 1, 'gainb': 0.0114 / 0.008 - 1}


def scenarios(fw, prm, fwl, iff):
    prm = dict(EXACT_CS, **prm)
    s0 = BASE + fwl
    r = {}
    # current step, locked rotor
    (a,) = run(fw, s0 + ['set locked=1', 'MC0', 'M0', 'ME1', '@0.3', 'TRACE', 'M0.6', '@0.1', 'TRACEOFF', 'ME0'], prm, 0.05)
    t = a['t'] - a['t'][0]
    r['cur_rise_ms'] = 1000 * rise(t, a['tiq'], 0, 0.6)
    r['cur_over_%'] = 100 * (a['tiq'].max() / 0.6 - 1)
    r['cur_rms_A'] = float(np.sqrt(np.mean((a['tiq'][t < 0.05] - 0.6) ** 2)))
    # torque mode while accelerating
    (a,) = run(fw, s0 + ['MC0', 'M0', 'ME1', '@0.5', 'TRACE', 'M0.6', '@0.5', 'TRACEOFF', 'ME0'], prm)
    t = a['t'] - a['t'][0]; m = t > 0.1
    r['torq_short_A'] = float(np.mean(0.6 - a['tiq'][m]))
    r['torq_w_end'] = float(a['tw'][-50:].mean())
    # velocity steps
    (a,) = run(fw, s0 + ['MC1', 'M0', 'ME1', '@1', 'TRACE', 'M3', '@1.5', 'M-3', '@1.5', 'TRACEOFF', 'ME0'], prm)
    t = a['t'] - a['t'][0]; w = mean_win(t, a['tw'], 50)
    u, d = t < 1.5, t >= 1.5
    r['vstep_rise_s'] = rise(t[u], w[u], 0, 3)
    r['vstep_over_%'] = 100 * (w[u].max() / 3 - 1)
    r['vrev_rise_s'] = rise(t[d] - 1.5, w[d], 3, -3)
    r['vstep_end_err'] = float(np.sqrt(np.mean(np.r_[(w[(t > 1.0) & (t < 1.45)] - 3), (w[t > 2.5] + 3)] ** 2)))
    # velocity profile
    pl, pt, pv = profile(iff)
    (a,) = run(fw, s0 + ['MC1', 'M0', 'ME1', '@1', 'TRACE'] + pl + ['TRACEOFF', 'ME0'], prm)
    t = a['t'] - a['t'][0]; w = mean_win(t, a['tw'], 20)
    tgt = mean_win(t, a['target'], 20)              # the firmware's target (each script line costs a loop)
    r['vramp_rms'] = float(np.sqrt(np.mean((w - tgt)[t > 0.02] ** 2)))
    # load step and ripple at 2 rad/s
    (a, b) = run(fw, s0 + ['MC1', 'M2', 'ME1', '@4', 'TRACE', '@3', 'TRACEOFF', 'TRACE', '@0.5', f'set tl={0.5 * TC}',
                           '@2', 'TRACEOFF', 'ME0'], prm)
    r['rip_w_sd'] = float(np.std(a['tw'])); r['rip_iq_sd'] = float(np.std(a['tiq']))
    t = b['t'] - b['t'][0]; w = mean_win(t, b['tw'], 100)
    r['load_dip'] = float(2 - w[(t > 0.5) & (t < t[-1] - 0.1)].min())
    # position ramp
    (a,) = run(fw, s0 + ['MC1', 'M0', 'ME1', '@1', 'TRACE', 'V2', '@3', 'TRACEOFF', 'VO', 'ME0'], prm)
    t = a['t'] - a['t'][0]
    lag = a['target'] - a['shaft']          # firmware's view (sensor) ...
    th = np.unwrap(a['tang']); th -= th[0]
    k = th[-1] / (a['shaft'][-1] - a['shaft'][0]) if a['shaft'][-1] != a['shaft'][0] else 1.0
    lag_true = (a['target'] - a['target'][0]) - th / k   # ... and true angle (mechanical)
    m = t > 0.5
    r['ang_lag_mrad'] = 1000 * float(np.sqrt(np.mean(lag_true[m] ** 2)))
    r['ang_lag_mean'] = 1000 * float(np.mean(lag[m]))
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--fw', default=os.path.join(HERE, 'simfw_f103_cal'))
    ap.add_argument('--seeds', type=int, default=3)
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--configs', nargs='*', default=list(CONFIGS))
    ap.add_argument('--vpi', default='0.2,0.3', help='velocity PI P,I (bench soft PI 0.2,0.3; default 0.4,1)')
    ap.add_argument('--angle-novff', action='store_true', help='add a slow configuration without the ramp velocity ff')
    a = ap.parse_args()
    p, i = a.vpi.split(',')
    BASE[BASE.index('MVP0.2')] = f'MVP{p}'; BASE[BASE.index('MVI0.3')] = f'MVI{i}'
    cfgs = {k: CONFIGS[k] for k in a.configs}
    if a.angle_novff:
        cfgs['slow, no vel ff'] = ({}, ['XK0', 'XU0'], False)
    jobs = [(n, s) for n in cfgs for s in range(a.seeds)]
    with ThreadPoolExecutor(a.jobs) as ex:
        res = list(ex.map(lambda j: scenarios(a.fw, dict(cfgs[j[0]][0], seed=1000 + j[1]), cfgs[j[0]][1], cfgs[j[0]][2]), jobs))
    keys = list(res[0])
    print(f'Kt {KT:.3f} Nm/A, friction ff {IF_FRIC} A, velocity PI {a.vpi}; mean of {a.seeds} seeds')
    print('| metric | ' + ' | '.join(cfgs) + ' |')
    print('|---|' + '---|' * len(cfgs))
    for k in keys:
        row = [np.nanmean([res[i][k] for i, j in enumerate(jobs) if j[0] == n]) for n in cfgs]
        print(f'| {k} | ' + ' | '.join(f'{v:.3g}' for v in row) + ' |')


if __name__ == '__main__':
    main()
