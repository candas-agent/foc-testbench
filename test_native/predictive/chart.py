"""Chart of the current steps (PNG through Chromium): python3 chart.py out.png"""
import os
import subprocess
import sys
import tempfile
import runs as r
import steps as s
import json

ch = json.load(open("chosen.json"))
COLORS = ("#257de0", "#f47230", "#00b894")
PANELS = [("5065, 80 us", "5065 (calcul toutes les 80 µs)", 1.0, 300), ("wheel, F103, 500 us", "Roue sur F103 (calcul toutes les 500 µs)", 6, 100)]
W, H, L, T = 470, 230, 50, 46


def curve(b, c, name, **more):
    f = tempfile.mktemp()
    t = s.tests(b, name, **dict(c, **more))[0]
    r.run(dict(t, trace=f, seed=1, th0=77))
    t0 = (int(t["t1"] / (b["loop_us"] * 1e-6) - 1e-9) + 1) * b["loop_us"] * 1e-3
    q = [tuple(map(float, x.split()[:3])) for x in open(f)]
    os.remove(f)
    return [(x[0] * 1e3 - t0, x[2] / b["i1"] * 100) for x in q if x[0] * 1e3 >= t0 - .2 * 1]


out = []
for row, (title, extra) in enumerate((("Valeurs du moteur justes", {}), ("Inductance crue 30 % trop grande", dict(kL=1.3)))):
    for col, (name, label, span, slow) in enumerate(PANELS):
        b = r.BOARDS[name]
        x0, y0 = L + col * (W + 70), T + 60 + row * (H + 84)
        X = lambda t: x0 + (t + .1 * span) / (1.1 * span) * W  # noqa: E731
        Y = lambda v: y0 + H - v / 140 * H  # noqa: E731
        out.append('<text x="%d" y="%d" class="t">%s</text><text x="%d" y="%d" class="s">%s</text>' % (x0, y0 - 24, label, x0, y0 - 8, title))
        for v in (0, 50, 100):
            out.append('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s"/><text x="%d" y="%.1f" class="a" text-anchor="end">%d %%</text>' % (x0, x0 + W, Y(v), Y(v), "#b9b7ae" if v == 100 else "#e5e4df", x0 - 6, Y(v) + 4, v))
        for k in range(6):
            t = span * k / 5
            out.append('<text x="%.1f" y="%d" class="a" text-anchor="middle">%s%s</text>' % (X(t), y0 + H + 18, ("%g" % t).replace(".", ","), " ms" if k == 5 else ""))
        comp = ch[name + "|1|0"]["comp"]
        for color, c in zip(COLORS, (dict(control=0, bw=slow, comp=comp), ch[name + "|1|2"], ch[name + "|1|4"])):
            p = [q for q in curve(b, c, name, **extra) if -.1 * span <= q[0] <= span]
            out.append('<polyline fill="none" stroke="%s" stroke-width="2" stroke-linejoin="round" points="%s"/>' % (color, " ".join("%.1f,%.1f" % (X(a), Y(v)) for a, v in p)))
legend = "".join('<line x1="%d" x2="%d" y1="62" y2="62" stroke="%s" stroke-width="3"/><text x="%d" y="66" class="l">%s</text>' % (x, x + 22, c, x + 28, n)
                 for x, c, n in zip((L, L + 290, L + 610), COLORS, ("PI réglé prudemment (100 ou 300 Hz)", "PI réglé au mieux, avec anticipation", "Commande prédictive")))
w, h = L + 2 * W + 70 + 30, T + 60 + 2 * H + 84 + 60
html = '<body style="margin:0;background:#ffffff"><svg width="%d" height="%d" font-family="sans-serif" fill="#0b0b0b"><style>.h{font-size:19px;font-weight:600}.t{font-size:14px;font-weight:600}.s,.l{font-size:13px;fill:#52514e}.a{font-size:12px;fill:#6f6e69}</style><text x="%d" y="30" class="h">Courant réel après un échelon de consigne (100 %% = 10 A pour le 5065, 3 A pour la roue)</text><g transform="translate(0,0)">%s</g><g transform="translate(0,16)">%s</g><text x="%d" y="%d" class="a">Simulation, moteur à l’arrêt, perte du temps mort compensée.</text></svg>' % (w, h, L, legend, "".join(out), L, h - 8)
f = tempfile.mktemp(suffix=".html")
open(f, "w").write(html)
js = "const {chromium}=require('playwright');(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:%d,height:%d},deviceScaleFactor:2});await p.goto('file://%s');await p.screenshot({path:'%s'});await b.close()})()" % (w, h, f, os.path.abspath(sys.argv[1]))
subprocess.run(["node", "-e", js], check=True)
