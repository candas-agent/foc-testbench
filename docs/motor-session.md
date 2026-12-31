# Bench sessions: the motor measured by the board (Candas1/simplefoc-work#139)

Two sessions with the same steps and the same tool: the ESC1 with the hoverboard wheel first, then the [Phoque2 with the 5065](#phoque2-and-the-5065-with-its-encoder).

## ESC1 and the wheel 6427

First run of `MotorCharacteriser` (Arduino-FOC-drivers fork, `src/utilities/motorcharacteriser`) on a real motor. **Prepared and played on the
simulator only (2026-12-30): nothing was flashed or run.** One firmware (`src/motorsession`, env `esc1_motorsession`), one tool
(`tools/motor_session.py`), one go, 80 s.

Board: B-G431B-ESC1, the best current sensing of the bench. Its shunts read about 1.6 % (A) and 2.7 % (B) too much: R and L then read about
as much too low. The F103 6427 board cannot do it: its current sensor of phase A is broken since 2026-12-17.

### Before
1. Motor wires as on 2026-12-21: green OUT1, blue OUT2, yellow OUT3. Wheel free, nothing near it. No AMC1301 module in series.
2. Supply 12 V, limited to 3 A (1 A was enough for the measurements at rest, not to speed the wheel up).
3. Halls on J8 (PB6 / PB7 / PB8, +5 V, GND): not needed. If they are wired, the firmware sees them and adds five steps.
4. Flash `esc1_motorsession` (OpenOCD, `BENCH_PROBE` of the ESC1), no go needed.
5. `python tools/motor_session.py --port COM8`: no motor. Prints the supply, the Halls seen, and the go question. If the supply reads 0, or more than
   8 % away from the meter: stop, the bus voltage cut would be wrong.
6. The owner types the go line. `python tools/motor_session.py --port COM8 --go --log data/<day>/motor_session.log`

### Steps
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

### Limits, shown in the go question
- Current: 5 A set, 3 A used, peak 3.2 A on the simulator. Cut at 5 A in a measurement, 6.5 A elsewhere.
- Bus: cut above 18 V and under 10 V. The wheel that slows down sends energy back; a lab supply does not take it. The measurement avoids it (13.4 V at
  most on the simulator with 100 uF, an estimate for this board).
- No sign of the PC for 0.5 s: motor off. Ctrl+C in the tool: motor off. Each step has a longest time.
- **Not stopped by these protections**: `old_measure` (2 s) and `align_halls` (15 s), functions of the library that do not return before their end. Their
  0.8 V give 3.1 A: (0.8 - 0.28 lost in the dead time) / 0.166 ohm.

### What to expect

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

### Played on the simulator
`test_native/motorid/session/session_sim.py`, the same `session.h` on a simulated ESC1 stage and wheel (values fitted on the board in December), 3 starting
angles, with and without Halls, and 14 faults: PC silent, stop asked, supply cut, 24 V, 9 V, wheel blocked, current sensor dead, inverted or swapped, other motor,
Hall wire open, program held up 20 ms.

Not covered: the code of the STM32G431 itself (ADC, op-amps, timer: other tests), the real bus capacitor, the serial port of the ST-Link.

## Phoque2 and the 5065, with its encoder
**Prepared and played on the simulator only (2026-12-31): nothing was flashed or run.** The motor measured without sensor, then with the SC60228 encoder of the
board, at a current limit of 10 A (owner's choice, 2026-12-31). Firmware `phoque2_motorsession`, same tool, one go, 1 min.

### Before
1. Motor wires as on 2026-12-21 (yellow-yellow, black-blue, red-green), directly on the board, no AMC1301 module in series. Same magnet and mount: the stored zero of
   the encoder depends on them. Bell free, nothing near it: **it goes up to 1700 rpm**. Check by hand that the magnet of the encoder holds.
2. Power Shield on, for its capacitors. Its brake resistor is not used, the gate of its transistor is held low. Supply 12 V, limited to 3 A.
3. Flash: the bench firmware goes to the USB loader with `EB`, this one with `python tools/motor_session.py --port COM7 --boot`, then dfu-util or STM32CubeProgrammer
   (docs/pitfalls.md). Main supply on.
4. `FAILED gate driver` on the serial port: the DRV8323 did not keep its settings, nothing runs. Look at it before anything else.
5. `python tools/motor_session.py --port COM7`: no motor. The supply must read within 8 % of the meter: its reading was rewritten for this firmware. The encoder must be seen,
   else its steps are left out.
6. The owner types the go line, then `--go`.

### Steps
| Step | What it does | It stops the session if |
|---|---|---|
| check | supply voltage, encoder, motor off | supply outside 11 to 13 V |
| zero | outputs on, 0 V, 1.5 s | more than 0.3 A |
| measure1, measure2 | the measurement twice, limit 10 A, no sensor | refused, or R outside 0.02 to 0.06 ohm, KV outside 240 to 350 |
| measure_low | the same, limit 8 A | same |
| link_encoder | encoder with its stored zero 3.7368 and direction; nothing moves | - |
| measure_encoder1, measure_encoder2 | the measurement with the encoder, limit 10 A | same |

The measurement corrects the zero of the encoder when it is more than 2 degrees wrong: `zero_deg` of measure_encoder1 is the error of the stored one (18 to 20 degrees
suspected), measure_encoder2 must give nearly 0.

### Limits, shown in the go question
- Current: 10 A set, 6 A used, peak 6.7 A on the simulator. Cut at 10 A in a measurement, 11 A elsewhere. The current sensing ends at 13.75 A. Phase U is not measured: minus
  the sum of the two others.
- No step is held by a voltage alone. The first rise of the voltage stops at 0.57 V, about 8 A, if the current sensing does not see the current.
- **Speed: 175 rad/s (1700 rpm)**, forward and back, 1 to 2 s per measurement; more than the 30 rad/s accepted in December, so it is in the go line. Cut at 250 rad/s with the
  encoder only: without sensor the board does not know it on its own. A lower voltage makes it slower, but then the test is refused or takes 8 A and
  raises the bus to 15.7 V (simulator, limits of 1 to 3 V).
- DRV8323: a short circuit is cut by the chip above 83 A in a shunt and stays cut (by default 333 A, and the chip starts again by itself). Any fault of the chip, a too
  hot one included, stops the session. These protect the board, not the motor.
- **No temperature** of the motor or of the board: one session, then a pause.
- Bus: cut above 18 V and under 10 V.

### What to expect
| | Reference | Simulator |
|---|---|---|
| R [ohm] | 0.033 (LCR meter 0.031 + 0.002 estimated for the board) | 0.033 |
| Ld / Lq [mH] | 0.011 / 0.0165 at 1 kHz | 0.0111 / 0.0168 |
| KV | 294 | 291 |
| Inertia [kg.m2] | 8.2e-5 | 8.3e-5 |
| Friction at 3 rad/s [N.m] | 0.0162 | 0.017 |

Success: the measurements agree within their margins, with and without the encoder; R within 10 % (wires and board count as much as the margin of the meter), KV within 2 %, L
within 10 %, inertia and friction within 10 %.

### Played on the simulator
`session_sim.py --board phoque2`: 31 cases. 14 sessions reach the end (6 starting angles, no encoder, program held up 20 ms, bus of 470 and 220 uF, supply that
absorbs, noise x2, friction x2, cogging x2): R within 1 %, Ld, Lq, KV, J within 2 %, friction within 13 %. An encoder zero wrong by 19 degrees is found within 2 degrees, then
0.1. Highest current 7.3 A and bus 14.7 V, with the cogging doubled; 6.8 A and 12.2 V otherwise. The 17 faults all end with the motor off: PC silent, stop asked, supply cut (also at
full speed), fault of the DRV8323, 24 V, 9 V, motor blocked, current sensor dead, inverted or swapped, other motor, encoder that stops or is reversed.

Not covered: the code of the STM32G431 (ADC, SPI, DRV8323, bus voltage: compiled only), the SC60228 itself (a 12-bit SPI encoder stands for it), the gain errors of the
current sensing, the heat.
