# All-integer FOC firmware (experimental)

A field oriented controller for the hoverboard boards without FPU (STM32F103 / GD32F103), written without any
floating point number and without SimpleFOC. Goal: the calculation time of a generated integer controller, in code
that can be read and changed. Bench experiment only (Candas1/simplefoc-work#134); it has not run a motor yet.

- `fixed.h`: the scales (one per quantity, in the type names) and the few arithmetic functions. Start here.
- `hall.h`: electrical angle and speed from the halls, counted in control periods.
- `intfoc.h`, `intfoc.cpp`: settings in mA / mV / mrad/s converted once, `fastStep()` (every PWM period: ADC codes
  in, compare values out) and `slowStep()` (speed, speed PI, speed limit).
- `sine_table.inc`: generated, the formula is in its first line.

Nothing here touches a register: a board file (not written yet) calls `fastStep()` from the ADC interrupt.

Tests on a PC, no board: `test_native/intfoc/build.sh`, then `./unit` (arithmetic against double; every function
checks its range) and `./bench` (this firmware and the same controller in floating point on the simulated board and
motor). Time on the board, calculation only: env `intfoc_cost_f103`, `tools/intfoc_cost_read.py`.
