"""Motors and boards, and the runs, shared by the studies of this folder."""
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor

EXE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "predictive")
# 6427 wheel on the F103 board (foc-testbench values), and the same on a processor that calculates at every PWM period
WHEEL = dict(R=.155, Ld=.358e-3, Lq=.43e-3, kv=17.17, pp=15, rds=.008, vbus=26, fpwm=16000, td=.625e-6, tsw=.2e-6, coss=3e-9, J=.0057, tc=.177, B=.00289,
             cog=.004, ncog=1, i1=3, ilim=10)
WHEEL_F103 = dict(WHEEL, loop_us=500, calc_us=200, noise=.063)
WHEEL_FAST = dict(WHEEL, loop_us=62.5, calc_us=30, noise=.04)
# 5065 on the Phoque 2 (STM32G431, 25 kHz)
M5065 = dict(R=.030, rds=.001, Ld=11e-6, Lq=16.5e-6, kv=294, pp=7, J=8.3e-5, tc=.0164, B=0, vbus=12, fpwm=25000, td=.5e-6, tsw=-.03e-6, coss=2e-9, noise=.018,
             cog=.01377, ncog=14, cogph=-.173, cog2=.00947, ncog2=28, cogph2=-.28, cog3=.00329, ncog3=12, cogph3=1.093, i1=10, ilim=20)
M5065_80 = dict(M5065, loop_us=80, calc_us=35)
M5065_40 = dict(M5065, loop_us=40, calc_us=25)
BOARDS = {"wheel, F103, 500 us": WHEEL_F103, "wheel, fast, 62.5 us": WHEEL_FAST, "5065, 80 us": M5065_80, "5065, 40 us": M5065_40}
FAST = {"wheel": 30, "5065": 250}  # speed close to the top [rad/s]


def run(c):
    o = subprocess.run([EXE] + ["%s=%r" % x if not isinstance(x[1], str) else "%s=%s" % x for x in c.items()], capture_output=True, text=True)
    if o.returncode:
        raise SystemExit(o.stderr)
    return {k: float(v) if v != "refused" else None for k, v in (x.split("=") for x in o.stdout.split())}


def runs(cs):
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        return list(ex.map(run, cs))


def mean(cases, seeds=6):
    """mean of every result over several start angles and noises; the speed is held by a large inertia for a current test"""
    todo = [dict(c, seed=s + 1, th0=20 + 57 * s) for c in cases for s in range(seeds)]
    r = runs(todo)
    out = []
    for k in range(len(cases)):
        q = r[k * seeds:(k + 1) * seeds]
        if any("tune" in x for x in q):
            out.append(None)
            continue
        out.append({n: sum(x[n] for x in q) / seeds for n in q[0]})
        out[-1]["worst_over"] = max(x["over"] for x in q)
    return out


def dyno(c):  # a motor driven at constant speed
    return dict(c, J=c["J"] * 1e4, cog=0, cog2=0, cog3=0, vtf=.001)
