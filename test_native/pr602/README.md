# simplefoc/Arduino-FOC#602 vs 6PWM (simplefoc-work #61)

Host check of `_stm32_scoreCombination` / `stm32_findBestTimerCombination` before and after upstream PR #602
(Moddingear, head d1258c6, base dev ae7b3ad). No board needed.

    git -C ~/Arduino-FOC fetch https://github.com/simplefoc/Arduino-FOC.git pull/602/head:pr602
    git -C ~/Arduino-FOC switch -c fix602 pr602 && git -C ~/Arduino-FOC apply ~/foc-testbench/test_native/pr602/fix602.patch  # optional
    ./run.sh ~/Arduino-FOC ae7b3ad pr602

`fix602.patch`: `numPins >= 6`, and -6 when any low side is an inverted channel (as before #602).
Results: docs/test-log.md 2026-12-17 "#61 upstream #602".
