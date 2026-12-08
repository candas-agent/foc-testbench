# Native firmware (simfw)

The bench firmware itself — `src/main.cpp`, `lib/testbench` (bench.cpp, commands, safety, dbg, recorder),
SimpleFOC (BLDCMotor, BLDCDriver6PWM, LowsideCurrentSense, HallSensor, Commander) and Arduino-FOC-drivers
(SmoothingSensor, MXLEMMING observer) — compiled for the PC with the flags of the `gd32f130` or `esc1` env, and
run on the board and motor model of `../benchsim` (plant.cpp). Use it to try a firmware change, a command sequence or a
tool before flashing. Not a replacement for the board: validate there (CLAUDE.md).

    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>   # commits of the env (platformio.ini)
    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> esc1   # B-G431B-ESC1 -> ./simfw_esc1
    ./simfw script=examples/smoke.txt                  # calibration, open/closed loop, safety cuts
    printf 'ME1\n@2\n?\n' | ./simfw                    # or commands on stdin / typed
    ./simfw serve=5555                                 # real time server for the Python tools (below)

## Boards

The board header (`include/board_*.h`) is chosen at build time as on the MCU (`gd32f130`: `BOARD_GD32F130_SPLIT`,
`esc1`: none, the default of config.h). What the headers do not say comes from the board profile at the top of
simfw.cpp (all can be changed with `key=value`):

| | GD32F130 split (`simfw`) | B-G431B-ESC1 (`simfw_esc1`) |
|---|---|---|
| bus, PWM, programmed dead time | 25.8 V (firmware 26), 16 kHz, 0.83 us | 12 V, 25 kHz, 0.8 us (dead_zone 2 %) |
| switching delay `tsw` (adds to the dead time) | +0.75 us, fitted (calibration 0.576 V, bench 0.605) | **-0.43 us**, fitted (calibration 0.111 V, bench 0.113) |
| current sense | R_ds_on, 2 phases, noise 0.25 A, +0.2 V with the MOSFETs off | 3 shunts + op-amps, noise 0.04 A, 0 A when off |
| position sensor | halls (SmoothingSensor) | none: open loop, observer in parallel |
| commands (on the board) | RTT | Serial |
| loop `loop_us` / `loop_obs_us` | 219 / 286 us (measured) | 60 / 80 us (**estimate**, not measured) |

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
see `./simfw` source `cfg`), `loop_us`, `loop_obs_us`, `adc_mid`, `adc_off_shift`, `adc_bits`, `stamp`, `echo`.
Bus (plant.h): capacitor `cbus` [F] fed from the supply `vbus` through `rsup` [Ohm]; the supply sources up to
`isrc` [A] (0: no limit) and absorbs at most `isink` [A] (a lab supply: 0, so braking energy charges the capacitor
and the bus rises). Board profile: GD32 1000 uF, ESC1 100 uF (estimates, not measured), `rsup` 0.1, `isink` 0,
`isrc` 0 (page: "Power source" Lab power supply = these; Battery = `rsup` 0.2, `isink` 50; Custom shows the
sliders); `cbus=0`: ideal bus (benchsim default, results as before). Inverter input current: the phases tied to
the + rail (high side on, or the upper diode conducting during the dead time).
`offa/offb/gaina/gainb` are applied after the start-up offset calibration (drift), the calibration itself is the
real `LowsideCurrentSense::calibrateOffsets()` (driver enabled, `CS_CALIBRATE_DRIVER_ENABLED`).

## Python tools against the simulation

    ./simfw serve=5555 &
    BENCH_SIM=127.0.0.1:5555 python tools/bench_cmd.py --port rtt --env gd32f130 X D S
    BENCH_SIM=127.0.0.1:5555 python tools/ol_run.py --port rtt --env gd32f130 --voltage 1.8 --speed 0.5 --comp 0.605 --equal

With `BENCH_SIM` set, `--port rtt` reaches the simulator's serial port whatever the board (`--env esc1` with
`simfw_esc1`).

`tools/board_mem.py`: with `BENCH_SIM` set, `BoardMemory` reads `dbg`, `rec_buf`, ... from the simulator and
`RttPort` sends the commands to it (no probe, no ELF). The server runs in real time (the tools time their runs with
the wall clock; `speed=` changes the ratio). Tools that use pyOCD directly (registers, equiv tests) do not work.
**Without `BENCH_SIM` the tools talk to the real board**: the CLAUDE.md safety rules apply.

## In the browser (web/)

`build_web.sh <lib> <drivers> [gd32f130|esc1]` (Emscripten, `source <emsdk>/emsdk_env.sh` first) compiles the
same sources to `web/simfw_<board>.js` (wasm embedded, ~150 KB each); `web/index.html`: one view laid out like SimpleFOC Studio's form view (digital read out, control loop / torque
mode and target with the jog buttons on the top row, Restart next to the board buttons, real time graph with signal
checkboxes, PID configuration, general controls and settings, command line, custom commands), every change sent as a Commander command and read back from the firmware each frame
(`sim_params`); wide pale curves are the true values of the simulated motor. Added to the Studio layout: the motor
cross-section / vector views as tabs beside the real-time monitor (one full-width panel), a Device configuration tab (limits, motion downsample, dead-time compensation and threshold), the bench
commands as default custom commands (kept in the browser when edited), and configuration tabs for the simulated
hardware next to the PID tab. Sound (button in the motor view header): synthesised from the true state of the model, torque
ripple (true iq averaged over each loop, high-passed), radial force (|i|^2) and a PWM whine at the PWM frequency
(level from Vbus / (8 L f_pwm) and the modulation); played at the sim speed. The page loads the selected board
(buttons in the header, `#esc1` in the URL) and runs it in real time. Hardware tabs: Real motor (R, Ld, Lq, KV;
"Copy to the firmware" sends MR/MID/MIQ/MK), Mechanics (load, J, frictions, cogging), Power stage (power source
preset, source voltage, bus capacitance, R_ds_on, diode), PWM (switching delay, node capacitance, loop times), Current
sense (noise, offsets, gain errors), Halls (offsets, hysteresis). Changes apply at once (`sim_set`) and are kept on Restart (passed to `sim_init`, so the start-up sees them); the
power stage, PWM, current sense and hall changes are dropped when the board changes. Defaults: `sim_get` before the start-up. On the
ESC1 the closed loop modes are greyed out (no position sensor) and no halls are drawn. Serve the folder
(`python -m http.server`) or publish the three files. Same safety behaviour as the board (timeout 30 s, ...).

## Results (2026-12-08, libraries dec72e1 / 624b912)

- `examples/smoke.txt`: calibration DC1.5 0.576 V (bench 0.605), closed loop on the halls 2 and 5 rad/s, overcurrent
  cut in 17 ms (static 3 V), heartbeat cut 2.0 s after the last command, run timeout (XT2) at 2.0 s.
- Open loop 1.8 V 0.5 rad/s, D0 / D0.605 DE1: fundamental 1.905 / 1.881 A, THD 9.4 / 4.3 % (benchsim 1.915 / 1.892 A,
  9.2 / 4.3 %; bench 2.05 / 2.02 A, 10.0 / 2.7 %).
- `ol_run.py` through the server (1.8 V, 0.5 rad/s, D0.605 DE1): ia 1.883 A, sensor - open loop angle 79.8 deg el.
