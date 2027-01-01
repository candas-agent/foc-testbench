# Next bench session: measurements to do

Pending measurements found while working on the model or the tools without the board. Each one needs the user at the
bench; anything that moves the motor or flashes needs their go in that session (CLAUDE.md safety rules). Remove an
item once its result is in docs/test-log.md.

## Board consumption (for the simulated supply current)
- Supply current, read on the lab supply display: motor disabled (logic, regulators) and enabled at 0 V (gate drive
  and switching, no motor current), at the board's PWM frequency; if possible also at a second frequency (the
  switching part should scale with it).
- Boards: GD32F130 split (already: 0.04 / 0.08 A at 26 V, 16 kHz, 2026-11-22: repeat with a better reading if
  possible), Gen 1 F103, B-G431B-ESC1.
- Then: two board parameters in the model (idle current, switching current while the driver is on) and in the page
  presets (added 2026-12-10 as a request).

## B-G431B-ESC1
- Loop time with `XP` (observer off and on): the page uses estimates (60 / 80 us). An exactly periodic 80 us loop
  locked to the PWM in the model (docs/test-log.md 2026-12-10, loop jitter).
- Loop time jitter, if the profiler can show it (the page assumes +-1 % on every board).
- Sensorless from standstill (observer as the sensor): torque mode worked before (user report, conditions not
  logged); velocity mode start at 2 / 5 / 10 rad/s (the model is uncertain there with the measured wheel friction).
- `tools/charac_run.py deadtime`: Ud and the knee i0 (never measured on this board), and the sense noise.

## GD32F130 split
- `tools/charac_run.py` (deadtime, fluxzero, friction, inertia), then DT = 2.2 x i0.
- PHASE_RESISTANCE: config.h has 0.1664, the bench fits give ~0.48 (observer floor 5 rad/s -> 2 in the model).
- Dead-time compensation none / ramp (DT 2.2 x i0) / physical shape (needs a build of the patched library,
  test_native/benchfw/patches/dt-physical-shape.patch): current quality and observer in parallel (DO1) vs the halls.
- Current offsets and the sampling sweep with raw reads; PWM centre from the compare registers.

## Motor alone, no power
- Eddy currents of the 6427 wheel: DE-5000 at 1, 10 and 100 kHz (L and R), wheel locked at the d then q position (test log 2026-12-30: predictions).

## Gen 1 F103
- Cost of the physical-shape compensation in the loop (perf_run).

## Motor measured by the board (#139)
- ESC1 and wheel 6427: ready, one flash, one go, 80 s: docs/motor-session.md.
- Then: time of a step on the F103 (USB only), a board with an encoder and a light motor (cogging, dead-time compensation), a second supply voltage.

## Known library bugs, with a real motor (added 2026-12-29)
All of them are shown on boards by the calculation alone (test log, 2026-12-26 and 2026-12-29: `fixcheck_*`, `fixcheck2_*`). What is left is their effect on a motor,
dev against the fix, low limits, the overcurrent cut on. Simulate the whole sequence first.
- Wheel turned by hand after `init()` and before the first enable: braked by the three low sides (6PWM).
- Motor enabled again after a 0.4 s stop: current peak.
- Torque mode that cannot run (current mode without a resistance): the last voltage stays.
- Open loop with `estimated_current`, backward: the motor stalls.
- `characteriseMotor()`: R and L against the LCR meter (blocking, no overcurrent cut: named in the go).
- Second calibration by `MFR` with the speed control loaded: jolt. Open loop some turns, then position control: the turns are made again.
- `dc_current`: jump of the current when its useful part changes sign. Last, the motor may run away.
- `Trapezoid_150`: current for the same torque. Current sensors A and B swapped in the firmware: alignment, then current control at a low limit.
- `monitor()` and `feed_forward_current` with a current control: voltage and current with and without.
- Needs a stepper motor and its driver: sensors swapped, low side sensing, hybrid alignment and voltage limit.
- F103 with the motor on a timer without repetition counter (TIM2 to TIM5), no power needed: a real signal on a sense pin (wire from a timer output, low
  around the top of the count), to see that low side sensing keeps the right side while the duty cycles are written (test log, 2027-01-01: no answer on USB alone).
Not to be done with power: software 6PWM with a phase off (both transistors may be on).
