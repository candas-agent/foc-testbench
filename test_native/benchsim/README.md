# Virtual bench (benchsim)

The real SimpleFOC sources (BLDCMotor, FOCMotor, PID, low pass filters, CurrentSense base class, HallSensor) and
the SmoothingSensor of Arduino-FOC-drivers compiled for the PC and run against a model of the GD32F130 split board and the hoverboard motor. Use it to write and compare
control algorithms in the library itself without the board; validate on the board before any claim
(docs/equiv-tests.md, CLAUDE.md).

    ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>
                                          # GD32 env: candas-agent/Arduino-FOC test/gd32-deadtime (dec72e1),
                                          # candas-agent/Arduino-FOC-drivers fix/mxlemming-checks (624b912)
    ./benchsim compare                    # replays the GD32 bench log of 2026-11-18, exit 1 if out of tolerance
    ./benchsim mode=0 olv=1.8 comp=0.605 de=1 out=trace.csv
    ./benchsim mode=1 mt=2 wref=2 vp=0.6 vi=5     # closed loop velocity on the halls, as on the bench

## What is real and what is modelled

- **Firmware (real code)**: the motor setup of `lib/testbench/src/bench.cpp` for the GD32 env (SUPPLY_VOLTAGE 26,
  driver limit 0.95, ALIGN_VOLTAGE 1.5, current limit 2 A, voltage limit 4 V, SVPWM, `tuneCurrentController(100)`
  after `CURRENT_LPF_TF`, the bench `updateVoltageLimit()` with `DE`), `loopFOC()` + `move()` every `loop_us`
  (not synchronised with the PWM), `calibrateDeadtimeCompensation()` with `_delay()` advancing the model. The
  objects are built in zeroed memory like the firmware globals.
- **Halls (real code)**: `HallSensor(A, B, C, 15)` + `SmoothingSensor(hall, motor)` as in bench.cpp, `init()`,
  `enableInterrupts(hallA, hallB, hallC)`, `zero_electric_angle` 2.09, `Direction::CCW`. The stub `digitalRead()`
  returns the model's hall levels and `attachInterrupt()` stores the handlers; the model calls them at the exact
  edge time (integration step <= 1.3 us), so `_micros()` in `updateState()` reads the edge time like the MCU ISR.
  Hall edges on the true electrical angle: A high on [30, 210) deg, B on [270, 90), C on [150, 330), i.e. sequence
  2-6-4-5-1-3 forward: with the bench alignment the library sees the sector centres at the true angle (the
  SmoothingSensor -pi/6 correction then puts the angle on the edge in motion). `hoff`, `hea/heb/hec` and `hhyst`
  add an offset, placement errors and hysteresis.
- **Board and motor (model, plant.cpp of the Arduino-FOC-sim submodule, `ext/arduino-foc-sim/sim/model`)**: center-aligned PWM 16 kHz, duties applied at the next update event,
  dead time 0.83 us + 0.75 us turn-on/turn-off delay (none at a duty of exactly 0 or 1: no compare edge, one side on all
  period), phase node 5 nF charged by the phase current during the dead
  time then clamped by the body diodes (0.8 V), R_ds_on 5 mOhm, real bus 25.8 V; phase currents sampled at the
  start of each period (low sides on) with 0.20 A gaussian noise, 2 phases measured; dq motor R 0.48 Ohm,
  L 0.369 mH, KV 17, 15 pole pairs, sinusoidal back-EMF; wheel J 0.01, dry friction 0.05 Nm (estimates).
  R, the delay and the node capacitance were fitted to the bench log together: other close combinations fit
  almost as well.
- **Cogging (optional, off by default)**: `cog` [Nm] * sin(`ncog` * mechanical angle + `cogph`), zero mean;
  `ncog` 270 = LCM(27 slots, 30 poles) per turn (slot count to be checked on the motor). With `cog` > 0 the rotor
  starts in the nearest detent. Amplitude not measured on this motor.
- **ADC sampling window (optional, off by default)**: `adc_sp` (driver sampling point, 1 = top of the carrier),
  `adc_tsamp` / `adc_tconv` (window of each conversion and delay between them), `adc_tau` (sample-and-hold), a
  window that ends after the compare edge reads the amplifier rail; `adc_ring` / `adc_ring_t` (switching transient
  after the low side turn-on: a duty-dependent offset). GD32 values from the 2026-11-22 sweep: tsamp 1.25 us, tconv
  0.31 us (`benchfw/sampling_sim.py`). With the defaults the sample is the old one (identical results).
- **Not modelled**: loop
  jitter, MCU time (219 us loopFOC on the GD32: check the cost of an algorithm with `tools/perf_run.py`), hall
  edge jitter and interrupt latency.

## Arguments (key=value)

| key | default | meaning |
|---|---|---|
| mode | 0 | 0 velocity open loop, 1 velocity closed loop, 2 torque closed loop, 3 DC calibration (rotor locked), 4 static vector (uq = olv at angle 0, rotor locked) |
| mt | 0 | torque control: 0 voltage (MT0), 2 foc_current (MT2) |
| wref, target, olv | 0.5, 1, 1.2 | velocity [rad/s], torque target [A or V], open loop / static voltage [V] |
| comp, thr, dm, de | 0, 0.2, 0, 0 | D, DT, DM, DE bench settings |
| cmax | 1.5 | calibration current (DC) |
| loop_us | 250 | loopFOC period (796 for the 2026-11-18 firmware) |
| tsim, ilim, vlim, bw | 3, 2, 4, 100 | duration [s], current limit, voltage limit, current bandwidth [Hz] |
| R, tsw, coss, vf, vbus, noise, seed | model | plant parameters |
| cbus, rsup, isink, isrc | 0, 0.1, 0, 0 | bus capacitor [F] (0: ideal bus at vbus), supply resistance, current the supply absorbs, supply limit (0: none) |
| lsat, isat | 0, 10 | magnetic saturation: at the current isat [A] the flux (inductance x current) is lower by the fraction lsat; the slope of the flux, which sets how fast the current changes, falls more: about (1 - lsat)^3 at isat; far above, 10 % of the inductance is left |
| h5, h7 | 0, 0 | back-EMF harmonics 5 and 7 (fractions of the fundamental, in the phases): 6th harmonic ripple of the d/q back-EMF and torque |
| tset | 0 | current sense settling time constant [s]: the reading starts from 0 when the low side turns on, sampled in the middle of the low-side window |
| tl, tload | 0, 0 | load torque [Nm] (brake) from time [s] |
| sensor | 1 | modes 1-2: 1 halls + SmoothingSensor (bench), 0 ideal encoder |
| zero | 2.09 | zero_electric_angle given to the library (SENSOR_ZERO_ANGLE); the true one is 2.0944 |
| hoff, hea, heb, hec, hda, hdb, hdc, hhyst | 0 | hall common offset, A/B/C rising edge errors, A/B/C falling edge errors (high for 180 + hd), hysteresis [electrical deg] |
| vp, vi, vtf, mds | 0.5, 10, 0.005, 0 | velocity PI and filter (library defaults), motion_downsample |
| th0 | 20 | initial electrical angle [deg] |
| cog, ncog, cogph | 0, 270, 0 | cogging amplitude [Nm], periods per mechanical turn, phase [rad] |
| tc, ts, vs, J, B | 0.05, 0, 0.05, 0.01, 0.002 | dry friction in motion [Nm], static friction (breakaway, 0: = tc) [Nm] and Stribeck velocity [rad/s] (friction tc + (ts - tc) exp(-(w / vs)^2)), inertia [kg m2], viscous friction [Nm s] |
| offa, offb, gaina, gainb | 0 | current sense errors left after the start-up calibration: offset [A], relative gain error of phases A, B |
| tstat | 0.6 tsim | start of the statistics window [s] |
| out, rec, quiet | | CSV trace of the true state (every `rec` samples of Ts/4), quiet=0 prints the library debug |

## Results (2026-12-08, library dec72e1)

`./benchsim compare`: all within tolerance, see docs/test-log.md. The calibration result depends on the noise draw
(0.54 +- 0.09 V over 10 draws): the coarse ramp stops on a single noisy reading.

Closed loop (modes 1-2) also prints, over the last 40 %: true speed sd, time stopped (|w| < 0.05 rad/s), the
library's speed estimate (mean, sd), and for mode 1 the hall edge metrics of the bench tools
(lowspeed_campaign.py / stall_sectors.py: interval cv, stalls = interval > 3x nominal, mean time per hall state /
nominal), the error of `motor.electrical_angle` against the true angle and the number of
hall edges.
