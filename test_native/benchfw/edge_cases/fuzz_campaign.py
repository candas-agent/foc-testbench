#!/usr/bin/env python3
"""Random edge case campaign on the ideal plant (Candas1/simplefoc-work#107). Each seed draws a motor (hub / gimbal /
drone preset, R L KV J scaled 0.7-1.4), a sensor build (hall / encoder / sensorless), then 14 random steps: torque
mode, motion mode, target, enable / disable, bus voltage, load torque, loop pause, hall faults (hall build). The true
state of the model is checked at every 1 ms sample:
  nan        NaN / inf in the firmware values
  over       true current above 2x the current limit for more than 20 ms, current torque modes, closed loop
  stall      velocity mode, no load torque, target >= 20 % of the motor speed, true speed below 10 % of it,
             current >= 90 % of the limit, for more than 1 s
  runaway    velocity mode, no load torque, true speed above 1.5x the target (and above 20 % of the motor speed)
             for more than 1 s
  disabled   motor disabled, true current above half the limit for more than 20 ms while the rotor is slow
             (back-EMF below half the bus: no diode conduction expected)
Each anomaly is tagged with the steps of the 0.5 s before it. Run from test_native/benchfw:
  python3 edge_cases/fuzz_campaign.py <first seed> <n seeds> [workers] > out.txt
  python3 edge_cases/fuzz_campaign.py replay <seed>      # prints the script and the anomalies of one seed
Builds: simfw_sim-{hall,encoder,sensorless}_dev32 (32 bits, EXTRA_DEFS=-DBENCH_NO_DEADTIME, SimpleFOC dev)."""
import sys, os, random, subprocess, tempfile, json
import numpy as np
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from battery_common import MOT, IDEAL, SAFE

SENS = {'hall': './simfw_sim-hall_dev32', 'encoder': './simfw_sim-encoder_dev32',
        'sensorless': './simfw_sim-sensorless_dev32'}


def draw(seed):
    r = random.Random(seed)
    mot = r.choice(list(MOT))
    sens = r.choice(list(SENS))
    M = MOT[mot]
    p = dict(kv.split('=') for kv in M['p'].split())
    for k in ('R', 'Ld', 'kv', 'J'):
        p[k] = f"{float(p[k]) * r.uniform(0.7, 1.4):.4g}"
    p['Lq'] = p['Ld']
    lim = float(M['lim'][0][3:])
    vmax = M['sp'][1]
    steps = []
    st = dict(mt=2, mc=1, en=0, tgt=0.0)
    steps.append((['MT2', 'MC1', f'M{vmax * 0.3:.3g}', 'ME1'], 'start', 1.5))
    st.update(en=1, tgt=vmax * 0.3)
    for _ in range(14):
        k = r.choices(['target', 'mt', 'mc', 'en', 'vbus', 'load', 'pause', 'hall'], [5, 1.5, 1.5, 1.5, 1, 1, 1, 1.5 if sens == 'hall' else 0])[0]
        c = []
        if k == 'target':
            if st['mc'] == 0: v = r.choice([-1, -0.5, 0, 0.5, 1]) * lim
            elif st['mc'] == 2: v = r.choice([-20, -3, 0, 3, 20])
            else: v = r.choice([-1.2, -1, -0.5, -0.1, 0, 0.1, 0.5, 1, 1.2]) * vmax
            c = [f'M{v:.4g}']; st['tgt'] = v
        elif k == 'mt':
            m = r.choice([0, 1, 2]); c = [f'MT{m}']; st['mt'] = m
        elif k == 'mc':
            m = r.choice([0, 1, 1, 2]); c = [f'MC{m}']; st['mc'] = m
            if m == 0 and abs(st['tgt']) > lim: c.append(f'M{lim * 0.5:.3g}'); st['tgt'] = lim * 0.5
        elif k == 'en':
            if st['en']: d = r.choice([0.01, 0.1, 0.5]); c = ['ME0', f'@{d}', 'ME1']; k = f'reenable {d}'
            else: c = ['ME1']; st['en'] = 1
        elif k == 'vbus':
            v = float(p['vbus']) * r.choice([0.4, 0.6, 0.8, 1.0]); c = [f'set vbus={v:.3g}']
        elif k == 'load':
            J = float(p['J']); t = r.choice([0, 0, 0.2, 0.5]) * lim * (60 / (2 * 3.14159 * float(p['kv']))) * 1.5
            c = [f'set tl={t:.4g}']
        elif k == 'pause':
            L = r.choice([2000, 5000, 20000]); base = float(p['loop_us'])
            c = [f'set loop_us={L}', f'@{L * 1e-6 * 0.99:.4g}', f'set loop_us={base:g}']; k = f'pause {L / 1000:g}ms'
        elif k == 'hall':
            f = r.choice(['drop1', 'pulse', 'stuck', 'stuckback', 'drop1pc'])
            c = {'drop1': ['set hall_dropn=1'], 'pulse': [f'set hall_pulse={r.randint(0, 2)}'],
                 'stuck': [f'set hall_stuck_{r.choice("abc")}={r.randint(0, 1)}'],
                 'stuckback': ['set hall_stuck_b=1', '@0.3', 'set hall_stuck_b=-1'],
                 'drop1pc': ['set hall_drop=0.01']}[f]
            k = f'hall {f}'
        steps.append((c, k if k not in ('target', 'mt', 'mc') else f'{k} {" ".join(c)}', r.choice([0.3, 0.6, 1.0])))
    return mot, sens, p, lim, vmax, steps


def run(seed, keep=False):
    mot, sens, p, lim, vmax, steps = draw(seed)
    tr = os.path.join(tempfile.gettempdir(), f'fz_{os.getpid()}_{seed}.csv')
    cmds = ['ME0', 'XR1'] + SAFE + MOT[mot]['lim'] + [f'trace {tr} 1']
    sched = []  # (start time from the trace start, tag, state)
    t = 0.0
    st = dict(mt=2, mc=1, en=0, tl=0.0)
    for c, tag, d in steps:
        for x in c:
            if x.startswith('set tl='): st['tl'] = float(x[7:])
            if x.startswith('MT'): st['mt'] = int(x[2:])
            if x.startswith('MC'): st['mc'] = int(x[2:])
            if x == 'ME1': st['en'] = 1
        extra = sum(float(x[1:]) for x in c if x.startswith('@'))
        sched.append((t, tag, dict(st)))
        cmds += c + [f'@{d}']
        t += d + extra
    cmds += ['trace off', 'ME0']
    args = [SENS[sens]] + IDEAL + [f'{k}={v}' for k, v in p.items()]
    pr = subprocess.run(args, input='\n'.join(cmds) + '\n', capture_output=True, text=True, timeout=900)
    try:
        d = np.genfromtxt(tr, delimiter=',', names=True)
        os.remove(tr)
    except Exception as e:
        return seed, mot, sens, [('crash', 'no trace', 0, str(e)[:60])], steps
    tt = d['t'] - d['t'][0]
    idx = np.searchsorted([s[0] for s in sched], tt, side='right') - 1
    mt = np.array([sched[i][2]['mt'] for i in idx]); mc = np.array([sched[i][2]['mc'] for i in idx])
    tl = np.array([sched[i][2]['tl'] for i in idx])
    w = d['true_w']; ii = np.hypot(d['true_iq'], d['true_id']); en = d['enabled'] > 0; tg = d['target']
    an = []

    def runs(mask, min_s):
        out = []; s = None
        for k, m in enumerate(np.append(mask, False)):
            if m and s is None: s = k
            if not m and s is not None:
                if tt[k - 1] - tt[s] >= min_s: out.append((s, k - 1))
                s = None
        return out

    def tags(k):
        t0 = tt[k]
        return ' / '.join(s[1] for s in sched if t0 - 0.5 <= s[0] <= t0 + 0.001) or sched[idx[k]][1]
    vals = np.column_stack([d['velocity'], d['iq'], d['uq'], d['angle']])
    if not np.all(np.isfinite(vals)):
        k = int(np.argmax(~np.all(np.isfinite(vals), axis=1))); an.append(('nan', tags(k), tt[k], ''))
    closed = (mc != 3) & (mc != 4)
    for a, b in runs(en & closed & (mt >= 1) & (ii > 2 * lim), 0.02):
        an.append(('over', tags(a), tt[a], f'{ii[a:b + 1].max():.1f} A / {lim:g}'))
    for a, b in runs(en & (mc == 1) & (tl == 0) & (np.abs(tg) >= 0.2 * vmax) & (np.abs(w) < 0.1 * np.abs(tg)) & (ii >= 0.9 * lim), 1.0):
        an.append(('stall', tags(a), tt[a], f'{ii[a:b + 1].mean():.1f} A, {tt[b] - tt[a]:.1f} s'))
    for a, b in runs(en & (mc == 1) & (tl == 0) & (np.abs(w) > np.maximum(1.5 * np.abs(tg), 0.2 * vmax)), 1.0):
        an.append(('runaway', tags(a), tt[a], f'w {w[a:b + 1][np.argmax(np.abs(w[a:b + 1]))]:.0f} tgt {tg[a]:.3g}'))
    bemf = np.abs(w) * 60 / (2 * np.pi * float(p['kv'])) * np.sqrt(3)  # line-line peak ~ sqrt(3) phase peak
    for a, b in runs(~en & (ii > 0.5 * lim) & (bemf < 0.5 * d['vbus']), 0.02):
        an.append(('disabled', tags(a), tt[a], f'{ii[a:b + 1].max():.1f} A'))
    return seed, mot, sens, an, steps


if __name__ == '__main__':
    if sys.argv[1] == 'replay':
        seed = int(sys.argv[2]); s, mot, sens, an, steps = run(seed)
        print(mot, sens, draw(seed)[2])
        for c, tag, dd in steps: print(f'  {" ; ".join(c):40} {tag:30} then {dd} s')
        for a in an: print(' ', a)
        sys.exit()
    a0, n = int(sys.argv[1]), int(sys.argv[2]); nw = int(sys.argv[3]) if len(sys.argv) > 3 else os.cpu_count()
    with ProcessPoolExecutor(nw) as ex:
        for seed, mot, sens, an, steps in ex.map(run, range(a0, a0 + n)):
            print(json.dumps(dict(seed=seed, mot=mot, sens=sens, an=[list(map(lambda x: x if isinstance(x, str) else round(float(x), 3), a)) for a in an])), flush=True)
