#!/usr/bin/env python3
"""
Flashes several fixcheck firmwares in turn on one board and keeps the text of each. USB only, no motor: stops if a firmware says
that the main supply is on. The two boards can run at the same time (two processes).

  python tools/fixcheck_batch.py run --dir .pio/cloud/<id>/<artifact> --out out --probe <serial> f103_env1 f103_env2 ...
  python tools/fixcheck_batch.py run --dir ... --out out --probe <serial> --port COM8 esc1_env1 ...      (OpenOCD, serial port)
  python tools/fixcheck_batch.py table --out out fixcheck3_f103_dev fixcheck3_f103_v1 ...                 cycles against the first
"""
import argparse
import glob
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def flash(elf, probe, esc1):
    if esc1:
        exe = (glob.glob(os.path.expanduser("~/.platformio/packages/tool-openocd/bin/openocd*")) or ["openocd"])[0]
        cmd = [exe, "-f", "interface/stlink.cfg", "-c", "adapter serial " + probe, "-f", "target/stm32g4x.cfg",
               "-c", "program {%s} verify reset exit" % elf.replace("\\", "/")]
    else:
        cmd = [sys.executable, "-m", "pyocd", "flash", "-u", probe, "-t", "stm32f103rc", elf]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if r.returncode:
        sys.exit("flash of %s failed:\n%s" % (elf, (r.stdout + r.stderr)[-1500:]))


def run(a):
    os.makedirs(a.out, exist_ok=True)
    for env in a.envs:
        elf = os.path.abspath(os.path.join(a.dir, env, "firmware.elf"))
        flash(elf, a.probe, bool(a.port))
        last = a.end or ("END" if env.startswith("fixcheck3") else "TOTAL")
        cmd = [sys.executable, os.path.join(HERE, "fixcheck.py"), "--end", last, "--wait", str(a.wait)]
        cmd += ["--port", a.port] if a.port else ["--elf", elf, "--probe", a.probe]
        r = subprocess.run(cmd, capture_output=True, text=True)
        text = r.stdout + r.stderr
        with open(os.path.join(a.out, env + ".txt"), "w") as f:
            f.write(text)
        total = re.findall(r"^TOTAL.*", text, re.M)
        print(env, total[-1] if total else "INCOMPLETE: " + text.strip()[-200:], flush=True)
        if "main supply on" in text:
            sys.exit("the main supply is on: stopped")


def table(a):
    rows = []
    for env in a.envs:
        with open(os.path.join(a.out, env + ".txt")) as f:
            rows.append({k.strip(): float(v) for k, v in re.findall(r"^time (.*?) = ([-\d.]+)", f.read(), re.M)})
    short = [e.split("_", 2)[-1] for e in a.envs]
    print("%-44s %9s " % ("cycles", short[0]) + " ".join("%8s" % s for s in short[1:]))
    for name, ref in rows[0].items():
        d = [r[name] - ref if name in r else None for r in rows[1:]]
        print("%-44s %9.0f " % (name[:44], ref) + " ".join("%8s" % ("-" if x is None else "." if abs(x) < 0.5 else "%+.0f" % x) for x in d))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["run", "table"])
    p.add_argument("envs", nargs="+")
    p.add_argument("--dir")
    p.add_argument("--out", required=True)
    p.add_argument("--probe")
    p.add_argument("--port")
    p.add_argument("--end", help="last line to wait for (default: END for fixcheck3_*, TOTAL for the others)")
    p.add_argument("--wait", type=float, default=120)
    a = p.parse_args()
    run(a) if a.what == "run" else table(a)


if __name__ == "__main__":
    main()
