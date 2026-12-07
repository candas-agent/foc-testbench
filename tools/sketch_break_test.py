"""Split_Hoverboard_SimpleFOC issue-66-break on the gen 1 F103, 3.3 V only (ST-Link), simplefoc-work#66.
Steps: boot log, software break (EGR.BG), rearm with RTT command b, BKIN forced low over SWD (TIM1: PB12, TIM8: PA6), b while low,
PB12 back to input pull-up, b. Prints TIM1 BDTR/SR, PWM pins (% high) and the RTT output.
  pyocd flash -t stm32f103rc <elf>   (FileProgrammer from Python timed out on erase with this firmware)
  python tools/sketch_break_test.py <elf> [tim1|tim8]   (built with DEBUG_STLINK rtt for command b)"""
import sys
import time

from pyocd.core.helpers import ConnectHelper
from pyocd.debug.rtt import RTTControlBlock

GPIOA, GPIOB, GPIOC = 0x40010800, 0x40010C00, 0x40011000   # CRL +0, CRH +4, IDR +8, BSRR +0x10
# timer base, BKIN (port, pin), PWM pins (name, port, pin): right motor TIM1 / left motor TIM8 (EFeru defines.h)
SETUPS = {
    "tim1": (0x40012C00, (GPIOB, 12), [("HA", GPIOA, 10), ("HB", GPIOA, 9), ("HC", GPIOA, 8), ("LA", GPIOB, 15),
                                       ("LB", GPIOB, 14), ("LC", GPIOB, 13)]),
    "tim8": (0x40013400, (GPIOA, 6), [("HA", GPIOC, 6), ("HB", GPIOC, 7), ("HC", GPIOC, 8), ("LA", GPIOA, 7),
                                      ("LB", GPIOB, 0), ("LC", GPIOB, 1)]),
}


def elf_sym(elf, name):
    from elftools.elf.elffile import ELFFile
    with open(elf, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s.name == name:
                return s["st_value"]
    raise RuntimeError(name)


def main():
    elf = sys.argv[1]
    tim, (bk_port, bk_pin), pins = SETUPS[sys.argv[2] if len(sys.argv) > 2 else "tim1"]
    SR, EGR, BDTR = tim + 0x10, tim + 0x14, tim + 0x44
    pins = pins + [("BKIN", bk_port, bk_pin)]
    bk_cr = bk_port + (4 if bk_pin >= 8 else 0)
    bk_shift = (bk_pin % 8) * 4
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
            hi = {n: 0 for n, _, _ in pins}
            for _ in range(200):
                idr = {port: t.read32(port + 8) for port in (GPIOA, GPIOB, GPIOC)}
                for n, port, bit in pins:
                    hi[n] += (idr[port] >> bit) & 1
            txt = " ".join(f"{n}={hi[n] * 100 // 200}%" for n, _, _ in pins)
            print(f"== {label}: BKE={bdtr >> 12 & 1} BKP={bdtr >> 13 & 1} AOE={bdtr >> 14 & 1} MOE={bdtr >> 15 & 1} "
                  f"BIF={sr >> 7 & 1} | {txt}")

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
        cr = t.read32(bk_cr)
        t.write32(bk_port + 0x10, 1 << (bk_pin + 16))         # BKIN pin output low
        t.write32(bk_cr, (cr & ~(0xF << bk_shift)) | (0x3 << bk_shift))
        log(0.5)
        state("BKIN low")
        cmd("b")
        state("rearm, BKIN low")
        t.write32(bk_port + 0x10, 1 << bk_pin)                # input pull-up again
        t.write32(bk_cr, cr)
        time.sleep(0.05)
        state("BKIN released")
        cmd("b")
        state("rearm (b)")
        cb.stop() if hasattr(cb, "stop") else None


if __name__ == "__main__":
    main()
