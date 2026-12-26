#!/usr/bin/env python3
"""
Flashes and reads the nettime_* firmwares (src/nettime) one after the other: cycles of one period of small networks with
memory, of loopFOC of the library and of the integer current loop. No peripheral is used: the motor cannot move.
Stops at the first problem. The board must be in a state where flashing is allowed (CLAUDE.md).

  python tools/nettime.py f103 --dir .pio/cloud/<run> --probe <ST-Link id> --json out.json [envs...]
  python tools/nettime.py esc1 --dir .pio/cloud/<run> --probe <ST-Link id> --port COM8 --json out.json [envs...]
  python tools/nettime.py table f103.json esc1.json       # markdown table of the results
Default envs: nettime_<board> and its _sha1, _sha2, _sha3, _shb, _shc, _shd.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

MAGIC = 0x4E455431
N_ENTRIES = 240
HEAD = "<7I8s"
KINDS = {0: "C 16 bits -Os", 1: "C 8 bits -Os", 2: "C 16 bits -O2", 3: "C 8 bits -O2", 4: "asm 16 bits", 5: "asm 8 bits",
         6: "C shifts, 1 power", 7: "C shifts, 2 powers", 8: "asm 16 bits by pointer, flash", 9: "asm 16 bits, code in RAM",
         10: "asm 16 bits, code in CCM RAM", 11: "C float -O2", 12: "asm shifts, 1 power", 13: "asm shifts, 2 powers",
         14: "FastGRNN C 16 bits -O2", 15: "FastGRNN asm 16 bits", 16: "FastGRNN asm 8 bits",
         20: "loopFOC dev", 21: "integer loop", 22: "integer loop, hall in integers", 30: "empty call"}
PASSES = ["", ", flash prefetch on", ", flash prefetch on and 4 wait states"]
SETS = {"": "none", "_sha1": "a1", "_sha2": "a2", "_sha3": "a3", "_shb": "b", "_shc": "c", "_shd": "d"}
OCD = os.path.expanduser("~/.platformio/packages/tool-openocd")


def entries(head, raw):
    out = []
    for i in range(head["count"]):
        n, ni, no, kind, mean, lo, hi = struct.unpack_from("<4B3I", raw, 16 * i)
        out.append({"n": n, "ni": ni, "no": no & 63, "pass": no >> 6, "kind": kind, "mean": mean, "min": lo, "max": hi})
    return out


def check(env, res):
    want = SETS[env[env.index("_", 8):] if env.count("_") > 1 else ""]
    if res["set"] != want:
        sys.exit(f"STOP {env}: the board answers with set '{res['set']}', expected '{want}' (wrong board or old firmware)")
    bad = [e for e in res["entries"] if e["kind"] != 30 and (e["mean"] == 0 or e["mean"] > 5_000_000)]
    if bad or not res["entries"]:
        sys.exit(f"STOP {env}: cycle counter stopped or no result: {bad[:3]}")


def read_f103(elf, probe):
    from board_mem import elf_symbols
    pyocd = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
    r = subprocess.run([pyocd, "flash", "-t", "stm32f103rc", elf] + (["-u", probe] if probe else []), capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"STOP flash {elf}: {r.stdout[-400:]} {r.stderr[-400:]}")
    addr, size = elf_symbols(elf, ["nt"])["nt"]
    assert size == struct.calcsize(HEAD) + 16 * N_ENTRIES, size
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=probe, connect_mode="attach", target_override="cortex_m") as s:
        # pyocd switches the cycle counter off when it disconnects (DEMCR = 0), also after a flash: run again while connected
        s.target.reset()
        for _ in range(240):
            time.sleep(0.5)
            head = s.target.read_memory_block32(addr, 2)
            if head[0] == MAGIC and head[1] == 5:
                break
        else:
            sys.exit(f"STOP {elf}: not done, magic {head[0]:#x} state {head[1]}")
        raw = bytes(s.target.read_memory_block8(addr, size))
    magic, state, hz, count, ccm, heap, acr, name = struct.unpack_from(HEAD, raw)
    head = {"cpu_hz": hz, "count": count, "ccm_ok": ccm, "heap_end": heap, "flash_acr": acr, "set": name.split(b"\0")[0].decode()}
    head["entries"] = entries(head, raw[struct.calcsize(HEAD):])
    return head


def read_esc1(elf, probe, port):
    import serial
    cmd = [os.path.join(OCD, "bin", "openocd.exe"), "-s", os.path.join(OCD, "openocd", "scripts"), "-f", "interface/stlink.cfg"]
    if probe:
        cmd += ["-c", f"adapter serial {probe}"]
    cmd += ["-f", "target/stm32g4x.cfg", "-c", "program {%s} verify reset exit" % elf.replace("\\", "/")]
    with serial.Serial(port, 115200, timeout=0.5) as s:
        r = subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL)
        if "Verified OK" not in r.stderr + r.stdout:
            sys.exit(f"STOP flash {elf}: {(r.stderr + r.stdout)[-600:]}")
        s.reset_input_buffer()
        end = time.time() + 180
        lines, inside = [], False
        while time.time() < end:
            line = s.readline().decode(errors="replace").strip()
            if line.startswith("BEGIN nettime"):
                lines, inside = [line], True
            elif inside and line:
                lines.append(line)
                if line == "END":
                    break
        else:
            sys.exit(f"STOP {elf}: no complete answer on {port}")
    b = lines[0].split()
    head = {"set": b[2], "cpu_hz": int(b[3]), "ccm_ok": int(b[4]), "heap_end": int(b[5], 16), "flash_acr": int(b[6], 16), "entries": []}
    for line in lines[1:-1]:
        f = line.split()
        if f[0] != "NT" or len(f) != 8:
            sys.exit(f"STOP {elf}: bad line {line!r}")
        n, ni, no, kind, mean, lo, hi = map(int, f[1:])
        head["entries"].append({"n": n, "ni": ni, "no": no & 63, "pass": no >> 6, "kind": kind, "mean": mean, "min": lo, "max": hi})
    return head


def table(paths):
    boards = [json.load(open(p)) for p in paths]
    keys = []
    for b in boards:
        for env in b["envs"].values():
            for e in env["entries"]:
                k = (e["ni"], e["no"], e["kind"], e["n"], e["pass"])
                if k not in keys:
                    keys.append(k)
    print("| inputs -> outputs | variant | cells | " + " | ".join(f"{b['board']} cycles | {b['board']} us" for b in boards) + " |")
    print("|---|---|---|" + "---|---|" * len(boards))
    for k in sorted(keys, key=lambda k: (k[2] >= 20, k[0] != 12, k[2], k[4], k[3])):
        cells = []
        for b in boards:
            found = [(e, env["cpu_hz"]) for env in b["envs"].values() for e in env["entries"] if (e["ni"], e["no"], e["kind"], e["n"], e["pass"]) == k]
            if found:
                e, hz = found[0]
                cells += [f"{e['mean']} ({e['min']}-{e['max']})", f"{e['mean'] / hz * 1e6:.1f}"]
            else:
                cells += ["", ""]
        io = f"{k[0]} -> {k[1]}" if k[3] else ""
        print(f"| {io} | {KINDS.get(k[2], k[2])}{PASSES[k[4]]} | {k[3] or ''} | " + " | ".join(cells) + " |")


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "table":
        return table(sys.argv[2:])
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("board", choices=["f103", "esc1"])
    p.add_argument("envs", nargs="*")
    p.add_argument("--dir", required=True)
    p.add_argument("--probe", required=True)
    p.add_argument("--port", default="COM8")
    p.add_argument("--json", required=True)
    a = p.parse_args()
    envs = a.envs or [f"nettime_{a.board}{s}" for s in SETS]
    res = {"board": a.board, "envs": {}}
    for env in envs:
        elf = os.path.join(a.dir, env, "firmware.elf")
        r = read_f103(elf, a.probe) if a.board == "f103" else read_esc1(elf, a.probe, a.port)
        check(env, r)
        res["envs"][env] = r
        with open(a.json, "w") as f:
            json.dump(res, f, indent=1)
        print(f"=== {env}: {r['cpu_hz'] / 1e6:.0f} MHz, {len(r['entries'])} results, ccm {r['ccm_ok']}, heap end {r['heap_end']:#x}, FLASH_ACR {r['flash_acr']:#x}", flush=True)
        for e in r["entries"]:
            print(f"  {e['n']:2d} cells {e['ni']:2d}->{e['no']} pass {e['pass']} {KINDS.get(e['kind'], e['kind']):32s} {e['mean']:7d} / {e['min']:7d} / {e['max']:7d} cycles {e['mean'] / r['cpu_hz'] * 1e6:8.2f} us")
    print("SEQUENCE COMPLETE")


if __name__ == "__main__":
    main()
