"""Current step with wrong R, L, flux, a loop not locked to the PWM, more noise. Settings of steps.py (chosen.json)."""
import json
import runs as r
import steps as s

ch = json.load(open("chosen.json"))
WRONG = [{}] + [dict(kL=x) for x in (.5, .7, .8, 1.2, 1.3, 1.5, 1.8, 2.2)] + [dict(kR=x) for x in (.5, 1.5, 2)] + [dict(kflux=x) for x in (.9, 1.1)]
FREE = {"wheel, F103, 500 us": dict(loop_us=467), "wheel, fast, 62.5 us": dict(loop_us=71), "5065, 80 us": dict(loop_us=71), "5065, 40 us": dict(loop_us=47)}
for name, b in r.BOARDS.items():
    print("== " + name)
    for c in (1, 2, 4):
        setting = ch["%s|1|%d" % (name, c)]
        cases = WRONG + [FREE[name], dict(noise=3 * b["noise"])]
        if c == 4:
            cases += [dict(share=.6, learn=.05, **w) for w in ({}, dict(kL=1.3), dict(kL=1.5), dict(kL=1.8), dict(kL=2.2))]
        m = r.mean([t for w in cases for t in s.tests(b, name, **dict(setting, **w))], 4)
        for k, w in enumerate(cases):
            a, q = m[2 * k:2 * k + 2]
            print("  %-18s %-28s settle %6.0f %6.0f  over %5.1f %5.1f %%  iq %.2f %.2f noise %.3f %.3f" % (
                s.NAMES[c], " ".join("%s=%g" % x for x in w.items()) or "right values", a["settle_us"], q["settle_us"], 100 * a["worst_over"], 100 * q["worst_over"], a["iq"], q["iq"], a["iqsd"], q["iqsd"]))
