# Native firmware (simfw)

The bench firmware itself — `src/main.cpp`, `lib/testbench` (bench.cpp, commands, safety, dbg, recorder),
SimpleFOC (BLDCMotor, BLDCDriver6PWM, LowsideCurrentSense, HallSensor, Commander) and Arduino-FOC-drivers
(SmoothingSensor, MXLEMMING observer) — compiled for the PC with the flags of the `gd32f130` or `esc1` env, and
run on the board and motor model (`plant.cpp` of the Arduino-FOC-sim submodule, `ext/arduino-foc-sim/sim/model`;
`git submodule update --init` after cloning). Use it to try a firmware change, a command sequence or a
tool before flashing. Not a replacement for the board: validate there (CLAUDE.md).

    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>   # commits of the env (platformio.ini)
    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> esc1   # B-G431B-ESC1 -> ./simfw_esc1
    OBJTAG=dev ./build.sh <SimpleFOC dev> <drivers dev> f103-dev  # Gen 1 board, plain SimpleFOC -> ./simfw_f103-dev_dev
    OBJTAG=combo ./build.sh <compensation + hall decay> <drivers dev> f103          # -> ./simfw_f103_combo
    ./sim_lowspeed.py --fw ./simfw_f103-dev_dev        # tools/lowspeed_campaign.py protocol and metrics
    ./lowspeed_compare.py                              # the 17 low speed rows of the F103 bench (test-log 2026-12-09)
    ./lowspeed_floor.py --fw ./simfw_f103 --xa keep    # lowest velocity held without stall, both directions (#67)
    ./leg_deadtime.py --fw ./simfw_f103_cal --fw-swab ./simfw_f103_swab  # per leg dead time vs the board's running edge pattern (#99)
    ./simfw script=examples/smoke.txt                  # calibration, open/closed loop, safety cuts
    ./ideal_check.py ./simfw_f103-dev_dev32 [--wrap]   # ideal plant: what the library itself leaves (32-bit build, ARCH in build.sh)
    ./offset_round.py 0.085 ./simfw_f103-dev_A ./simfw_f103-dev_B   # calibrateOffsets offset error per library version (#103)
    ./big_angle.py ./simfw_f103-dev_dev32                  # float precision after many turns: angle / openloop / velocity (#103)
    python3 edge_cases/hall_lost_edges.py ./simfw_f103-dev_dev32   # edge cases (sensor faults, saturation, mode changes, 3 motors): docs/edge-cases-2026-12-17.md
    printf 'ME1\n@2\n?\n' | ./simfw                    # or commands on stdin / typed
    ./simfw serve=5555                                 # real time server for the Python tools (below)

## Boards

The board header (`include/board_*.h`) is chosen at build time as on the MCU (`gd32f130`: `BOARD_GD32F130_SPLIT`,
`esc1`: none, the default of config.h, `f103` / `f103-dev`: `BOARD_STM32F103_SPLIT`, the latter with
`BENCH_NO_DEADTIME` for plain SimpleFOC). What the headers do not say comes from the board profile at the top of
simfw.cpp (all can be changed with `key=value`):

| | GD32F130 split (`simfw`) | B-G431B-ESC1 (`simfw_esc1`) | Gen 1 STM32F103 (`simfw_f103*`) |
|---|---|---|---|
| bus, PWM, programmed dead time | 25.8 V (firmware 26), 16 kHz, 0.83 us | 12 V, 25 kHz, 0.8 us (dead_zone 2 %) | 26 V, 16 kHz, 0.625 us (dead_zone 1 %) |
| switching delay `tsw` (adds to the dead time) | +0.75 us, fitted (calibration 0.576 V, bench 0.605) | **-0.12 us**, coss 15 nF, rds 11 mOhm, fitted 2026-12-21 on the board static vector sweep 0.24-3 A and 4 A ramps (#110; before -0.43 us, calibration 0.113 V) | +0.2 us, node capacitance `coss` 3 nF, motor + board resistance 0.19 Ohm (board 6427, fitted 2026-12-21 on its static vectors, charac_run deadtime and the 6th harmonic of the current while turning, #77) |
| current sense | R_ds_on (= the sense resistance 8 mOhm, also the model's conduction drop: rds_sense), 2 phases, noise 0.20 A (fitted, `noise_check.py`), +0.2 V with the MOSFETs off | 3 shunts + op-amps, noise 0.04 A, 0 A when off; reads +1.6 / +2.7 % on A / B (`gaina` / `gainb`, AMC1301 module 2026-12-20); motor 6427 reference values by default (R 0.155, Ld 0.357 / Lq 0.515 mH at 100 Hz, KV 17.17) with eddy currents (inductance falling with frequency: `ed` 0.162 / `eq` 0.317, corners `fe` 2170 Hz / `feq` 880 Hz, DE-5000 wheel locked 2026-12-21) | R_ds_on (= sense resistance, rds_sense), 2 phases, noise 0.085 A in uncalibrated read amps (0.063 / 0.060 A real; measured at 0 V, unchanged by the #94 fix), +0.2 V off; reads 35 / 43 % high (`gaina` / `gainb`, multimeter on board 6427, 2026-12-13); run time Vbus read: true = 1.0706 x read + 0.76 V (`vbus_k`, `vbus_off`) |
| position sensor | halls (SmoothingSensor) | none: open loop, observer in parallel | halls with the measured edge errors (`hall_calib.py` table) |
| commands (on the board) | RTT | Serial | RTT |
| loop `loop_us` / `loop_obs_us` | 219 / 286 us (measured) | 60 / 80 us (**estimate**, not measured) | 505 us measured while running (board 6427, 2026-12-13; 431 us on the other board), +31 us (`loop_comp_us`) with the compensation active |
| wheel `J`, `tc`, `B`; offsets `offa`, `offb` | 0.01, 0.05, 0.002 (guesses); 0 | 0.01, 0.05, 0.002 (guesses); 0 | 0.0057, 0.177 Nm, 0.00289 (board 6427, 2026-12-16, reference Kt); -0.01 A (after the start-up calibration with the #94 fix); once per turn torque 0.004 Nm (`cog`, `ncog` 1), hall edge jitter 1 deg (`hjit`) |

`circuit=1` (F103 only, off by default): a second F103 power stage, the reduced form of a leg simulated in ngspice from the
EFeru schematic: unequal dead times (`tasym`: 0.66 us before the high side, 1.27 us before the low side), charge of the bootstrap
diode (`qboot`), R 0.172 Ohm, and the measured back-EMF shape of the motor (`h5`, `h7`; `h5=0 h7=0` removes it). Current sense, halls and mechanics are those of the reference board. To run a test on both
and see whether its result depends on the shape of the dead-time loss. The unequal dead
times are seen on the board's phase currents (Candas1/simplefoc-work#77), not measured on the gates yet (Candas1/simplefoc-work#138).

`eddy=1` / `eddy=2` (F103, ESC1, `phoque2-wheel`; off by default): eddy currents of the 6427 wheel, values from the LCR meter with the
wheel locked. `eddy=1`: one part per axis (already the default of the ESC1). `eddy=2`: two parts; the fast one gives the peak of the
phase current after each PWM edge seen on the board. Use it to study the current within the PWM period; it changes neither the
speed ripple, nor the static vectors, nor the measured R (docs/test-log.md, 2026-12-30). It sets `Ld`, `Lq`, `ed`, `eq`, `fe`, `feq` and, with
2, `ed2`, `eq2`, `fe2`, `feq2`; each key can also be given alone, on every board, and wins over `eddy`.

The library generic code is the same for both envs (test/gd32-deadtime = feat/deadtime-compensation + the GD32
driver, which the simulation replaces): one checkout builds both.

## What is replaced

Only the lowest layer, everything above runs unchanged:

| firmware | simulation |
|---|---|
| `_configure6PWM` / `_writeDutyCycle6PWM` (SimpleFOC hardware_api) | duties and phase states (OFF = both MOSFETs off) to the model; PWM frequency and `dead_zone` set the model's dead time |
| `_configureADCLowSide` / `_readADCVoltageLowSide` / `_driverSyncLowSide` | sampled phase current (start of period, noise) -> 1.65 V + i * CS_SHUNT * CS_GAIN, 12 bit; 3rd phase when `CS_PINS` has one; GD32: +0.2 V on a phase whose MOSFETs are off (the R_ds_on sense reads ~-10 A when the driver is disabled, as on the board) |
| hall pins, `attachInterrupt` | hall levels of the model, handlers called at the edge time |
| `analogRead(VBUS_PIN)` | model bus voltage (capacitor voltage, not the supply setting) / VBUS_GAIN, 10 bit |
| `Serial` (all boards: built with `BENCH_FORCE_SERIAL`, RTT not simulated) | console output with the sim time, input from the script / the server |
| `micros()`, `delay()` | model time: blocking code (`_delay(1000)` at start-up, calibration) advances the model |
| MCU time | each `loop()` advances the model by `loop_us` (observer off) or `loop_obs_us` (`DO1`), board profile |

`stub/SimpleFOC.h` includes only the SimpleFOC headers the firmware uses (the full header needs SPI/Wire).
Not in this build: `BENCH_PROFILE` (DWT cycle counter: `XP`, `XB` absent), the GD32 registers / clock code, RAM
and flash limits (build the env with PlatformIO for those), interrupt latency.

## Script / console

| line | action |
|---|---|
| `<command>` | firmware command through the serial input (`ME1`, `MC1`, `D0.6`, `DC1.5`, ...), executed by the next `loop()` |
| `@<s>` | run the firmware for this sim time |
| `?` | dbg variables, the true motor state, bus voltage and supply current |
| `set <key>=<value>` | change a model parameter while running: `tl` (load torque), `offa`, `J`, `vbus`, `locked`, ... |
| `trace <file> <ms>` / `trace off` | CSV of dbg + true currents, speed and angle |
| `# ...`, `quit` | comment, stop |

Arguments `key=value`: the model parameters of benchsim (`R`, `J`, `tc`, `cog`, `offa`, `offb`, `hhyst`, `seed`, ...,
see `./simfw` source `cfg`), `loop_us`, `loop_obs_us`, `adc_mid`, `adc_off_shift`, `adc_empty`, `adc_bits`, `stamp`, `echo`.
Bus (`ext/arduino-foc-sim/sim/model/plant.h`): capacitor `cbus` [F] fed from the supply `vbus` through `rsup` [Ohm]; the supply sources up to
`isrc` [A] (0: no limit) and absorbs at most `isink` [A] (a lab supply: 0, so braking energy charges the capacitor
and the bus rises). Board profile: GD32 1000 uF, ESC1 100 uF (estimates, not measured), `rsup` 0.1, `isink` 0,
`isrc` 0 (a lab supply; a battery: `rsup` 0.2, `isink` 50); `cbus=0`: ideal bus (benchsim default, results as before); `esr`: series resistance
of the capacitor [Ohm] (0; about 0.04 for one electrolytic capacitor, assumed). Inverter input current: the phases tied to
the + rail (high side on, or the upper diode conducting during the dead time).
`adc_shunt=1` (start-up only, default 0): the readings come from shunts under the low side MOSFETs (ESC1), settling time `tset`.
`offa/offb/gaina/gainb` are applied after the start-up offset calibration (drift), the calibration itself is the
real `LowsideCurrentSense::calibrateOffsets()` (driver enabled, `CS_CALIBRATE_DRIVER_ENABLED`).
A read before the ADC's first conversion after `_configureADCLowSide` returns 0 V (`adc_empty=1`, default), as the
data register of the STM32 boards (simulated board: 0 by default for now, #104): a library without the #94 fix (`dev`) then gets the boards' start-up offset error
(-0.8 mV, about -30 mA on the F103); `adc_empty=0` returns the last sample instead (before #104: taken with the
driver still disabled, +`adc_off_shift`, +5 mA on the F103).

## Python tools against the simulation

    ./simfw serve=5555 &
    BENCH_SIM=127.0.0.1:5555 python tools/bench_cmd.py --port rtt --env gd32f130 X D S
    BENCH_SIM=127.0.0.1:5555 python tools/ol_run.py --port rtt --env gd32f130 --voltage 1.8 --speed 0.5 --comp 0.605 --equal

With `BENCH_SIM` set, `--port rtt` reaches the simulator's serial port whatever the board (`--env esc1` with
`simfw_esc1`). The server request `X <key>=<value>` (`port.link.request`) is `set` of the scripts: a fault in the middle of a
tool's run, e.g. `X hall_stuck_a=1`, `X locked=1`.

Virtual scope: `scpi=<port>` (with `serve`) adds a Rigol DS1000Z on that port, the SCPI subset of `tools/bemf_capture.py`
and `tools/bemf_coast.py` (`--ip 127.0.0.1 --scope-port <port>`): CH1, CH2, CH3 = phases A, B, C to the board ground,
star point (`scope_vn`, default half the bus) + the model's back-EMF (fundamental + h5 + h7) while the phases float, the PWM edges while driven (no dead time, no ringing),
body-diode clamps while a current decays; 8 bit, `scope_noise` V rms (default 0.01). Details in `vscope.h`.

    ./simfw_f103_combo serve=5555 scpi=5556 h5=0.05
    BENCH_SIM=127.0.0.1:5555 python tools/bemf_coast.py --ip 127.0.0.1 --scope-port 5556 --repeat 2 --outdir /tmp/bc

`tools/board_mem.py`: with `BENCH_SIM` set, `BoardMemory` reads `dbg`, `rec_buf`, ... from the simulator and
`RttPort` sends the commands to it (no probe, no ELF). The server runs in real time (the tools time their runs with
the wall clock; `speed=` changes the ratio). Tools that use pyOCD directly (registers, equiv tests) do not work.
**Without `BENCH_SIM` the tools talk to the real board**: the CLAUDE.md safety rules apply.

## Simulated board

Simulated board (`include/board_sim.h`, `BOARD_SIM`): the power stage values the firmware uses are variables set by
the simulation before `setup()` (`fw_vsup` SUPPLY_VOLTAGE, `pwm` frequency, `dz` dead zone, `shunt`, `csgain`
(inverting), `csn` 2 or 3 measured phases, `ppr` encoder lines; defaults: the GD32F130 board); one build per position
sensor: `sim-hall` (GD32 halls, known alignment), `sim-encoder` (SimpleFOC `Encoder`, A/B quadrature without index,
added to bench.cpp under `ENCODER_A_PIN` for this board only: counts from the power-up position, initFOC aligns it
and moves the motor during the start-up), `sim-sensorless` (MXLEMMING observer linked as the motor sensor from the start, `OBSERVER_LINKED`: no open
loop, no alignment, as in the MXLEMMING example). `./build.sh <lib> <drivers>
sim-encoder` -> `./simfw_sim-encoder`. The model side is the GD32 profile.

Simulator-only setting (`BENCH_SIMULATOR`, set by build.sh for every board): `MLU<V>` sets the voltage
limit of the current controllers in closed loop (default and board value: FOC_VOLTAGE_LIMIT 4 V, which the board
firmware restores every loop). With KV 17 and 15 pole pairs the back-EMF reaches 4 V at ~10 rad/s: above, the
current PI is saturated and the speed stays there. The overspeed cut is 15 rad/s in the firmware (`XS<rad/s>`, 0 = off),
the overcurrent cut 4 A (`XI<A>`); XI0 means off in the BENCH_SIMULATOR builds only (on the board 0 A cuts at once).

The web page that ran these builds in the browser moved to its own repository, with the simulated board and its
own copy of the bench firmware: https://github.com/candas-agent/Arduino-FOC-websim
(page: https://candas-agent.github.io/Arduino-FOC-websim/).

## In the cloud (.github/workflows/virtual-bench.yml)

Every push that touches `test_native/`, `lib/testbench/`, `include/`, `src/main.cpp` or the workflow (or
`gh workflow run virtual-bench.yml --ref <branch>`) builds, with the pinned library commits listed at the top of the
workflow: the 7 native firmwares (gd32f130, esc1, f103-dev on dev ae7b3ad, f103 on the combo d0f4aa3 + b691018,
sim-*), runs `examples/smoke.txt` on `simfw` (fails unless the three safety cuts happen, in order, and no other). Change a pinned commit there and here together.

## Results (2026-12-08, libraries dec72e1 / 624b912)

- `examples/smoke.txt`: calibration DC1.5 0.576 V (bench 0.605), closed loop on the halls 2 and 5 rad/s, overcurrent
  cut in 17 ms (static 3 V), heartbeat cut 2.0 s after the last command, run timeout (XT2) at 2.0 s.
- Open loop 1.8 V 0.5 rad/s, D0 / D0.605 DE1: fundamental 1.905 / 1.881 A, THD 9.4 / 4.3 % (benchsim 1.915 / 1.892 A,
  9.2 / 4.3 %; bench 2.05 / 2.02 A, 10.0 / 2.7 %).
- `ol_run.py` through the server (1.8 V, 0.5 rad/s, D0.605 DE1): ia 1.883 A, sensor - open loop angle 79.8 deg el.

## Characterisation routines against the model (charac_check.py)

`./charac_check.py [--profile gd32f130|f103] [--quick]` runs XO, DC1.5, XM, SA and the KV / friction / inertia
procedures on the native firmware and compares each result with the model's true value, then repeats the chain
with one upstream step left wrong (offsets, no dead-time compensation, sensor zero 20 deg el. off). ~1 min per
profile (4 cores). Results of 2026-12-09: docs/test-log.md, docs/charac-check-2026-12-09.md.

`./charac_new.py [--profile gd32f130|f103] [--hoff 20]`: candidate routines checked the same way (dead time + R
from a static vector fit with a commutation loss model, flux + sensor zero from the ud / uq slopes over the speed,
inertia from torque steps with an integral fit). They only use bench commands and dbg variables, so they can run on
the board through RTT once a tool drives them.

`./sampling_sim.py [--voltage 1.2] [--points ...] [--set key=value ...]`: GD32 sampling point sweep on the model, same
test as tools/sampling_sweep.py (open loop 0.5 rad/s, fundamental / residual / mean of ia, ib, then XO) with the ADC
window fitted on the bench sweep of 2026-11-22 (adc_tsamp 1.25 us, adc_tconv 0.31 us); the sampling point is set after
the start-up, as on the bench.

`./adc_runaway.py [case ...]`: what the drive does when the ADC window ends past the compare edge at high duty
(velocity loop up to 45 rad/s, simulator-only limits lifted): ideal ADC, window with S&H tau, cut off, rail sign
flipped (`adc_rail` < 0).

`./obs_floor.py [--speeds ...] [--cases ...]`: low speed limit of the MXLEMMING observer (passive, DO1, while the halls
drive), error sources one at a time (noise, dead time, compensation, observer R, offsets, load); `XV<Ud>,<i0>` (virtual
bench only) feeds the observer the voltage really applied. The trace CSV has an `obs_angle` column.

`./compensate_all.py`: boards with random defects measure themselves (`../motorid/selfcal`), then run with the measured values:
nothing, each compensation alone, all together (ripple, sound band, resistance, step response, lowest sensorless speed; #139). Builds in its header;
library patch patches/deadtime-per-leg.patch, second power stage patches/plant-legtab.patch. Simulator-only commands it uses: `DO2` (the
observer drives), `SE<a>,<b>,<c>` then `ST1` (hall table = ideal grid + these errors), `DL` / `DS<a>,<b>,<c>` (loss and offset of each leg [mV]);
key `calc_us`: calculation time between the reading of the currents and the PWM write.

`./tracking_filter.py halls|observer`: speed control with the velocity (and the angle) given by an angle tracking filter, on the halls
(`SV7`, `SQ<bandwidth>,<damping>`) or behind the MXLEMMING observer (`DO3`, `DQ<bandwidth>,<damping>`), against the other estimates.

`./start_zero.py`: zero of the current sensors measured again before each start (firmware command `XZS`, Candas1/simplefoc-work#98), on the boards of
compensate_all.py: error left per duration and method (`left`), ripple with and without (`run`, `table`), wheel turned by hand meanwhile (`push`).

`./audible_ripple.py`: torque ripple in the audible band (100 Hz - 10 kHz, and with the A weighting) on the F103 6427, 0 to 20 rad/s,
before / after each improvement (loop rate, dead-time compensation, sensor gains, averaged readings, current filter). Uses the script
line `rec <file> <us>`: true torque, id, iq and speed at a fixed step. Model only: no cogging, no sound transmission.

`./dt_shape.py`: dead-time compensation shape and current quality (ia distortion, 6th harmonic of iq) at 2 / 5 rad/s,
0 / 0.3 Nm: none, library linear ramp, physical shape. The physical shape is an experiment on the library
(`patches/dt-physical-shape.patch` on candas-agent/Arduino-FOC d0f4aa38: DT < 0 = knee); binary built with
`OBJTAG=shape ./build.sh <patched library> <drivers> gd32f130` -> `simfw_shape`.

`XD<wc>,<wo>,<b0>` (simulator builds only): linear ADRC velocity control (ESO on the shaft angle, b0 = Kt / J),
`XD0` off, `XD` prints the estimates. `./adrc_compare.py [--profile f103|gd32f130]` compares it with the PI and the
friction feed-forward on a load step, a start from rest and a reversal (results: docs/test-log.md, 2026-12-09).

