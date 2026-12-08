# Native firmware (simfw)

The bench firmware itself — `src/main.cpp`, `lib/testbench` (bench.cpp, commands, safety, dbg, recorder),
SimpleFOC (BLDCMotor, BLDCDriver6PWM, LowsideCurrentSense, HallSensor, Commander) and Arduino-FOC-drivers
(SmoothingSensor, MXLEMMING observer) — compiled for the PC with the flags of the `gd32f130` env, and run on
the board and motor model of `../benchsim` (plant.cpp). Use it to try a firmware change, a command sequence or a
tool before flashing. Not a replacement for the board: validate there (CLAUDE.md).

    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>   # commits of the env (platformio.ini)
    ./simfw script=examples/smoke.txt                  # calibration, open/closed loop, safety cuts
    printf 'ME1\n@2\n?\n' | ./simfw                    # or commands on stdin / typed
    ./simfw serve=5555                                 # real time server for the Python tools (below)

## What is replaced

Only the lowest layer, everything above runs unchanged:

| firmware | simulation |
|---|---|
| `_configure6PWM` / `_writeDutyCycle6PWM` (SimpleFOC hardware_api) | duties and phase states (OFF = both MOSFETs off) to the model; PWM frequency and `dead_zone` set the model's dead time |
| `_configureADCLowSide` / `_readADCVoltageLowSide` / `_driverSyncLowSide` | sampled phase current (start of period, noise) -> 1.65 V + i * CS_SHUNT * CS_GAIN, 12 bit; +0.2 V on a phase whose MOSFETs are off (the R_ds_on sense reads ~-10 A when the driver is disabled, as on the board) |
| hall pins, `attachInterrupt` | hall levels of the model, handlers called at the edge time |
| `analogRead(VBUS_PIN)` | model bus voltage / VBUS_GAIN, 10 bit |
| RTT (`RTTStream`) | console output with the sim time, input from the script / the server |
| `micros()`, `delay()` | model time: blocking code (`_delay(1000)` at start-up, calibration) advances the model |
| MCU time | each `loop()` advances the model by `loop_us` (219 us, observer off) or `loop_obs_us` (286 us, `DO1`), the GD32F130 measurements of 2026-11-18 |

`stub/SimpleFOC.h` includes only the SimpleFOC headers the firmware uses (the full header needs SPI/Wire).
Not in this build: `BENCH_PROFILE` (DWT cycle counter: `XP`, `XB` absent), the GD32 registers / clock code, RAM
and flash limits (build the env with PlatformIO for those), interrupt latency.

## Script / console

| line | action |
|---|---|
| `<command>` | firmware command through the RTT input (`ME1`, `MC1`, `D0.6`, `DC1.5`, ...), executed by the next `loop()` |
| `@<s>` | run the firmware for this sim time |
| `?` | dbg variables and the true motor state |
| `set <key>=<value>` | change a model parameter while running: `tl` (load torque), `offa`, `J`, `vbus`, `locked`, ... |
| `trace <file> <ms>` / `trace off` | CSV of dbg + true currents, speed and angle |
| `# ...`, `quit` | comment, stop |

Arguments `key=value`: the model parameters of benchsim (`R`, `J`, `tc`, `cog`, `offa`, `offb`, `hhyst`, `seed`, ...,
see `./simfw` source `cfg`), `loop_us`, `loop_obs_us`, `adc_mid`, `adc_off_shift`, `adc_bits`, `stamp`, `echo`.
`offa/offb/gaina/gainb` are applied after the start-up offset calibration (drift), the calibration itself is the
real `LowsideCurrentSense::calibrateOffsets()` (driver enabled, `CS_CALIBRATE_DRIVER_ENABLED`).

## Python tools against the simulation

    ./simfw serve=5555 &
    BENCH_SIM=127.0.0.1:5555 python tools/bench_cmd.py --port rtt --env gd32f130 X D S
    BENCH_SIM=127.0.0.1:5555 python tools/ol_run.py --port rtt --env gd32f130 --voltage 1.8 --speed 0.5 --comp 0.605 --equal

`tools/board_mem.py`: with `BENCH_SIM` set, `BoardMemory` reads `dbg`, `rec_buf`, ... from the simulator and
`RttPort` sends the commands to it (no probe, no ELF). The server runs in real time (the tools time their runs with
the wall clock; `speed=` changes the ratio). Tools that use pyOCD directly (registers, equiv tests) do not work.
**Without `BENCH_SIM` the tools talk to the real board**: the CLAUDE.md safety rules apply.

## In the browser (web/)

`build_web.sh` (Emscripten, `source <emsdk>/emsdk_env.sh` first) compiles the same sources to `web/simfw.js`
(wasm embedded, ~140 KB); `web/index.html` runs it in real time: the motor in its electrical frame (rotor, hall
sectors, current and voltage vectors, firmware angle), live traces (phase currents true / measured, Id/Iq, Ud/Uq,
speed), mode presets, console with the bench commands, model sliders (load, offsets, J, friction, noise). Serve
the folder (`python -m http.server`) or publish both files. Same safety behaviour as the board (timeout 30 s, ...).

## Results (2026-12-08, libraries dec72e1 / 624b912)

- `examples/smoke.txt`: calibration DC1.5 0.576 V (bench 0.605), closed loop on the halls 2 and 5 rad/s, overcurrent
  cut in 17 ms (static 3 V), heartbeat cut 2.0 s after the last command, run timeout (XT2) at 2.0 s.
- Open loop 1.8 V 0.5 rad/s, D0 / D0.605 DE1: fundamental 1.905 / 1.881 A, THD 9.4 / 4.3 % (benchsim 1.915 / 1.892 A,
  9.2 / 4.3 %; bench 2.05 / 2.02 A, 10.0 / 2.7 %).
- `ol_run.py` through the server (1.8 V, 0.5 rad/s, D0.605 DE1): ia 1.883 A, sensor - open loop angle 79.8 deg el.
