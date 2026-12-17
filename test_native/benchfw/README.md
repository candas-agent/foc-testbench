# Native firmware (simfw)

The bench firmware itself — `src/main.cpp`, `lib/testbench` (bench.cpp, commands, safety, dbg, recorder),
SimpleFOC (BLDCMotor, BLDCDriver6PWM, LowsideCurrentSense, HallSensor, Commander) and Arduino-FOC-drivers
(SmoothingSensor, MXLEMMING observer) — compiled for the PC with the flags of the `gd32f130` or `esc1` env, and
run on the board and motor model of `../benchsim` (plant.cpp). Use it to try a firmware change, a command sequence or a
tool before flashing. Not a replacement for the board: validate there (CLAUDE.md).

    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>   # commits of the env (platformio.ini)
    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> esc1   # B-G431B-ESC1 -> ./simfw_esc1
    OBJTAG=dev ./build.sh <SimpleFOC dev> <drivers dev> f103-dev  # Gen 1 board, plain SimpleFOC -> ./simfw_f103-dev_dev
    OBJTAG=combo ./build.sh <compensation + hall decay> <drivers dev> f103          # -> ./simfw_f103_combo
    ./sim_lowspeed.py --fw ./simfw_f103-dev_dev        # tools/lowspeed_campaign.py protocol and metrics
    ./lowspeed_compare.py                              # the 17 low speed rows of the F103 bench (test-log 2026-12-09)
    ./lowspeed_floor.py --fw ./simfw_f103 --xa keep    # lowest velocity held without stall, both directions (#67)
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
| switching delay `tsw` (adds to the dead time) | +0.75 us, fitted (calibration 0.576 V, bench 0.605) | **-0.43 us**, fitted (calibration 0.111 V, bench 0.113) | +0.5 us, fitted (calibration 0.392 V, Est. R 0.56; bench 0.38 V, R 0.57) |
| current sense | R_ds_on (= the sense resistance 8 mOhm, also the model's conduction drop: rds_sense), 2 phases, noise 0.20 A (fitted, `noise_check.py`), +0.2 V with the MOSFETs off | 3 shunts + op-amps, noise 0.04 A, 0 A when off | R_ds_on (= sense resistance, rds_sense), 2 phases, noise 0.085 A in uncalibrated read amps (0.063 / 0.060 A real; measured at 0 V, unchanged by the #94 fix), +0.2 V off; reads 35 / 43 % high (`gaina` / `gainb`, multimeter on board 6427, 2026-12-13); run time Vbus read: true = 1.0706 x read + 0.76 V (`vbus_k`, `vbus_off`) |
| position sensor | halls (SmoothingSensor) | none: open loop, observer in parallel | halls with the measured edge errors (`hall_calib.py` table) |
| commands (on the board) | RTT | Serial | RTT |
| loop `loop_us` / `loop_obs_us` | 219 / 286 us (measured) | 60 / 80 us (**estimate**, not measured) | 505 us measured while running (board 6427, 2026-12-13; 431 us on the other board), +31 us (`loop_comp_us`) with the compensation active |
| wheel `J`, `tc`, `B`; offsets `offa`, `offb` | 0.01, 0.05, 0.002 (guesses); 0 | 0.01, 0.05, 0.002 (guesses); 0 | 0.0057, 0.177 Nm, 0.00289 (board 6427, 2026-12-16, reference Kt); -0.01 A (after the start-up calibration with the #94 fix); once per turn torque 0.004 Nm (`cog`, `ncog` 1), hall edge jitter 1 deg (`hjit`) |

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
| `Serial` (all boards: built with `BENCH_FORCE_SERIAL`, RTT not simulated) | console output with the sim time, input from the script / the server / the page |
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
Bus (plant.h): capacitor `cbus` [F] fed from the supply `vbus` through `rsup` [Ohm]; the supply sources up to
`isrc` [A] (0: no limit) and absorbs at most `isink` [A] (a lab supply: 0, so braking energy charges the capacitor
and the bus rises). Board profile: GD32 1000 uF, ESC1 100 uF (estimates, not measured), `rsup` 0.1, `isink` 0,
`isrc` 0 (page: "Power source" Lab power supply = these; Battery = `rsup` 0.2, `isink` 50; Custom shows the
sliders); `cbus=0`: ideal bus (benchsim default, results as before). Inverter input current: the phases tied to
the + rail (high side on, or the upper diode conducting during the dead time).
`offa/offb/gaina/gainb` are applied after the start-up offset calibration (drift), the calibration itself is the
real `LowsideCurrentSense::calibrateOffsets()` (driver enabled, `CS_CALIBRATE_DRIVER_ENABLED`).
A read before the ADC's first conversion after `_configureADCLowSide` returns 0 V (`adc_empty=1`, default), as the
data register of the STM32 boards (simulated board of the web page: 0 by default for now, #104): a library without the #94 fix (`dev`) then gets the boards' start-up offset error
(-0.8 mV, about -30 mA on the F103); `adc_empty=0` returns the last sample instead (before #104: taken with the
driver still disabled, +`adc_off_shift`, +5 mA on the F103).

## Python tools against the simulation

    ./simfw serve=5555 &
    BENCH_SIM=127.0.0.1:5555 python tools/bench_cmd.py --port rtt --env gd32f130 X D S
    BENCH_SIM=127.0.0.1:5555 python tools/ol_run.py --port rtt --env gd32f130 --voltage 1.8 --speed 0.5 --comp 0.605 --equal

With `BENCH_SIM` set, `--port rtt` reaches the simulator's serial port whatever the board (`--env esc1` with
`simfw_esc1`).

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

## Simulated board (web page)

Simulated board (`include/board_sim.h`, `BOARD_SIM`): the power stage values the firmware uses are variables set by
the simulation before `setup()` (`fw_vsup` SUPPLY_VOLTAGE, `pwm` frequency, `dz` dead zone, `shunt`, `csgain`
(inverting), `csn` 2 or 3 measured phases, `ppr` encoder lines; defaults: the GD32F130 board); one build per position
sensor: `sim-hall` (GD32 halls, known alignment), `sim-encoder` (SimpleFOC `Encoder`, A/B quadrature without index,
added to bench.cpp under `ENCODER_A_PIN` for this board only: counts from the power-up position, initFOC aligns it
and moves the motor during the start-up), `sim-sensorless` (MXLEMMING observer linked as the motor sensor from the start, `OBSERVER_LINKED`: no open
loop, no alignment, as in the MXLEMMING example). `./build.sh <lib> <drivers>
sim-encoder` -> `./simfw_sim-encoder`. The model side is the GD32 profile.

Simulator-only setting (`BENCH_SIMULATOR`, set by build.sh and build_web.sh for every board): `MLU<V>` sets the voltage
limit of the current controllers in closed loop (default and board value: FOC_VOLTAGE_LIMIT 4 V, which the board
firmware restores every loop). With KV 17 and 15 pole pairs the back-EMF reaches 4 V at ~10 rad/s: above, the
current PI is saturated and the speed stays there. The overspeed cut is 15 rad/s in the firmware (`XS<rad/s>`, 0 = off);
the page turns it off at start-up (XS0, like XT0 for the run timeout; Device tab, "Overspeed cut", read back as
`sim_params()[46]`). Same for the overcurrent cut (4 A in the firmware, `XI<A>`): XI0 at start-up, Device tab
"Overcurrent cut", `sim_params()[47]`. XI0 means off in the BENCH_SIMULATOR builds only (on the board 0 A cuts at once).

Phone (window under 700 px): the lab supply (one line), the board / motor / sensor and control loop / torque selects,
an Enable / target / jog bar and the motor view fill the screen; no panel bar: Limits and PID (active loops, motion
downsample) are pop-ups, the gears after the supply and the board / motor / sensor menus open their hardware tabs in a
sheet (Sensor zero in the sensor sheet), ">_" opens the command line and custom commands in a sheet; the graph
controls are behind "⋯". On a computer: Limits, Tuning and Load pop-ups, the Configuration card below for everything. Firmware settings changed in the page or typed (limits, XS, XT, XI, PID,
D, DT) are sent again after a restart (↻ setting, Restart, sensor change), and so is the control (control loop,
torque mode, target, and the last Enable / Disable of the user: a safety cut is cleared by a restart); Reset all
forgets them.

Lab supply (in place of the digital read out): the true bus voltage and the supply current (0.1 s average), CV /
CC (CC: the current limit is reached and the bus sags), - / + buttons beside each value (voltage `vbus` by 0.5 V,
current limit `isrc` along 0.05 ... 20 A and none; held: repeats; the set value is shown 1.5 s; the limit is no longer
part of the lab / battery presets) and the ON / OFF output button beside the digits. The board is powered by the supply as on the bench: OFF stops everything, ON is a power-up (new start-up of
the firmware, model parameters and firmware settings kept).

## In the cloud (.github/workflows/virtual-bench.yml)

Every push that touches `test_native/`, `lib/testbench/`, `include/`, `src/main.cpp` or the workflow (or
`gh workflow run virtual-bench.yml --ref <branch>`) builds, with the pinned library commits listed at the top of the
workflow: the 7 native firmwares (gd32f130, esc1, f103-dev on dev ae7b3ad, f103 on the combo d0f4aa3 + b691018,
sim-*), runs `examples/smoke.txt` on `simfw` (fails unless the three safety cuts happen, in order, and no other), and
builds the page with Emscripten 7.0.3 (bench library: sim-* on d0f4aa3, f103 on the combo, drivers 624b912; default
library: the four `-dev` variants on the official simplefoc/Arduino-FOC dev ae7b3ad and Arduino-FOC-drivers dev
1f67e02), then checks it in headless Chromium (`page_test.js`). The page is the run
artifact `virtual-bench-web` (index.html + simfw_*.js): `gh run download <id> -n virtual-bench-web -D web`, then
republish the "SimpleFOC Virtual Bench" artifact. Change a pinned commit there and here together.

## In the browser (web/)

Scope (user decision, 2026-12-10): the web page is a demo and stays standard, with what SimpleFOC dev already offers.
Experiments (new compensations, observer studies, ADC window, board profiles) run natively with simfw and the Python
scripts of this folder (much faster); they are not added to the page.

`build_web.sh <lib> <drivers> sim-hall|sim-encoder|sim-sensorless|f103 [dev]` (Emscripten, `source <emsdk>/emsdk_env.sh`
first) compiles the same sources to `web/simfw_<build>.js` (wasm embedded, ~160 KB each); `dev` adds
`BENCH_NO_DEADTIME` and writes `web/simfw_<build>-dev.js`.

Library: the page runs only the `-dev` builds, official SimpleFOC dev and SimpleFOC-drivers dev, started in `XR1`
(plain SimpleFOC: the bench no longer sets the voltage limit each loop nor forces foc_current in closed loop; `MLU` is
the open loop voltage, as in SimpleFOC) with `MLU4`, so the tool has SimpleFOC's defects (the "dev + bench changes"
choice was removed on 2026-12-10; the non-dev builds stay for native use). The bench additions (safety
cuts, X / S / D commands, F103 profile) are in the builds; the dead-time fields are hidden with SimpleFOC dev. `web/index.html`: one view
laid out like SimpleFOC Studio's form view (lab supply in place of the digital read out, control loop / torque mode and target with the jog
buttons on the top row, real time graph with signal checkboxes, PID configuration, general controls and settings,
command line, custom commands), every change sent as a Commander command and read back from the firmware each frame
(`sim_params`); wide pale curves are the true values of the simulated motor ("true": the model, what a perfect
instrument would read; the other value is what the firmware computes from its sensors). The signal list, beside the
graph, gives the value of each checked signal (0.1 s mean), with the true value under the firmware velocity and Cq; on
the phone it shows the checked signals only, "＋ Signals" opens the full list. Polar views ("Polar" button at the top of the legend column of the cross-section and of the vectors, legend under it: largest deviation of each ring and stall count; Candas1/simplefoc-work#100): the drawing shrinks and three rings around it show the true speed, iq and id (firmware values; true ones in voltage mode) against the wheel position (cross-section, 3° bins) or the true electrical angle (vectors, 5° bins, drawn at the angle of the vectors); synchronous average while a polar view is on, sums faded ×0.8 at each wheel turn, cleared when the direction changes. Each ring: dashed circle = mean, outward = above, scaled to its largest deviation (legend). Red dots: stalls (true speed below 20 % of the mean, ends above 60 %). Sensor options "Hall (smoothing)" and "Hall (raw)" share `web/simfw_sim-hall.js`: raw sends `ST5` at the start-up (HallSensor linked alone, angle in 60° electrical steps, plain SimpleFOC). Boards and motors (Control card, `&board=gd32|f103|esc1&motor=wheel` in the link): presets of the
simulation parameters on the three builds (`BOARDS` / `MOTORS` in `web/index.html`), each with a description of what
was measured on a bench and what is estimated. The firmware side of the board is set at the start-up through `sim_init`
keys of the simulated board: `fw_vsup`, `pwm`, `dz`, `shunt`, `csgain`, `csn`, and since 2026-12-10 `fw_align`
(ALIGN_VOLTAGE), `fw_cbw` (CURRENT_BANDWIDTH), `fw_csdrv` (offset calibration with the driver on) and `fw_R` (phase
resistance given to the firmware, 0 = the model's R). One motor (user decision 2026-12-10: other wheels may be
measured, one version in the simulation): the hub motor with the hall edges and mechanics measured on the F103 bench.
The F103 preset with fw_R=0.1664 reproduced the former dedicated build `simfw_f103-dev_dev` bit for bit
(docs/test-log.md); a link `#f103` opens that board on the hall build. A board (motor) change resets the changes of its tabs.
The Sensor select in the Control card, below Board and Motor,
above the control loop mode (Hall, Encoder, Sensorless; `#encoder` in the URL), picks the firmware build; the header holds
the sim time / real-time status and Restart, and every hardware value is a parameter. Added to the Studio layout: the motor cross-section / vector / half-bridge views as tabs beside the
real-time monitor (the half-bridge view draws the latest PWM period of the model, recorded on request by
benchsim Plant::scope_req / simfw sim_scope: gates, dead time, node voltages, ADC instant), a Device configuration tab (limits, motion downsample, dead-time compensation and threshold), the
bench commands as default custom commands (kept in the browser when edited; several commands in one
button separated by `;`, `@<ms>` waits that much sim time, `{ctl}` puts back the control as it was when pressed: open
loop voltage, torque mode, loop, target, enable; defaults include "Align sensor" `ME0;SA` and "Re-centre current
offsets" `ME0;@1500;DB0;MC4;MT0;ME1;@20;XO;ME0;{ctl}`: XO at standstill, the control restored), and configuration tabs for the
simulated hardware: Real motor (R, Ld, Lq, KV; "Copy to the firmware" sends MR/MID/MIQ/MK; pole pairs, motor and
firmware together at a new start-up, the cross-section drawn with 2 x pp magnets; saturation, back-EMF 5th / 7th
harmonics), Mechanics (load, J,
frictions, cogging), Power stage (power source preset, source voltage, firmware supply voltage, bus capacitance,
R_ds_on, diode), PWM (frequency, dead zone, switching delay, node capacitance, loop times), Current sense (sense
resistance, amplifier gain, measured phases, settling time, reading with the MOSFETs off, noise, offsets, gain errors), Sensor (hall
offsets and hysteresis, or encoder lines). Model values apply at once (`sim_set`); firmware settings (marked ↻) start
the firmware again; all are kept on Restart and on a sensor change (passed to `sim_init`). Defaults: `sim_get`
before the start-up. Every parameter has a help text (tooltip, or "Show help" for a line under each slider);
the changed parameters are listed under the tabs (• on the tab), "Reset all" restores the defaults, and the address
holds the sensor and the changed values (`#encoder&pp=7&h5=0.05`, "Copy link") so that a configuration can be shared
or bookmarked (a link opened in the same tab reloads the page). The start-up sends MT2, MC1, M2, ME1 (MT2 first:
see docs/test-log.md 2026-12-08, velocity PID limit). Sound (button in the motor view header):
synthesised from the true state of the model, torque ripple (true iq averaged over each loop, high-passed), radial
force (|i|^2) and a PWM whine at the PWM frequency (level from Vbus / (8 L f_pwm) and the modulation); played at the
sim speed. Serve the folder (`python -m http.server`) or publish the four files. Same safety behaviour as the board, except
the run timeout, the overspeed and the overcurrent cuts: the page sends XT0 XS0 XI0 at the start-up (a 30 s cut got in
the way of using the page; XT30, XS15, XI4 restore the board values). In closed loop the board firmware forces the FOC current
torque control (MT2); the simulator builds (BENCH_SIMULATOR) keep voltage (MT0) and DC current (MT1) as in plain
SimpleFOC. In voltage mode the firmware does not measure the currents: the page shows "–" for Cq / Cd (the true
values stay).

Blocking commands (`SA` alignment, `DC` calibration, `XM`: `delay()` inside, seconds of sim time in one call): the
model runs on during the delays with one sample per loop time (simfw.cpp blockingAdvance, page builds only), and the
page replays those samples at the sim speed before the firmware runs again ("replay (firmware busy)" beside the sim
time): the motor is seen to move during the alignment. The firmware values (dbg) stay as they were during the wait.

Page test: `node page_test.js [web folder]` (playwright package + its Chromium; serves the folder itself, ~80 s)
checks in headless Chromium the scenarios that found bugs: the 5 sensors start and reach 5 rad/s, safety cuts off
at the start-up, MT0 / MT1 kept in closed loop, a sensor change keeps the control, a restart keeps the settings,
overcurrent cut at the XI value + banner + Re-arm, supply OFF / ON, F103 pole pairs fixed, phone layout without
overflow, no page error. Run by .github/workflows/virtual-bench.yml after the page build (exit code 1 on a failure).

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

`./dt_shape.py`: dead-time compensation shape and current quality (ia distortion, 6th harmonic of iq) at 2 / 5 rad/s,
0 / 0.3 Nm: none, library linear ramp, physical shape. The physical shape is an experiment on the library
(`patches/dt-physical-shape.patch` on candas-agent/Arduino-FOC d0f4aa38: DT < 0 = knee); binary built with
`OBJTAG=shape ./build.sh <patched library> <drivers> gd32f130` -> `simfw_shape`.

`XD<wc>,<wo>,<b0>` (simulator builds only): linear ADRC velocity control (ESO on the shaft angle, b0 = Kt / J),
`XD0` off, `XD` prints the estimates. `./adrc_compare.py [--profile f103|gd32f130]` compares it with the PI and the
friction feed-forward on a load step, a start from rest and a reversal (results: docs/test-log.md, 2026-12-09).

