#!/usr/bin/env python3
"""
Low speed campaigns of the STM32F103 board (docs/test-log.md, 2026-11-20) replayed on the native firmware with
sim_lowspeed.py: 17 bench rows (stalls, interval cv, iq sd, true speed; iq mean at +-3 rad/s), printed side by side
with an error score (log stalls, iq sd / 0.05 A, speed / 2 %). Needs the four F103 builds (README.md):
simfw_f103-dev_dev (SimpleFOC dev ae7b3ad), simfw_f103-dev_decay (b691018), simfw_f103_dt (d0f4aa3),
simfw_f103_combo (d0f4aa3 + b691018), drivers dev 1f67e02.

  ./lowspeed_compare.py                                  # board profile defaults
  ./lowspeed_compare.py J,tc "[0.0035,0.004]" "[0.1,0.12]" B=0.003   # grid over model parameters
"""
import sys, itertools, math, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sim_lowspeed import campaign, pi_setup
FW = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'simfw_f103')
COMP = ['DM0', 'D0.38', 'DT0.2']
SOFT = COMP + pi_setup('0.2/0.3/0.01')
# bench (F103, 2026-11-20): stalls, cv, iq sd, true v (None: not measured); iq mean for the 3 rad/s rows
REF = [
  ('dev',   FW + '-dev_dev',   [],   [(2, 10), (-2, 10), (5, 8)], {2: (24, .89, .42, 1.85), -2: (22.5, .89, .42, 1.84), 5: (None, .40, .14, 4.99)}),
  ('decay', FW + '-dev_decay', [],   [(2, 10), (-2, 10)], {2: (12, .80, .30, 1.835), -2: (4.2, .58, .26, 1.89)}),
  ('comp',  FW + '_dt',        COMP, [(2, 10), (-2, 10)], {2: (1.0, .46, .26, 1.87), -2: (2.0, .47, .25, None)}),
  ('combo', FW + '_combo',     COMP, [(2, 10), (-2, 10), (1, 15), (-1, 15)], {2: (0, .24, .17, 1.98), -2: (0, .24, .17, 1.98), 1: (11, .84, .27, .85), -1: (7.7, .76, .24, .86)}),
  ('combo P.2 I1', FW + '_combo', COMP + pi_setup('0.2/1/0.01'), [(1, 15)], {1: (12, .86, .19, .93)}),
  ('combo soft', FW + '_combo', SOFT, [(1, 15), (-1, 15), (2, 10)], {1: (3.9, .55, .16, .96), -1: (6.0, .65, .17, .95), 2: (0, .23, .15, 1.99)}),
  ('combo soft 3', FW + '_combo', SOFT, [(3, 12), (-3, 12)], {3: ('iq', .275), -3: ('iq', -.267)}),
]
def score(params):
    err, lines = 0, []
    for name, fw, setup, targets, ref in REF:
        r = campaign(fw, targets, 3, setup, params)
        for tg, _ in targets:
            b, a = ref[tg], r[tg]
            if a['faults'] or a['iq_sd'][0] != a['iq_sd'][0]:
                err += 10; lines.append(f'{name} {tg:+g}: FAULT'); continue
            if b[0] == 'iq':
                e = ((a['iq_mean'][0] - b[1]) / 0.05)**2; err += e
                lines.append(f'{name} {tg:+g}: iq mean {a["iq_mean"][0]:.3f}/{b[1]}  e {e:.1f}'); continue
            s, cv, iq, tv = a['stalls'][0], a['cv'][0], a['iq_sd'][0], a['true_v'][0]
            e = ((math.log1p(s) - math.log1p(b[0]))**2 if b[0] is not None else 0) + ((iq - b[2]) / 0.05)**2 \
                + (((tv - b[3]) / abs(tg) / 0.02)**2 if b[3] else 0)
            err += e
            lines.append(f'{name} {tg:+g}: stalls {s:4.1f}/{b[0]} cv {cv*100:3.0f}/{b[1]*100:3.0f} iq {iq:.2f}/{b[2]:.2f} v {tv:.2f}/{b[3]}  e {e:.1f}')
    return err, lines
if __name__ == '__main__':
    if len(sys.argv) < 2:
        e, lines = score([])
        print(f"== board profile defaults: err {e:.1f}")
        for l in lines: print('   ', l)
        sys.exit(0)
    keys = sys.argv[1].split(',')
    vals = [eval(x) for x in sys.argv[2:2 + len(keys)]]
    extra = sys.argv[2 + len(keys):]
    for v in itertools.product(*vals):
        p = [f'{k}={x}' for k, x in zip(keys, v)] + extra
        e, lines = score(p)
        print(f"== {' '.join(p)}: err {e:.1f}", flush=True)
        for l in lines: print('   ', l, flush=True)
