#!/usr/bin/env python3
"""
State of the all-integer FOC firmware on the gen 1 mainboard (env intfoc_f103, src/intfoc_f103), read over SWD.
READ ONLY: it sends no command, the motor stays disabled. It checks what can be checked without the motor: the
control interrupt runs at 16 kHz, where in the PWM period it runs, its duration, the ADC codes at rest, the hall code,
the bus voltage, that the outputs are off. Motor commands (the `ifoc_cmd` structure) are not in this tool yet: they
will come with the first bench session, with the owner present.

  python tools/intfoc_board.py --elf .pio/cloud/<run>/intfoc_f103/firmware.elf [--probe UID] [--flash] [--seconds 2]
"""
import argparse
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import elf_symbols  # noqa: E402

PYOCD = os.path.join(os.path.dirname(sys.executable), "pyocd.exe")
FIELDS = ("magic periods isr_cycles_last isr_cycles_max isr_cycles_sum isr_cycles_n update_dir isr_count_at enabled "
          "ready fault mode adc_a adc_b hall_code offset_a_x8 offset_b_x8 iq_mA id_mA uq_mV ud_mV speed_mrad_s vbus_mV "
          "compare0 compare1 compare2 bad_hall_codes skipped_hall_edges stop_reason cmd_seq_done settings_ok").split()
SIGNED = set("adc_a adc_b hall_code offset_a_x8 offset_b_x8 iq_mA id_mA uq_mV ud_mV speed_mrad_s vbus_mV".split())
FMT = "<" + "".join("i" if f in SIGNED else "I" for f in FIELDS)
MAGIC = 0x1F0CB0A2


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", required=True)
    p.add_argument("--probe", default=os.environ.get("BENCH_PROBE"))
    p.add_argument("--flash", action="store_true")
    p.add_argument("--seconds", type=float, default=2.0)
    a = p.parse_args()
    if a.flash:
        cmd = [PYOCD, "flash", "-t", "stm32f103rc", a.elf] + (["-u", a.probe] if a.probe else [])
        subprocess.run(cmd, check=True, capture_output=True)
    addr, size = elf_symbols(a.elf, ["ifoc_state"])["ifoc_state"]
    assert size == struct.calcsize(FMT), (size, struct.calcsize(FMT))
    from pyocd.core.helpers import ConnectHelper
    with ConnectHelper.session_with_chosen_probe(unique_id=a.probe, connect_mode="attach",
                                                 target_override="cortex_m") as s:
        read = lambda: dict(zip(FIELDS, struct.unpack(FMT, bytes(s.target.read_memory_block8(addr, size)))))
        if a.flash:
            s.target.reset()
            time.sleep(1.5)
        v0 = read()
        if v0["magic"] != MAGIC:
            sys.exit(f"wrong ELF or firmware not running: magic {v0['magic']:#x}")
        t0 = time.perf_counter()
        codes_a, codes_b, halls = [], [], set()
        while time.perf_counter() - t0 < a.seconds:
            v = read()
            codes_a.append(v["adc_a"]); codes_b.append(v["adc_b"]); halls.add(v["hall_code"])
        t1 = time.perf_counter()
        v1 = read()
    rate = (v1["periods"] - v0["periods"]) / (t1 - t0)
    n = v1["isr_cycles_n"] - v0["isr_cycles_n"]
    mean = (v1["isr_cycles_sum"] - v0["isr_cycles_sum"]) & 0xFFFFFFFF
    count = v1["isr_count_at"]
    print(f"control interrupt: {rate:.0f} per second (expected 16000)")
    print(f"  starts at timer count {count & 0xFFFF} counting {'up' if count >> 16 else 'down'} (top 2000)")
    print(f"  duration: last {v1['isr_cycles_last']} cycles, mean {mean / n if n else float('nan'):.0f}, max {v1['isr_cycles_max']}"
          f" ({v1['isr_cycles_max'] / 64:.2f} us at 64 MHz)")
    print(f"compare values loaded just after the top of the counter: {'yes' if v1['update_dir'] == 1 else 'NO'}")
    mid = lambda x: f"min {min(x)} mean {sum(x) / len(x):.1f} max {max(x)}"
    print(f"ADC codes, phase A: {mid(codes_a)}; phase B: {mid(codes_b)}  ({len(codes_a)} reads)")
    print(f"hall codes seen: {sorted(halls)}  bad codes counted {v1['bad_hall_codes']}")
    print(f"bus voltage read: {v1['vbus_mV'] / 1000:.2f} V")
    print(f"enabled {v1['enabled']} ready {v1['ready']} fault {v1['fault']} settings ok {v1['settings_ok']}"
          f" stop reason {v1['stop_reason']} compare {v1['compare0']} {v1['compare1']} {v1['compare2']}")


if __name__ == "__main__":
    main()
