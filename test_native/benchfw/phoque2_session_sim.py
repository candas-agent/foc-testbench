"""Phoque2 session steps (#124) on the bench firmware + motor model (simfw sim-encoder build: ./build.sh <Arduino-FOC 479ff25>
<drivers b64e0c6> sim-encoder): rotation 2 rad/s, KV plateaus 3-9, 2 A torque step + coast, 1 rad/s turn, tuned PI.
Phoque2 + motor 2 values (LCR R, KV 254, 14/turn cogging), variants KV 320, J x1/3 and x3, more friction and cogging.
The Phoque2 board code (EJ, EL, EM, DRV8323, SC60228 SPI) and the designer firmware are NOT in this build."""
import subprocess, sys, numpy as np, io, itertools, os
FW = os.path.join(os.path.dirname(os.path.abspath(__file__)), "simfw_sim-encoder")
BASE = dict(R=0.03, Ld=11e-6, Lq=16.5e-6, kv=254, pp=7, vbus=12, fw_vsup=12, pwm=25000, dz=0.02, shunt=0.003, csgain=40, csn=3,
            fw_align=0.6, fw_cbw=300, fw_R=0.03, noise=0.007, J=1.5e-4, tc=0.019, B=0, cog=0.005, ncog=14, loop_us=60,
            fw_csdrv=0, rds_sense=0, rds=0.005, tsw=0.25e-6, coss=0, ed=0, eq=0, ppr=1024, adc_read_us=7, adc_off_shift=0)
def script(kt_fw, P=1, I=20, foc=0.55):
    s = [f"MLU{foc}", "MLC3", "DC2", "trace /tmp/t.csv 1"]
    seg = []
    def add(name, cmds, dur): s.extend(cmds); s.append(f"@{dur}"); seg.append((name, dur))
    s += ["MT2", "MC1", f"MVP{P}", f"MVI{I}", "M2", "ME1"]
    add("rot+2", [], 8); add("gap", ["ME0", "M0"], 0.7); add("rot-2", ["M-2", "ME1"], 8); add("gap", ["ME0", "M0"], 1.0)
    s.append("ME1")
    for v in (3, 5, 7, 9): add(f"kv+{v}", [f"M{v}"], 5)
    add("stop", ["ME0", "M0"], 1)
    s += ["ME1"]
    for v in (-3, -5, -7, -9): add(f"kv{v}", [f"M{v}"], 5)
    add("stop2", ["ME0", "M0"], 1)
    add("ej_drive", ["MC0", "M2", "ME1"], 0.03); add("ej_coast", ["ME0"], 1.0)
    add("ej_drive-", ["M-2", "ME1"], 0.03); add("ej_coast-", ["ME0", "M0"], 1.0)
    s += ["MC1", "MVP1", "MVI20", "M1", "ME1"]
    add("cog+1", [], 8.5); add("cog-1", ["M-1"], 8.5); add("stop3", ["ME0", "M0"], 0.5)
    s += ["MVP0.29", "MVI4.6", "M2", "ME1"]
    add("tuned+2", [], 8); add("tuned-2", ["M-2"], 8); add("end", ["ME0", "M0"], 0.5)
    return "\n".join(s + ["quit"]) + "\n", seg
def run(over, **kw):
    p = dict(BASE); p.update(over)
    txt, seg = script(None, **kw); open("/tmp/s.txt", "w").write(txt)
    out = subprocess.run([FW] + [f"{k}={v}" for k, v in p.items()] + ["script=/tmp/s.txt"], capture_output=True, text=True, timeout=900).stdout
    d = np.genfromtxt("/tmp/t.csv", delimiter=",", names=True)
    cuts = [l for l in out.splitlines() if any(x in l for x in ("DISABLED:", "Overcurrent", "overcurrent", "timeout"))]
    dc = [l for l in out.splitlines() if "Measured compensation" in l]
    t0 = d["t"][0]; res = []; t = t0
    for name, dur in seg:
        k = (d["t"] >= t) & (d["t"] < t + dur); t += dur
        if not k.any(): continue
        x = d[k]; kk = x["t"] > x["t"][0] + min(1.5, dur / 2)
        ipk = np.max(np.abs(np.c_[x["true_ia"], x["true_ib"], -x["true_ia"] - x["true_ib"]]))
        w = x["true_w"][kk] if kk.any() else x["true_w"]
        res.append((name, ipk, w.mean(), w.std(), np.abs(x["true_w"]).max(), np.abs(x["uq"]).max()))
    return res, cuts, dc, out
if __name__ == "__main__":
    for over in [dict(), dict(kv=320), dict(J=5e-5), dict(J=5e-4), dict(tc=0.04, cog=0.01)]:
        res, cuts, dc, out = run(over)
        print("==", over or "base", "|", dc[0].split("]")[-1].strip() if dc else "no DC", "| cuts:", len(cuts), cuts[:3])
        for r in res: print(f"  {r[0]:10s} Ipk {r[1]:5.2f} A  w {r[2]:+6.2f} sd {r[3]:5.2f}  |w|max {r[4]:5.1f}  |uq|max {r[5]:.3f}")
