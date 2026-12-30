# Bench session: the motor measured by the board (Candas1/simplefoc-work#139)

First run of `MotorCharacteriser` (Arduino-FOC-drivers fork, `src/utilities/motorcharacteriser`) on a real motor. **Prepared and played on the
simulator only (2026-12-30): nothing was flashed or run.** One firmware (`src/motorsession`, env `esc1_motorsession`), one tool
(`tools/motor_session.py`), one go, 80 s.

Board: B-G431B-ESC1, the best current sensing of the bench. Its shunts read about 1.6 % (A) and 2.7 % (B) too much: R and L then read about
as much too low. The F103 6427 board cannot do it: its current sensor of phase A is broken since 2026-12-17.

## Before
1. Motor wires as on 2026-12-21: green OUT1, blue OUT2, yellow OUT3. Wheel free, nothing near it. No AMC1301 module in series.
2. Supply 12 V, limited to 3 A (1 A was enough for the measurements at rest, not to speed the wheel up).
3. Halls on J8 (PB6 / PB7 / PB8, +5 V, GND): not needed. If they are wired, the firmware sees them and adds five steps.
4. Flash `esc1_motorsession` (OpenOCD, `BENCH_PROBE` of the ESC1), no go needed.
5. `python tools/motor_session.py --port COM8`: no motor. Prints the supply, the Halls seen, and the go question. If the supply reads 0, or more than
   8 % away from the meter: stop, the bus voltage cut would be wrong.
6. The owner types the go line. `python tools/motor_session.py --port COM8 --go --log data/<day>/motor_session.log`

## Steps
Each one starts 1.5 s after the one before, motor off in between, only if the one before succeeded.

| Step | What it does | It stops the session if |
|---|---|---|
| check | supply voltage, Halls, motor off | supply outside 11 to 13 V |
| zero | outputs on, 0 V, 1.5 s | more than 0.3 A |
| measure1, measure2 | the measurement twice, limit 5 A, no sensor | refused, or R outside 0.10 to 0.25 ohm, KV outside 14 to 21 |
| measure_low | the same, limit 4 A: R must not change | same |
| old_measure | `characteriseMotor(0.8)` of the library | - |
| align_halls, measure_halls | `initFOC()` with the Halls, then the measurement with them | not found, refused |
| slow_plain, slow_compensated | 2 rad/s, 2 A at most, without then with the compensation of the dead time | speed not held |
| speed | 0 to 3 rad/s with the calculated gains (3 Hz, for the Halls), then switched off | speed not held |

## Limits, shown in the go question
- Current: 5 A set, 3 A used, peak 3.2 A on the simulator. Cut at 5 A in a measurement, 6.5 A elsewhere.
- Bus: cut above 18 V and under 10 V. The wheel that slows down sends energy back; a lab supply does not take it. The measurement avoids it (13.4 V at
  most on the simulator with 100 uF, an estimate for this board).
- No sign of the PC for 0.5 s: motor off. Ctrl+C in the tool: motor off. Each step has a longest time.
- **Not stopped by these protections**: `old_measure` (2 s) and `align_halls` (15 s), functions of the library that do not return before their end. Their
  0.8 V give 3.1 A: (0.8 - 0.28 lost in the dead time) / 0.166 ohm.

## What to expect

| | Reference | Simulator |
|---|---|---|
| R [ohm] | 0.166 (LCR meter 0.155 + 0.011 for the board) | 0.164 |
| Ld / Lq [mH] | 0.357 / 0.515 at 100 Hz, 0.347 / 0.423 at 1 kHz | 0.36 / 0.48 |
| KV | 17.17 | 17.16 |
| Inertia [kg.m2] | 0.0053 to 0.0058 | 0.0057 |
| Friction at 3 rad/s [N.m] | 0.186 | 0.182 |
| `characteriseMotor()` R, Ld, Lq | - | 0.35, 0.36, 0.53 |

- With Halls the compensation of the dead time changes nothing on the simulator (same current and speed ripple): the errors of the Halls are larger.
- Success: 3 measurements that agree within their margins, R within 5 %, KV within 2 %, Ld within 5 %, inertia and friction within 10 %. Lq between its two
  LCR values.

## Played on the simulator
`test_native/motorid/session/session_sim.py`, the same `session.h` on a simulated ESC1 stage and wheel (values fitted on the board in December), 3 starting
angles, with and without Halls, and 14 faults: PC silent, stop asked, supply cut, 24 V, 9 V, wheel blocked, current sensor dead, inverted or swapped, other motor,
Hall wire open, program held up 20 ms.

Not covered: the code of the STM32G431 itself (ADC, op-amps, timer: other tests), the real bus capacitor, the serial port of the ST-Link.
