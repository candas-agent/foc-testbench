# Upstream PR checks: `_sin` / `_cos` (simplefoc#524) and `_atan2` (simplefoc#583)

simplefoc-work #9 and #56. The real `foc_utils.cpp`, `BLDCMotor` and `FOCMotor` with a dummy driver, built for the PC and
for ARM run in qemu: hard float (`vcvt`, like a G4 / F4 FPU) and soft float (`__aeabi_f2uiz`, like the F103). The
float -> unsigned conversion of a negative angle is undefined: x86 wraps (no bug), ARM gives 0 (the bug of #9), so the
PC alone cannot show it.

    sudo apt-get install g++-arm-linux-gnueabihf g++-arm-linux-gnueabi qemu-user
    ./build.sh <Arduino-FOC checkout> <tag>         # out/<tag>_x86, out/<tag>_armhf, out/<tag>_armsf
    ./out/<tag>_x86                                 # errors against libm, values, angle_openloop to negative targets
    qemu-arm out/<tag>_armsf 40000                  # same on ARM (fewer points: qemu is slower)
    qemu-arm out/<tag>_armsf dump out/<tag>_armsf.bin   # _sin/_cos on -2000..2000 rad by 1e-3, _atan2 on 2 M random
                                                        # normal floats (|x| = |y| included): bit-exact comparisons

The PR versions were made by applying each PR diff to Arduino-FOC dev ae7b3ad (git worktrees). Results:
docs/test-log.md (2026-12-17).
