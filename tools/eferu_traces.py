#!/usr/bin/env python3
"""
Writes src/eferucost/eferu_traces.h: moments of simulated runs of the EFeru hoverboard firmware, replayed on a board by
env eferucost_f103 to time its motor controller. Needs the simulator harness of Arduino-FOC-sim (firmwares/eferu, built
with its build.sh from a copy of EFeru/hoverboard-firmware-hack-FOC at the commit of scripts/fetch_eferu.py, with the
`dump` keys). PC only, no board.

  python tools/eferu_traces.py <harness binary> [--out src/eferucost/eferu_traces.h]
"""
import argparse
import os
import struct
import subprocess
import tempfile

SIZE_P, SIZE_DW, SIZE_U, SIZE_Y, N = 256, 172, 16, 16, 512
# name, what it is, harness arguments, command (-1000..1000) given at 3.5 s, time of the first step [s]
SCENARIOS = [
    ("off", "motors disabled", "ctyp=2 mode=1", 0, 1.0),
    ("foc_start", "FOC, voltage mode, start against the load", "ctyp=2 mode=1", 600, 3.6),
    ("foc_vlt", "FOC, voltage mode (default), steady speed", "ctyp=2 mode=1", 600, 6.5),
    ("foc_spd", "FOC, speed mode, steady speed", "ctyp=2 mode=2", 300, 6.5),
    ("foc_trq", "FOC, torque mode, accelerating", "ctyp=2 mode=3", 300, 4.2),
    ("foc_fw_idle", "FOC, voltage mode, field weakening allowed, speed too low for it", "ctyp=2 mode=1 fw=5", 300, 6.5),
    ("foc_fw", "FOC, voltage mode, field weakening active", "ctyp=2 mode=1 fw=5", 1000, 6.5),
    ("sin", "sinusoidal, steady speed", "ctyp=1 mode=1", 600, 6.5),
    ("sin_adv", "sinusoidal, phase advance active", "ctyp=1 mode=1 fw=5 adv=25", 1000, 6.5),
    ("com", "commutation, steady speed", "ctyp=0 mode=1", 600, 6.5),
]


def checksum(s, y):
    a, b, c, err = struct.unpack_from("<3hB", y)
    for v in (a, b, c, err):
        s = (s * 31 + v) & 0xFFFFFFFF
    return s


def scenario(binary, tmp, name, args, cmd, t0):
    dump, trace = os.path.join(tmp, name + ".bin"), os.path.join(tmp, name + ".csv")
    subprocess.run([binary, f"trace={trace}", f"dump={dump}", f"dump_t={t0}", f"dump_n={N}", "J=.05", "vbus=39", "tl=1",
                    *args.split(), f"@3.5 speed={cmd}", f"tend={t0 + N / 16000 + 0.01}"], check=True, capture_output=True)
    d = open(dump, "rb").read()
    assert len(d) == 2 * SIZE_P + 2 * SIZE_DW + N * 2 * (SIZE_U + SIZE_Y), len(d)
    par = [d[i * SIZE_P:(i + 1) * SIZE_P] for i in range(2)]
    dw = [d[2 * SIZE_P + i * SIZE_DW:2 * SIZE_P + (i + 1) * SIZE_DW] for i in range(2)]
    steps, sum_left, sum_both, pos, edges, err = [], 0, 0, 2 * SIZE_P + 2 * SIZE_DW, 0, 0
    for k in range(N):
        u = [struct.unpack_from("<BBhBBBxhhhh", d, pos + m * SIZE_U) for m in range(2)]
        y = [d[pos + 2 * SIZE_U + m * SIZE_Y:pos + 2 * SIZE_U + (m + 1) * SIZE_Y] for m in range(2)]
        pos += 2 * (SIZE_U + SIZE_Y)
        row = []
        for ena, mode, tgt, ha, hb, hc, iab, ibc, idc, angle in u:
            assert angle == 0 and ena < 2 and mode < 16 and max(ha, hb, hc) < 2
            row.append((hc | hb << 1 | ha << 2 | ena << 3 | mode << 4, tgt, iab, ibc, idc))
        edges += bool(steps) and (row[0][0] & 7) != (steps[-1][0][0] & 7)
        steps.append(row)
        sum_left = checksum(sum_left, y[0])
        sum_both = checksum(checksum(sum_both, y[0]), y[1])
        err |= y[0][6] | y[1][6]
    last = open(trace).read().splitlines()
    cols = dict(zip(last[0].split(","), last[-1].split(",")))
    info = (f"left wheel {float(cols['rpmL']):.0f} rpm, iq {float(cols['iq']):.1f} A, id {float(cols['id']):.1f} A, "
            f"{edges} hall edges, error codes {err}")
    return par, dw, steps, sum_left, sum_both, info


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("binary")
    p.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "src", "eferucost", "eferu_traces.h"))
    a = p.parse_args()
    arr = lambda b: ", ".join(str(x) for x in b)
    o = ["// Written by tools/eferu_traces.py: do not edit. Simulated 6427 hub motors, 39 V, 1 Nm of load, light vehicle.",
         "#pragma once", "#include <stdint.h>",
         f"#define EF_N_SCEN {len(SCENARIOS)}", f"#define EF_N_STEPS {N}", f"#define EF_SIZE_P {SIZE_P}",
         f"#define EF_SIZE_DW {SIZE_DW}",
         "struct EfStep { int16_t flags, target, i_ab, i_bc, i_dc; };  // flags: halls C B A, enable << 3, mode << 4",
         "struct EfScenario {", "  uint8_t par[2][EF_SIZE_P], dw[2][EF_SIZE_DW];  // left, right",
         "  uint32_t sum_left, sum_both;", "  EfStep steps[EF_N_STEPS][2];", "};",
         "static const EfScenario ef_scen[EF_N_SCEN] = {"]
    with tempfile.TemporaryDirectory() as tmp:
        for name, text, args, cmd, t0 in SCENARIOS:
            par, dw, steps, sl, sb, info = scenario(a.binary, tmp, name, args, cmd, t0)
            print(f"{name:12s} {text}: {info}")
            o.append(f"  // {name}: {text}; command {cmd}, from {t0} s: {info}")
            o.append("  {{{" + arr(par[0]) + "}, {" + arr(par[1]) + "}},")
            o.append("   {{" + arr(dw[0]) + "}, {" + arr(dw[1]) + "}},")
            o.append(f"   {sl}u, {sb}u, {{")
            for k in range(0, N, 4):
                o.append("    " + " ".join("{{%s}, {%s}}," % (arr(l), arr(r)) for l, r in steps[k:k + 4]))
            o.append("   }},")
    o.append("};")
    with open(a.out, "w") as f:
        f.write("\n".join(o) + "\n")


if __name__ == "__main__":
    main()
