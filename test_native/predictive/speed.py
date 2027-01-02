"""Speed held during a load step, the motor already turning. The velocity PI is chosen for each current control among the same candidates:
still stable with both gains x 1.6, speed and current ripple under the limits below, then smallest speed error after the load."""
import json
import sys
import runs as r
import steps as s

ch = json.load(open("chosen.json"))
TEST = {"wheel, F103, 500 us": dict(hall=1, hjit=1, hea=.5, heb=-.4, hec=-.4, w0=10, w1=10, tl=.7, t1=.4, tsim=.8, ilim=6),
        "5065, 80 us": dict(counts=4096, w0=100, w1=100, tl=.14, t1=.06, tsim=.12, ilim=15)}
RIPPLE = {"w": (.1, .3), "5": (.5, .6)}  # [rad/s], [A]
KP = {"w": (.3, .5, .7, 1, 1.2, 1.5, 2, 2.5), "5": (.1, .2, .4, .7, 1, 1.4, 2, 2.8)}
TI = {"w": (.05, .1, .2), "5": (.0025, .005, .01, .025)}
TF = {"w": (.001, .002, .005), "5": (.0001, .00025, .0005, .0015)}
for name in sys.argv[1:] or TEST:
    b, k = dict(r.BOARDS[name], test=1, **TEST[name]), name[0]
    slow = dict(control=0, bw=100 if k == "w" else 300, comp=ch[name + "|1|0"]["comp"])
    print("== " + name, TEST[name])
    grid = [dict(vp=p, vi=p / t, vtf=f) for p in KP[k] for t in TI[k] for f in TF[k]]
    for tag, inner in [("PI %d Hz" % slow["bw"], slow)] + [(s.NAMES[c], ch["%s|1|%d" % (name, c)]) for c in (0, 2, 4)]:
        m = r.mean([dict(b, **inner, **g) for g in grid], 1)
        keep = sorted((x["ise"], n) for n, x in enumerate(m) if x["end"] < .01 * b["w1"] and x["wsd"] < RIPPLE[k][0] and x["iqsd"] < RIPPLE[k][1])
        g = None
        for _, n in keep:
            hard = r.mean([dict(b, **inner, **dict(grid[n], vp=1.6 * grid[n]["vp"], vi=1.6 * grid[n]["vi"]))], 2)[0]
            if hard["end"] < .02 * b["w1"] and hard["wsd"] < 2 * RIPPLE[k][0]:
                g = grid[n]
                break
        for title, g in (("same gains", dict(vp=.7, vi=7, vtf=.002) if k == "w" else dict(vp=.4, vi=40, vtf=.0005)), ("best", g)):
            x = r.mean([dict(b, **inner, **g)], 8)[0]
            print("  %-15s %-10s vp %.2f vi %6.1f Tf %.5f | dip %.3f rad/s back %5.1f ms ise %.5f ripple %.4f current ripple %.3f" % (
                tag, title, g["vp"], g["vi"], g["vtf"], x["dip"], x["back_ms"], x["ise"], x["wsd"], x["iqsd"]), flush=True)
