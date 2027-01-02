"""Current step: best setting of each control, then wrong R / L / flux, noise, loop not locked to the PWM.
Best = shortest time to stay within 10 % of the setpoint, average of standstill and high speed, overshoot of every run at most 10 %."""
import json
import runs as r

NAMES = {0: "PI", 1: "PI + feed forward", 2: "PI + ff + angle", 3: "predictive, bare", 4: "predictive"}


def tests(b, name, **s):
    fast = r.FAST[name.split(",")[0]]
    t1 = 100 * b["loop_us"] * 1e-6
    return [dict(r.dyno(b), w0=w, t1=max(t1, .02), tsim=max(t1, .02) + max(t1, .02), **s) for w in (0, fast)]


def best(b, name, comp, control):
    f = 1e6 / b["loop_us"]
    if control < 3:
        sets = [dict(control=control, bw=round(f * x, 1)) for x in (.02, .03, .04, .05, .06, .07, .08, .09, .1, .11, .12, .13, .14, .16)]
    elif control == 3:
        sets = [dict(control=3)]
    else:
        sets = [dict(control=4, share=s, learn=l) for s in (1, .7) for l in (.05, .1, .2, .3)]
    m = r.mean([t for s in sets for t in tests(b, name, comp=comp, **s)], 6)
    score = []
    for k, s in enumerate(sets):
        q = m[2 * k:2 * k + 2]
        over = max(x["worst_over"] for x in q)
        score.append(((q[0]["settle_us"] + q[1]["settle_us"]) / 2 + (1e6 if over > .10 else 0), k))
    k = min(score)[1]
    return sets[k], m[2 * k:2 * k + 2]


def line(tag, m):
    for w, x in zip(("stop", "fast"), m):
        print("  %-34s %s rise %5.0f settle %6.0f over %4.1f %% id %.2f iq %.2f noise %.3f / %.3f" % (
            tag, w, x["rise_us"], x["settle_us"], 100 * x["worst_over"], x["idmax"], x["iq"], x["iqsd"], x["idrms"]))


if __name__ == "__main__":
    chosen = {}
    for name, b in r.BOARDS.items():
        vd = round(b["vbus"] * (b["td"] + b["tsw"]) * b["fpwm"], 3)
        for comp in (0, vd):
            print("== %s, dead time compensation %s" % (name, comp))
            for c in NAMES:
                s, m = best(b, name, comp, c)
                chosen["%s|%d|%d" % (name, comp > 0, c)] = dict(s, comp=comp)
                line("%s %s" % (NAMES[c], " ".join("%g" % v for k, v in s.items() if k != "control")), m)
            x = 100 if "F103" in name else 300
            line("PI %d Hz" % x, r.mean(tests(b, name, comp=comp, control=0, bw=x)))
    json.dump(chosen, open("chosen.json", "w"), indent=1)
