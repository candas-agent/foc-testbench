# The board measures its own motor (src/motorid)

Candas1/simplefoc-work#139. **Simulation only: no real motor measured yet.** Results: test log, entries "#139".

Two tests, about 3.4 s: wheel held still (R, dead time, Ld, Lq), then free, one turn each way (flux, Halls, inertia, dry and viscous friction,
bump once per turn). Usage: `mid_start`, then `mid_period` in the PWM interrupt, `mid_poll` in the main loop, `mid_finish` at the end.

## What it needs
Each input is measured, given by hand, or absent; each constant already known can be given (`known`). `how[]` tells for each result: found, given,
to multiply by the bus voltage (`MID_PER_VOLT`), or not found (`MID_NO`).

| Absent | What is left |
|---|---|
| nothing | everything |
| bus voltage | everything per volt, dead time in seconds; everything in real units if the flux (KV) or R is given, and then the bus voltage too |
| Halls | R, Ld, Lq, dead time |
| phase currents | flux only; **no overcurrent protection**, the voltage is the only limit (`volt_rest`) |
| phase currents, but bus current measured | flux, R and dead time (rough) |
| phase currents and Halls | nothing |

R, Ld, Lq and dead time given: the wheel is not held, 1.2 s in all.

## Limits
- `mid_limit(&config, amps)`: jumps of 60 % of the current limit, stops above the limit. Set `volt_held` too (about twice the voltage of the test
  current at rest): without it a dead current sensor is only seen at the end and the current is not limited (68 A simulated).
- A current sensor that reads x % wrong gives R, L, inertia and friction x % wrong. Nothing inside the test shows it if both are wrong alike.
- Friction without a whole turn each way: the bump once per turn passes for friction. Heavy wheels stop at 1.5 s per way.
- Checks for a fault: result code (`MID_TRIP`, `MID_FAILED`, `MID_BLIND`), `used` (phase opened while turning: low), `uneven` (tight spot, Hall out of
  place), `hall[]`, spread of `phase[]`, and the constants against those of the same motor when it was good. `left` is NOT a good alarm.

## Other steps (same rules: `..._start`, `..._period` in the PWM interrupt, `..._finish`)
- `angle_id`: angle sensor (magnetic sensor, encoder). A current vector drags the rotor one turn forward, then back at half the current. Gives direction,
  pole pairs, electrical zero and the error curve of the sensor; `angle_true()` corrects a reading, `angle_halls()` feeds the free wheel test of `motor_id`
  on a motor without Halls. Default turn 0.5 s; a rotor heavy for its torque needs a slower one (`angle_turn()`). Refused (`ANGLE_FAILED`): try half the speed,
  then more current (friction above 35 % of the torque of the test current).
  Cogging torque: same step built with `ANGLE_WAVES=8`, the waves of the motor in `.order` and a turn of 4 to 8 s; do not use the sensor curve of that run.
- `pulse_id`: inductance at several currents (saturation) and delay between a duty cycle and the current read. 1.1 s.
- Without any angle sensor: `test_native/motorid/openloop.cpp`, a study on the PC in floating point, not code for the board yet. Flux, inertia and total friction.
- With the sensor classes of SimpleFOC (Halls, encoder, magnetic): `test_native/motorid/library/SensorMotorCharacteriser.h`, a trial, `sensors.py` runs it on the simulator.
- With everything SimpleFOC already has, sensor or not, and nothing to give but the motor: `test_native/motorid/library/MotorCharacteriser.h`, a trial (`meter.run()` after `initFOC()`). Each value comes with its margin. Needs a precise `_sqrt` (candas-agent/Arduino-FOC PR 19), else KV is about 1.5 % off. `one_object.py`, `one_object_random.py` and `one_object_faults.py` run it on the simulator. Same file as `src/utilities/motorcharacteriser` of the drivers fork (branch `claude/project-thread-05r2np`), with its README: change both together.
- `tune`: gains of the SimpleFOC current and speed loops from the constants above.

## Size
`MID_EVERY` (periods per sample kept, default 4), `MID_MECHANICS=0` (no inertia, no friction, nothing without phase currents), `MID_REAL=float`.

Compiled by GCC for the F103 (build 52573308416), motor_id.c alone:

| Build | flash | RAM |
|---|---|---|
| default | 11.0 KB | 2.9 KB |
| `MID_REAL=float` | 10.6 KB | 2.5 KB |
| `MID_MECHANICS=0` (R, L, flux, dead time, Halls) | 7.1 KB | 2.0 KB |

The other steps (build 52578849116), each on its own: `angle_id` 4.1 KB flash / 0.3 KB RAM, `pulse_id` 2.1 / 0.2 KB, `tune` 0.3 / 0 KB.

Plus the compiler's arithmetic routines: `float` ones are already there with SimpleFOC; the default also brings the `double` ones, 2.4 KB more in the whole program
than with `float`. The RAM is only needed during the measurement. No accuracy lost against the earlier 6 KB of RAM; `MID_EVERY=8` saves 0.5 KB more (KV 0.5 %, inertia 0.7 %).
