# Edge cases on the ideal plant (2026-12-17, Candas1/simplefoc-work#107)

Plain SimpleFOC dev ae7b3add + Arduino-FOC-drivers 624b9125, native firmware built 32 bits
(`ARCH="-m32 -msse2 -mfpmath=sse"`), ideal plant (no noise, no dead time, exact gains, ideal halls, no cogging),
`XR1` (plain SimpleFOC), bench safety cuts off (`XI0 XS0 XT0 XF0`) to see what the library itself does.
Scripts: `test_native/benchfw/edge_cases/` (run from `test_native/benchfw`). New simulator keys for the sensor faults:
`hall_wire`, `hall_stuck_a/b/c`, `hall_drop`, `hall_dropn`, `hall_dup`, `set hall_pulse=<pin>` (simfw.cpp), `fw_pp`
(simulated board: pole pairs given to the firmware), trace column `vbus`.

Motors: hub = F103 6427 wheel (R 0.155, L 0.4 mH, KV 17, 15 pp, 26 V, current limit 2 A, voltage limit 4 V unless
stated); gimbal (R 5, L 2 mH, KV 100, 7 pp, 12 V, 0.5 A); drone (R 0.08, L 25 uH, KV 900, 7 pp, 12 V, 10 A, loop 50 us).
Sensors: halls (SmoothingSensor or raw HallSensor `ST5`), encoder 1024 lines, MXLEMMING observer linked (sensorless).

## Findings by severity

### Critical (motor stuck at high current, or current far above the limit, nothing detects it)

| # | case | result | where |
|---|---|---|---|
| C1 | Sensorless (MXLEMMING), voltage torque mode, drone: velocity 0 -> 500 rad/s, or re-enable / reversal at 500 | observer loses the rotor, motor stopped with **37-48 A continuous** (limit 10), never recovers; foc_current and dc_current modes reach 500 fine | battery_drone.txt |
| C2 | One lost hall interrupt (`hall_dropn=1`) | raw HallSensor at 2 rad/s: **motor stalls for good at the current limit** (angle error -84 deg el.); at 10 rad/s: 13 A peak (limit 2). Cause: `HallSensor::handleA/B/C` read only their own pin, the missed pin keeps a stale level until it changes again (never, if the rotor stops). Reading the 3 pins in each handler (tested): no stall, peak 4 A | hall_lost_edges.py |
| C3 | Voltage torque mode, speed step down or reversal | current not limited: hub 12 -> 5 rad/s 10 A, 33 -> 5 rad/s (limit 13 V) 30 A, reversal 10 -> -10 29 A; drone reversal 77 A | saturation.py, battery |

### High

| # | case | result |
|---|---|---|
| H1 | `enable()` while the rotor turns (disable 0.1-0.2 s, enable) | PIDs reset to 0, no back-EMF: hub 4.7-8.5 A (limit 2), speed 10 -> 3 rad/s; drone 19-36 A (limit 10) |
| H2 | Torque mode change at speed (foc_current -> voltage) | velocity PI output (amps) now read as volts: 11 A, speed 10 -> 1.2 rad/s |
| H3 | Encoder, wrong pole pairs | check `abs(moved*pp - 2pi) > 0.5` cannot see +-1 pole pair above 12 pp: 16 or 17 for 15 = "PP check: OK", motor stalls at the current limit; with friction (0.8 V alignment) the right pp gives a false "fail" (est. 16.3) |
| H4 | Hall wires swapped after the alignment is stored (known zero) | motor stalls at the current limit (2 A) in every swap, no stall detection |
| H5 | One long loop (blocking code) | 10 rad/s: one 5 ms loop 7.6 A, 20 ms 20 A and the wheel reverses briefly |
| H6 | Regenerative braking, foc_current 40 -> 0 rad/s, 1000 uF bus, lab supply that absorbs nothing | bus 26 -> 84 V (no bus overvoltage protection in the library; physics, but a board killer) |
| H7 | Gimbal motor, halls, foc_current / dc_current at +-5 rad/s | speed oscillates +-30 rad/s (voltage mode and encoder fine): to explain (tuning or SmoothingSensor at 7 pp) |

### Medium

| # | case | result |
|---|---|---|
| M1 | Velocity PI windup | 60 -> 5 rad/s: wheel goes back to -0.9 rad/s; 15 -> 5: -2 rad/s undershoot; at the voltage limit (4 V) braking takes 1.0 s instead of 0.6 |
| M2 | Bus sag 26 -> 12 V for 3 s at 20 rad/s, then back | +4.8 rad/s overshoot at recovery, 1 s to settle; true current 16 A spikes at the bus steps (voltage mode 24 A, +7 rad/s) |
| M3 | initFOC failed (rotor blocked) | library only disables: `enable()` stays allowed and runs with zero angle NOT_SET (static vector at the current limit). The bench firmware forces open loop; plain sketches do not |
| M4 | Hall wire unplugged (pin reads 1) while running | not detected, motor keeps running with 1.5-3.5 A instead of 0.4 A, peaks 6-11 A |
| M5 | Reversal 10 -> -10 rad/s, foc_current | 3.8 A peak (limit 2); drone 22 A (limit 10) |

### Low / fine

- Halls with the wrong pole pairs: never detected, but harmless (the electrical angle is right, speed scaled pp_motor / pp_fw).
- Hall wires swapped before `initFOC` alignment: found and corrected, both directions. Rotor blocked during the
  alignment: "Failed to notice movement", init fails. Load up to 1 Nm during the alignment: right zero, PP warning only.
- Double hall interrupts: filtered by the library. One glitch on a hall pin: short transient (3-5 A, no lasting error).
- Loop time jitter up to +-90 %: no effect. Loop 4x slower (2 ms): fine.
- Recalibration of the current offsets (`XZ`) while the wheel still coasts: offsets right, but the 50 % duty brakes the wheel (2.4 A).
- All modes, three sensors, three motors at steady speed: OK except the sensorless floor at low speed (hub 2 rad/s, expected).

Not done: library calibration routines (characteriseMotor, phase resistance / inductance) on the three motors,
encoder / observer sensor faults (encoder lost counts, observer with wrong R / KV).

## Random campaign (2026-12-18, `edge_cases/fuzz_campaign.py`, 2000 seeds)

Each seed: one of the three motors (R, L, KV, J scaled 0.7-1.4), one sensor build, 14 random steps (targets, torque
and motion modes, disable / enable, bus voltage 40-100 %, load, loop pauses 2-20 ms, hall faults). Checks on the true
state every 1 ms: NaN, current above 2x the limit for 20 ms (current modes), stall at the current limit for 1 s,
speed above 1.5x the target for 1 s, current while disabled. Summary: `edge_cases/results/fuzz_0_2000_summary.txt`
(`fuzz_summary.py`), replay one seed with `fuzz_campaign.py replay <seed>`.

- 102 of 2000 runs with an anomaly; 71 of them after a hall fault (stalls, runaways up to 2x the target, 17-88 A on the drone): the hall cases above.
- Without any sensor fault: **sensorless drone, 28 of 203 runs** stalled with 12-56 A continuous (after a torque mode
  change, a target reversal, a bus drop, a re-enable, or a plain target change): C1 is not limited to voltage mode
  from standstill. Sensorless hub / gimbal: stall at the limit after a re-enable at low speed (observer cannot restart, expected).
- Drone, encoder or halls: torque reversal or mode change at full speed, 25-62 A for > 20 ms (limit 10).
- No NaN, no current while disabled, no anomaly with the encoder or halls without faults on the hub and the gimbal.
