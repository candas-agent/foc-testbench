"""Split_Hoverboard_SimpleFOC issue-66-break on the gen 1 F103, 3.3 V only (ST-Link), simplefoc-work#66.
Steps: boot log, software break (EGR.BG), rearm with RTT command b, PB12 forced low over SWD, b while low,
PB12 back to input pull-up, b. Prints TIM1 BDTR/SR, PWM pins (% high) and the RTT output.
  pyocd flash -t stm32f103rc <elf>   (FileProgrammer from Python timed out on erase with this firmware)
  python tools/sketch_break_test.py <elf>   (built with DEBUG_STLINK rtt for command b)"""
import sys
import time

from pyocd.core.helpers import ConnectHelper
from pyocd.debug.rtt import RTTControlBlock

TIM1 = 0x40012C00
SR, EGR, BDTR = TIM1 + 0x10, TIM1 + 0x14, TIM1 + 0x44
GPIOA_IDR, GPIOB_CRH, GPIOB_IDR, GPIOB_BSRR = 0x40010808, 0x40010C04, 0x40010C08, 0x40010C10
PINS = [("HA", GPIOA_IDR, 10), ("HB", GPIOA_IDR, 9), ("HC", GPIOA_IDR, 8), ("LA", GPIOB_IDR, 15),
        ("LB", GPIOB_IDR, 14), ("LC", GPIOB_IDR, 13), ("PB12", GPIOB_IDR, 12)]


def elf_sym(elf, name):
    from elftools.elf.elffile import ELFFile
    with open(elf, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s.name == name:
                return s["st_value"]
    raise RuntimeError(name)


def main():
    elf = sys.argv[1]
    rtt_addr = elf_sym(elf, "_SEGGER_RTT")
    with ConnectHelper.session_with_chosen_probe(target_override="stm32f103rc", options={"frequency": 4000000}) as s:
        t = s.target
        # flashed beforehand with the pyocd CLI (FileProgrammer timed out on erase)
        t.reset()
        time.sleep(0.3)
        cb = RTTControlBlock.from_target(t, address=rtt_addr)
        cb.start()
        up, down = cb.up_channels[0], cb.down_channels[0]

        def log(sec):
            end, out = time.time() + sec, b""
            while time.time() < end:
                out += up.read() or b""
                time.sleep(0.02)
            for line in out.decode(errors="replace").splitlines():
                print("   rtt>", line)

        def state(label):
            bdtr, sr = t.read32(BDTR), t.read32(SR)
            hi = {n: 0 for n, _, _ in PINS}
            for _ in range(200):
                a, b = t.read32(GPIOA_IDR), t.read32(GPIOB_IDR)
                for n, reg, bit in PINS:
                    hi[n] += ((a if reg == GPIOA_IDR else b) >> bit) & 1
            pins = " ".join(f"{n}={hi[n] * 100 // 200}%" for n, _, _ in PINS)
            print(f"== {label}: BKE={bdtr >> 12 & 1} BKP={bdtr >> 13 & 1} AOE={bdtr >> 14 & 1} MOE={bdtr >> 15 & 1} "
                  f"BIF={sr >> 7 & 1} | {pins}")

        def cmd(c):
            down.write(c.encode() + b"\n")
            log(0.5)

        log(6)
        state("after boot")
        t.write32(EGR, 1 << 7)   # software break
        log(0.5)
        state("software break")
        cmd("b")
        state("rearm (b)")
        crh = t.read32(GPIOB_CRH)
        t.write32(GPIOB_BSRR, 1 << (12 + 16))                 # PB12 output low
        t.write32(GPIOB_CRH, (crh & ~(0xF << 16)) | (0x3 << 16))
        log(0.5)
        state("PB12 low")
        cmd("b")
        state("rearm, PB12 low")
        t.write32(GPIOB_BSRR, 1 << 12)                        # pull-up again
        t.write32(GPIOB_CRH, crh)
        time.sleep(0.05)
        state("PB12 released")
        cmd("b")
        state("rearm (b)")
        cb.stop() if hasattr(cb, "stop") else None


if __name__ == "__main__":
    main()
