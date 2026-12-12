import json, numpy as np, sys
r = json.load(open(sys.argv[1] if len(sys.argv) > 1 else "wave.json"))
W, H = 400, 300
CSS = """<style>
.viz-root{--surface-1:#ffffff;--text-primary:#191919;--text-secondary:#666666;--grid:#e6e6e6;
--s1:#257de0;--s2:#f47230;--s3:#00b894;font-family:system-ui,-apple-system,Segoe UI,sans-serif;background:var(--surface-1);margin:0}
text{fill:var(--text-primary)} .sec{fill:var(--text-secondary)} body{margin:0}</style>"""
SER = [("none", "var(--s1)", "sans compensation"), ("ramp", "var(--s2)", "ancienne (rampe)"), ("phys", "var(--s3)", "nouvelle (physique)")]
def fmt(v, d): return f"{v:.{d}f}".replace('.', ',').replace('-', '−')
def fig(title, sub, key, ylim, yt, foot, name, ideal=False):
    L, R, T, B = 46, 12, 66, 246
    x0, x1 = 0, 360; y0, y1 = ylim
    sx = lambda a: L + (a - x0) / (x1 - x0) * (W - L - R)
    sy = lambda v: B - (v - y0) / (y1 - y0) * (B - T)
    s = [f"<svg width='{W}' height='{H}' viewBox='0 0 {W} {H}' xmlns='http://www.w3.org/2000/svg'>",
         f"<text x='4' y='18' font-size='13' font-weight='600'>{title}</text>",
         f"<text x='4' y='33' font-size='10.5' class='sec'>{sub}</text>"]
    for k, (_, col, lab) in enumerate(SER):
        xx = 4 + k * 132
        s.append(f"<line x1='{xx}' x2='{xx+14}' y1='48' y2='48' stroke='{col}' stroke-width='3'/><text x='{xx+18}' y='52' font-size='10.5'>{lab}</text>")
    for v in yt:
        s.append(f"<line x1='{L}' x2='{W-R}' y1='{sy(v):.1f}' y2='{sy(v):.1f}' stroke='var(--grid)'/>")
        s.append(f"<text x='{L-5}' y='{sy(v)+4:.1f}' font-size='10' class='sec' text-anchor='end'>{fmt(v, 2 if abs(y1)<0.5 else 1)}</text>")
    for a in (0, 90, 180, 270, 360):
        s.append(f"<text x='{sx(a):.1f}' y='{B+14}' font-size='10' class='sec' text-anchor='middle'>{a}°</text>")
    s.append(f"<text x='{L-5}' y='{T-4}' font-size='10' class='sec' text-anchor='end'>A</text>")
    if ideal:
        f = np.array(r["phys"]["fund"]); a = np.degrees(r["phys"]["ang"])
        s.append("<path d='M" + " L".join(f"{sx(x):.1f},{sy(y):.1f}" for x, y in zip(a, f)) + "' fill='none' stroke='var(--text-secondary)' stroke-width='1.5' stroke-dasharray='4 3'/>")
    for k, col, _ in SER:
        a = np.degrees(r[k]["ang"]); y = np.array(r[k]["ia"]) - (np.array(r[k]["fund"]) if key == "dev" else 0)
        a = np.r_[0, a, 360]; y = np.r_[(y[0]+y[-1])/2, y, (y[0]+y[-1])/2]
        s.append("<path d='M" + " L".join(f"{sx(x):.1f},{sy(v):.1f}" for x, v in zip(a, y)) + f"' fill='none' stroke='{col}' stroke-width='2'/>")
    for i, line in enumerate(foot):
        s.append(f"<text x='4' y='{H-14+12*i}' font-size='10.5' class='sec'>{line}</text>")
    s.append("</svg>")
    open(name, "w").write(f"<!DOCTYPE html><html><head><meta charset='utf-8'>{CSS}</head><body class='viz-root'>{''.join(s)}</body></html>")
fig("Courant de phase ia sur un tour électrique", "modèle GD32, 2 rad/s, 0,3 N·m, moyenne de ~30 tours ; pointillés : sinusoïde",
    "ia", (-0.85, 0.85), (-0.8, -0.4, 0, 0.4, 0.8), ["Les trois courbes sont proches : l'effet du temps mort se voit", "surtout autour des passages par zéro (0°, 180°, 360°)."], "wave_a.html", ideal=True)
fig("Écart du courant à la sinusoïde", "ia moins son fondamental, mêmes conditions",
    "dev", (-0.16, 0.16), (-0.15, -0.1, -0.05, 0, 0.05, 0.1, 0.15), ["Écart efficace : 57 mA sans compensation, 43 mA avec la", "rampe (pics de 148 mA), 8 mA avec la forme physique."], "wave_b.html")
