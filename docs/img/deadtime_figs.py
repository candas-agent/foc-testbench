import numpy as np
W, H = 400, 300
CSS = """<style>
.viz-root{--surface-1:#ffffff;--text-primary:#191919;--text-secondary:#666666;--grid:#e6e6e6;--dead:#f2f2f2;
--s1:#257de0;--s2:#f47230;--s3:#00b894;font-family:system-ui,-apple-system,Segoe UI,sans-serif;background:var(--surface-1);margin:0}
text{fill:var(--text-primary)} .sec{fill:var(--text-secondary)} body{margin:0}
</style>"""
def page(svg): return f"<!DOCTYPE html><html><head><meta charset='utf-8'>{CSS}</head><body class='viz-root'>{svg}</body></html>"
def path(xs, ys, sx, sy): return "M" + " L".join(f"{sx(x):.1f},{sy(y):.1f}" for x, y in zip(xs, ys))

# ---- A: node voltage during the dead time
V, C, td, vf = 26.0, 5e-9, 1.58e-6, 0.8
L, R, T, B = 44, 12, 62, 252
x0, x1, y0, y1 = -0.4, 2.3, -3, 29
sx = lambda t: L + (t - x0) / (x1 - x0) * (W - L - R)
sy = lambda v: B - (v - y0) / (y1 - y0) * (B - T)
def node(i):
    t = np.linspace(x0, x1, 600) * 1e-6
    v = np.where(t < 0, V, np.maximum(V - i / C * t, -vf))
    v = np.where(t >= td, 0.0, v)
    return t * 1e6, v
s = [f"<svg width='{W}' height='{H}' viewBox='0 0 {W} {H}' xmlns='http://www.w3.org/2000/svg'>"]
s.append(f"<text x='{L-36}' y='18' font-size='13' font-weight='600'>Point milieu pendant le temps mort</text>")
s.append(f"<text x='{L-36}' y='34' font-size='11' class='sec'>courant sortant de la phase, MOSFET haut coupé à t = 0</text>")
s.append(f"<rect x='{sx(0):.1f}' y='{T}' width='{sx(td*1e6)-sx(0):.1f}' height='{B-T}' fill='var(--dead)'/>")
s.append(f"<text x='{(sx(0)+sx(td*1e6))/2:.1f}' y='{T+12}' font-size='10' class='sec' text-anchor='middle'>temps mort (1,6 µs)</text>")
for v in (0, 13, 26):
    s.append(f"<line x1='{L}' x2='{W-R}' y1='{sy(v):.1f}' y2='{sy(v):.1f}' stroke='var(--grid)' stroke-width='1'/>")
    s.append(f"<text x='{L-6}' y='{sy(v)+4:.1f}' font-size='10' class='sec' text-anchor='end'>{v} V</text>")
for t in (0, 1, 2):
    s.append(f"<text x='{sx(t):.1f}' y='{B+14}' font-size='10' class='sec' text-anchor='middle'>{t} µs</text>")
# intended (no dead time effect): stays high until the low side turns on
s.append(f"<path d='M{sx(x0):.1f},{sy(V):.1f} L{sx(td*1e6):.1f},{sy(V):.1f} L{sx(td*1e6):.1f},{sy(0):.1f} L{sx(x1):.1f},{sy(0):.1f}' fill='none' stroke='var(--text-secondary)' stroke-width='1.5' stroke-dasharray='4 3'/>")
lab = []
for i, col, name in ((1.0, 'var(--s1)', '1 A'), (0.2, 'var(--s2)', '0,2 A'), (0.05, 'var(--s3)', '0,05 A')):
    t, v = node(i)
    # lost area (between the dashed line and the curve) for this current, light tint
    s.append(f"<path d='{path(t, v, sx, sy)}' fill='none' stroke='{col}' stroke-width='2'/>")
tl = [(0.13, 'var(--s1)', '1 A : chute immédiate'), (0.62, 'var(--s2)', '0,2 A'), (1.6, 'var(--s3)', '0,05 A : n’arrive pas en bas')]
s.append(f"<text x='{sx(0.17):.1f}' y='{sy(3):.1f}' font-size='11'>1 A</text>")
s.append(f"<text x='{sx(0.66):.1f}' y='{sy(8):.1f}' font-size='11'>0,2 A</text>")
s.append(f"<text x='{sx(1.62):.1f}' y='{sy(14):.1f}' font-size='11'>0,05 A</text>")
s.append(f"<text x='{sx(1.65):.1f}' y='{sy(27.5):.1f}' font-size='10' class='sec'>voulu</text>")
s.append(f"<text x='{L-36}' y='{H-14}' font-size='10.5' class='sec'>Perte = surface entre « voulu » et la courbe : toute la</text>")
s.append(f"<text x='{L-36}' y='{H-2}' font-size='10.5' class='sec'>case à 1 A, environ la moitié à 0,2 A, peu à 0,05 A.</text>")
s.append("</svg>")
open('dt_a.html', 'w').write(page("".join(s)))

# ---- B: lost voltage vs current
Ud, i0 = 0.72, 0.09
L, R, T, B = 40, 14, 66, 240
x0, x1, y0, y1 = 0, 0.6, 0, 0.8
sx = lambda x: L + (x - x0) / (x1 - x0) * (W - L - R)
sy = lambda v: B - (v - y0) / (y1 - y0) * (B - T)
a = np.linspace(0, 0.6, 400)
phys = np.where(a < i0, Ud * a / (2 * i0), Ud * (1 - i0 / (2 * np.maximum(a, 1e-9))))
r1 = np.minimum(a / i0, 1) * Ud
r2 = np.minimum(a / (2.2 * i0), 1) * Ud
s = [f"<svg width='{W}' height='{H}' viewBox='0 0 {W} {H}' xmlns='http://www.w3.org/2000/svg'>"]
s.append(f"<text x='4' y='18' font-size='13' font-weight='600'>Tension perdue (et compensée) selon le courant</text>")
for k, (col, name) in enumerate((('var(--s1)', 'perte réelle'), ('var(--s2)', 'rampe, seuil = i0'), ('var(--s3)', 'rampe, seuil 2,2 × i0'))):
    xx = 4 + k * 128
    s.append(f"<line x1='{xx}' x2='{xx+14}' y1='34' y2='34' stroke='{col}' stroke-width='3'/><text x='{xx+18}' y='38' font-size='10.5'>{name}</text>")
s.append(f"<rect x='{sx(0.05):.1f}' y='{T}' width='{sx(0.15)-sx(0.05):.1f}' height='{B-T}' fill='var(--dead)'/>")
s.append(f"<text x='{sx(0.1):.1f}' y='{T-4}' font-size='10' class='sec' text-anchor='middle'>basse vitesse</text>")
for v in (0, 0.36, 0.72):
    s.append(f"<line x1='{L}' x2='{W-R}' y1='{sy(v):.1f}' y2='{sy(v):.1f}' stroke='var(--grid)'/>")
    lbl = f"{v:.2f}".replace('.', ',')
    s.append(f"<text x='{L-5}' y='{sy(v)+4:.1f}' font-size='10' class='sec' text-anchor='end'>{lbl}</text>")
for x in (0, 0.2, 0.4, 0.6):
    lbl = f"{x:.1f} A".replace('.', ',')
    s.append(f"<text x='{sx(x):.1f}' y='{B+14}' font-size='10' class='sec' text-anchor='middle'>{lbl}</text>")
s.append(f"<text x='{L-5}' y='{T-4}' font-size='10' class='sec' text-anchor='end'>V</text>")
for y, col in ((r1, 'var(--s2)'), (r2, 'var(--s3)'), (phys, 'var(--s1)')):
    s.append(f"<path d='{path(a, y, sx, sy)}' fill='none' stroke='{col}' stroke-width='2'/>")
# gap at 0.1 A
p = Ud * (1 - i0 / 0.2)
s.append(f"<line x1='{sx(0.1):.1f}' x2='{sx(0.1):.1f}' y1='{sy(Ud):.1f}' y2='{sy(p):.1f}' stroke='var(--text-primary)' stroke-width='1.5'/>")
s.append(f"<circle cx='{sx(0.1):.1f}' cy='{sy(Ud):.1f}' r='4' fill='var(--s2)' stroke='#fff' stroke-width='2'/><circle cx='{sx(0.1):.1f}' cy='{sy(p):.1f}' r='4' fill='var(--s1)' stroke='#fff' stroke-width='2'/>")
s.append(f"<text x='{sx(0.2):.1f}' y='{sy(0.36):.1f}' font-size='10.5'>trait noir : ≈ 0,3 V de trop à 0,1 A</text>")
s.append(f"<circle cx='{sx(i0):.1f}' cy='{sy(Ud/2):.1f}' r='4' fill='var(--s1)' stroke='#fff' stroke-width='2'/>")
s.append(f"<text x='{sx(0.2):.1f}' y='{sy(0.28):.1f}' font-size='10' class='sec'>point bleu bas : coude i0 = moitié de Ud</text>")
s.append(f"<text x='4' y='{H-14}' font-size='10.5' class='sec'>Modèle GD32 : Ud 0,72 V, i0 0,09 A. La perte réelle n’atteint Ud</text>")
s.append(f"<text x='4' y='{H-2}' font-size='10.5' class='sec'>que lentement ; la rampe au seuil i0 surcompense les petits courants.</text>")
s.append("</svg>")
open('dt_b.html', 'w').write(page("".join(s)))
