# Test log

One entry per test session. Keep the CSV exports in `data/<date>/` (ignored by git by default, add them explicitly if you want to share them).

Earlier months are archived, one file per month: [2026-11](test-log/2026-11.md) (51 entries). A reference "docs/test-log.md YYYY-MM-DD" to an archived month points to that file. New entries always go here; at the start of a new month, move the previous month to docs/test-log/.

## Summary (2026-11-18)

| | B-G431B-ESC1 | GD32F130 split board |
|---|---|---|
| Supply, PWM | 12 V, 25 kHz | 26 V, 16 kHz |
| Programmed dead time | 0.8 µs (dead_zone 2 %) | 0.83 µs (60 cycles, fixed by the GD32 driver) |
| Expected loss Vbus × dead time | 0.24 V | 0.35 V |
| Calibrated compensation | 0.113 V (ratio 0.47) | 0.605 V (ratio 1.75) |
| Effective dead time (comp / Vbus × T_pwm) | ~0.38 µs | **~1.45 µs** |
| R estimated (motor + wires + switches) | 0.49 Ohm | 0.50 Ohm |
| Best result | current mode 2 A: THD 5.3 % -> 2.3 % (mean of 4 pairs) | voltage mode 1.8 V / 2 A: THD 10.0 % -> 2.7 % |

- **Why the GD32 board needs so much compensation**: its effective dead time is ~1.75 x the programmed one
  (slow MOSFETs and gate drivers add switching delays; on the ESC1 the effective dead time is shorter than the
  programmed one), the 26 V bus turns that time into a larger voltage, and the hoverboard motor needs only ~1 V
  for 2 A: the ~0.6 V lost per phase is more than half of the useful voltage. At 0.6 V no current flows, at 0.9 V
  the wheel only turns with the compensation. Consistent with the 0.7 V found by hand on a GD32 board in 2023
  (SimpleFOC forum), and with halving the programmed dead time there (60 -> 30 cycles) only bringing it to 0.5 V.
- **Lowering the programmed dead time** would reduce the loss but risks shoot-through with these slow switches:
  the compensation is the safe way.
- **Calibration**: within a factor ~2 of the best value on the ESC1 (0.11-0.24 V equivalent), close to the
  value found by hand on the GD32 board. The 2x forum rule over-compensates on the ESC1.
- **Compensation source**: on the setpoints (DM0, default) it is exactly 0 at zero torque. On the measured
  currents (DM1, threshold >= compensation / R) the wheel felt freer at zero torque on the GD32 board, without
  vibration: better for low torque use. One user, two runs.
- **GD32 board specifics**: R_ds_on current sensing needs the driver enabled while the offsets are measured,
  noise +-0.8 A; loop ~0.8-1.2 ms (no FPU), observer off, current controller at 100 Hz; hall alignment
  2.09 rad / CCW from the split board sketch.
- **Not done yet**: closed loop velocity tests with and without compensation, repeating the GD32 comparisons.
- **GD32 loop time** (2026-11-18, zero torque, motor enabled): 1567 -> 219 us (observer off), 1995 -> 286 us (on):
  code and virtual tables in the first 32 KB of flash (the only zero wait state area), see the last entry.

## Setup

| Item | Value |
|---|---|
| Board | B-G431B-ESC1 |
| Motor | hoverboard, 15 pole pairs, open loop (no sensor) |
| Supply voltage (measured) | 12 V (lab supply, ideal diode on +) |
| PWM frequency / dead_zone | 25 kHz / 0.02 |
| Firmware commit (Arduino-FOC fork) | 52c1205 (drivers fork 624b912) |

## Results

| Date | Mode (MT0/MT2) | Speed | Comp [V] | Threshold | Calibration [V] | THD [%] | \|i\|<10% [%] | Notes |
|---|---|---|---|---|---|---|---|---|
| 2026-11-18 | calibration DC1.5 | 0 | - | 0.2 | 0.113 (ratio 0.47) | | | R est. 0.49 Ohm, min. threshold 0.23 A |
| 2026-11-18 | MT0 (DB0.3, DE1) | 0.5 | 0 | 0.2 | - | 4.27 | 7.5 | peak 0.40 A, obs ripple 4.6 deg, wheel only oscillated |
| 2026-11-18 | MT0 (DB0.3, DE1) | 0.5 | 0.113 | 0.2 | 0.113 | 8.47 | 6.0 | peak 0.43 A, obs ripple 25.7 deg, wheel only oscillated |
| 2026-11-18 | MT0 (DB0.6, DE0) | 0.5 | 0 | 0.2 | - | | | tools/ol_run.py 8 s, peak 1.0 A, wheel turns |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0 | 0.2 | - | 3.43 | 7.5 | peak 0.70 A, obs ripple 11.7 deg, wheel turns |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0.113 | 0.2 | 0.113 | 8.71 | 3.5 | peak 0.79 A, obs ripple 8.6 deg, steep zero crossing |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0 | 0.3 | - | 4.16 | 6.5 | sweep, obs 11.7 deg |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0.04 | 0.3 | - | 5.71 | 4.5 | sweep, obs 10.8 deg |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0.07 | 0.3 | - | 6.83 | 6.0 | sweep, obs 9.9 deg |
| 2026-11-18 | MT0 (DB0.6, DE1) | 0.5 | 0.113 | 0.3 | 0.113 | 7.81 | 3.0 | sweep, obs 8.6 deg |
| 2026-11-18 | MT2 (2 A) | 2 | 0 | 0.3 | - | 4.55 | 7.5 | INVALID: current PI capped at 0.456 V (bench bug, fixed) |
| 2026-11-18 | MT2 (2 A) | 2 | 0.113 | 0.3 | 0.113 | 11.97 | 8.5 | INVALID: current PI capped (bench bug, fixed) |
| 2026-11-18 | MT2 (2 A, fixed fw) | 2 | 0 | 0.3 | - | 8.07 | 6.0 | peak 1.96 A, obs 5.9 deg, 3 spikes in the averaged wave |
| 2026-11-18 | MT2 (2 A, fixed fw) | 2 | 0.113 | 0.3 | 0.113 | 2.37 | 6.5 | peak 2.02 A, obs 5.2 deg, smooth |
| 2026-11-18 | MT2 (2 A), 4 runs | 2 | 0 | 0.3 | - | 5.55 (sd 1.74) | 6.25 | obs 6.29 deg (sd 0.30) |
| 2026-11-18 | MT2 (2 A), 4 runs | 2 | 0.113 | 0.3 | 0.113 | 2.43 (sd 0.60) | 6.62 | obs 5.39 deg (sd 0.66) |
| 2026-11-18 | MT2 (2 A) sweep | 2 | 0 | 0.3 | - | 4.33 | 7.0 | obs 5.97 deg |
| 2026-11-18 | MT2 (2 A) sweep | 2 | 0.113 | 0.3 | 0.113 | 1.56 | 6.5 | obs 5.16 deg (0.47 x Vbus*dt) |
| 2026-11-18 | MT2 (2 A) sweep | 2 | 0.24 | 0.3 | - | 1.49 | 6.5 | obs 4.90 deg (1 x Vbus*dt, dekutree64 rule) |
| 2026-11-18 | MT2 (2 A) sweep | 2 | 0.48 | 0.3 | - | 2.21 | 6.0 | obs 7.74 deg (2 x Vbus*dt, 2023 forum rule) |
| 2026-11-18 | GD32 calibration DC1.5 | 0 | - | 0.2 | 0.605 (ratio 1.75) | | | GD32F130 slave, 26 V, R est. 0.50 Ohm, min. threshold 1.22 A |
| 2026-11-18 | GD32 MT0 1.2 V | 0.5 | 0 | 0.2 | - | 18.0 | 9.7 | fundamental 0.70 A, wheel turns with jerks |
| 2026-11-18 | GD32 MT0 1.2 V, DE1 | 0.5 | 0.605 | 0.2 | 0.605 | 11.4 | 9.7 | fundamental 0.64 A |
| 2026-11-18 | GD32 MT0 1.8 V | 0.5 | 0 | 0.2 | - | 10.0 | 13.9 | fundamental 2.05 A, 12 s |
| 2026-11-18 | GD32 MT0 1.8 V, DE1 | 0.5 | 0.605 | 0.2 | 0.605 | 2.7 | 8.3 | fundamental 2.02 A, 12 s, fewer jerks |

## 2026-12-01 - STM32 6PWM idle states, active low low sides (Candas1/simplefoc-work#60)
- STM32F103VCT6 gen 1 board (IDCODE 0x414, RDPRT 0, ST-Link 580053001000004E51544E4E), main supply off (vbus 1.8 V),
  envs idle60_ref_f103 (simplefoc dev ae7b3ad) / idle60_br_f103 (candas-agent e2b7ec0), cloud 46732244654,
  tools/idle_states.py. BDTR 0x8835 (OSSR 1, OSSI 0), CR2 0x0000 dev / 0x2A00 branch (OIS1N-3N).
- MOE=1: same levels on both (OFF: LO 1, HI: LO 1, ON at 0 %: LO 0). PA6 / PB12 (break) at rest = 1.
- MOE=0 (BDTR written over SWD), phases ON or OFF: LO = **0 on dev (all low sides on)**, 1 on the branch.
- Without resistor, core halted, all phases OFF: MOE=1, flipping CCxNP: LO stays 1 (not following the timer: released,
  pulled high by the board). MOE=0: LO follows OISxN (1 / 0) whatever CCER: set by the timer even with OSSI=0 and
  CCxE = CCxNE = 0, unlike the plan's reading of RM0008 Tab. 83.
- Test 5, default polarity (envs idle60_{ref,br}_hi_f103, cloud 46738023762): CR2 0x0000, CCER and BDTR identical dev /
  branch at every step. PHASE_OFF + MOE=1 now reads LO 0 (1 with the active low build), and again does not follow
  CCxNP when flipped: **correction** of the line above, LO is not "pulled high by the board". It keeps the level set by
  the polarity before the flip (latched by the timer, or a floating node holding its charge; gate drivers unpowered).
  Driven or floating in PHASE_OFF: still open. MOE=0: follows OISxN in both builds.
- Rerun with tools/ab_run.py (dev then branch, active low): same results for tests 1-3. PHASE_OFF + MOE=1 depends on
  the history: dev read LO 1 at the OFF / duty 0.3 step, then 0 right after at OFF / duty 0 (floating test), the branch
  1 at both. A driven pin would not do that: points to a **released (floating) LO in PHASE_OFF**, holding its last
  level with the gate drivers unpowered. Needs a resistor or a powered gate driver to confirm.

## 2026-12-01 - #60 under power: MOE=0 brake test (Candas1/simplefoc-work#60)
- STM32F103VCT6 gen 1 board, right motor, 26 V / 1 A (board reads 23.5 V, uncalibrated), owner present, wheel turned
  by hand. Envs idle60_brake_{ref,br}_f103 (cloud 46740404384), tools/phase_brake.py [--moe]. Idle 60 / 56 mA.
- dev (ae7b3ad): OFF MOE=1 free; ON 0 % brakes (reference); **OFF + MOE=0 brakes hard** (idle low sides on).
- branch (e2b7ec0): OFF MOE=1 free; ON 0 % brakes; **OFF + MOE=0 free**. Bug confirmed and fixed under power.
- PHASE_OFF with MOE=1 free on both: the low sides stay off with the gate drivers powered.

## 2026-12-02 - GD32F103 at 108 MHz on the STM32 core (Candas1/simplefoc-work#63)
- GD32F103RCT6 gen 1 board 3946, 3.3 V from the ST-Link only, motor disabled. Envs perf_dev_f103 (64 MHz reference)
  and perf_gd32f103_108 (lib/testbench/src/clock_gd32f103.c), cloud 46850139828, SimpleFOC ae7b3ad.
- 108 MHz: RCC_CFGR 0x0828C40A (HSI/2, PLLMUL 1010 + bit 27 = x27, APB1 /2, ADC /8), SysTick LOAD 107999,
  SystemCoreClock 108000000, FLASH_ACR 0x32. DWT vs host clock over 10 s: 108.35 MHz (64 MHz build: 64.19, HSI).
- TIM1: 16 kHz centre-aligned in both (ARR 1999 / 3374), DTG 40 / 67 = 0.625 / 0.620 us: same dead time.
- XB microbench: identical cycle counts at 64 and 108 MHz (no flash wait penalty seen).
- XP (motor disabled): loopFOC 27.3 -> 16.1 us, move 7.0 -> 4.1 us, total 67.8 -> 40.0 us (/1.70).
- Not tested: Serial baud rate (env uses RTT), loop with the motor enabled (owner present), ADC accuracy (#64).
- Seen on both builds: run-time Vbus (PC2) reads 53-56 V with the bus off, phase currents ~45 A at rest: readings are
  meaningless on 3.3 V only, not related to the clock.
- UART (USART2 <-> USART3 crossed cable, envs uartcheck_f103 / uartcheck_gd32f103_108, cloud 46853247496): 9600 to
  921600 baud, 32/32 bytes both ways at 64 and 108 MHz; BRR = PCLK1 / baud (PCLK1 32 / 54 MHz). Transfer time in DWT
  cycles gives the same rate at both clocks (8750 for 9600, 104.8k for 115200): ~1.1 frame of 10 bits per byte on both,
  i.e. a ~1 bit gap between back-to-back frames or 2 stop bits (not checked), not related to the clock.
- pyOCD clears DEMCR.TRCENA at disconnect: a firmware timing with DWT must enable it again before each measurement.

## 2026-12-07 — #66 hardware break STM32 (break66_f103), F103VCT6, 3.3 V only (main supply off, vbus read 1.80 V)
- Arduino-FOC candas-agent issue-66-stm32-break 224136f (on issue-60-idle-states e2b7ec0), cloud 47807188469, `tools/break_check.py`.
- TIM1, BKIN = PB12 active low. enableBreak: BKE=1 BKP=0 AOE=0, MOE=1, BIF=0, PWM unchanged (≈30 %).
- Software break (EGR.BG) and PB12 driven low: MOE=0, BIF=1, isBroken=1, high sides 0 %, low sides 100 % (idle = off).
- rearm with PB12 still low: returns 0, MOE stays 0; after release: returns 1, MOE=1, PWM back.
- 9f7ef63: rearm returned 0 with MOE=1 (MOE read back right after the write) -> 1 µs wait before the read (224136f).

## 2026-12-07 — #66 hardware break in the Split_Hoverboard_SimpleFOC sketch, F103VCT6, 3.3 V only
- Sketch candas-agent/Split_Hoverboard_SimpleFOC issue-66-break 45bd785 (on Candas1 main 78b16cb), Arduino-FOC
  candas-agent e2b7ec0 (issue-60-idle-states); break code in the sketch, no library change. Local build (env
  STM32F103RC) with `DEBUG_STLINK rtt` enabled for the test only (config.h:21, not committed). `tools/sketch_break_test.py`.
- Boot: initFOC "Success: 1", motor enabled; BKE=1 BKP=0 AOE=0 MOE=1 BIF=0, PWM ≈ 45-50 %.
- Software break (EGR.BG) and PB12 forced low over SWD: MOE=0, BIF=1, high sides 0 %, low sides 100 %, RTT
  "Hardware break (overcurrent): motor disabled".
- Command b with PB12 low: "break input still active", MOE stays 0. After release: "break rearmed", MOE=1, PWM back.
- Without DEBUG_STLINK (branch config for gen 1) command b is not built: only a reset rearms.
- pyocd FileProgrammer from Python: "flash erase sector timed out" with this firmware running; `pyocd flash` CLI works.
- End state: software break (motor disabled, MOE=0); firmware on the board = this test build.

## 2026-12-07 — #66 sketch break on TIM8 (left motor pins), F103VCT6, 3.3 V only
- Temporary build (not committed): defines_1-0.h with the left motor pins of EFeru defines.h (high PC6/PC7/PC8,
  low PA7/PB0/PB1, BKIN PA6 = TIM8_BKIN) + DEBUG_STLINK rtt. `tools/sketch_break_test.py <elf> tim8`.
- The driver lands on TIM8 (enableBreak sets BKE on TIM8, the break moves the TIM8 pins). STM32-CS: "cannot sync any
  timer to injected channels" with TIM8 (F103 ADC1/2 injected triggers: TIM1/2/3/4 only) -> setup() stops after
  motor.init(), no FOC (duty 0: high 0 %, low 0 % = on).
- First run: command b missing (added at the end of setup()). Fix 4e8c63c: b registered right after enableBreak.
- With 4e8c63c: software break and PA6 low -> MOE=0, BIF=1, high 0 %, low 100 %, "motor disabled"; b with PA6 low
  refused; b after release -> MOE=1. Same 7 steps as TIM1.
- TIM1 rerun on 4e8c63c (right motor pins): all 7 steps pass as before. End state: TIM1 build, software break (MOE=0).

## 2026-12-08 — Virtual bench (test_native/benchsim), no board
- Real SimpleFOC sources (candas-agent/Arduino-FOC test/gd32-deadtime dec72e1: BLDCMotor, FOCMotor, pid,
  lowpass_filter, CurrentSense) built for the PC with the GD32 setup of bench.cpp, against a board/motor model fitted
  to the 2026-11-18 GD32 log: R 0.48 Ohm, dead time 0.83 us + 0.75 us turn-on/turn-off delay, node 5 nF, diodes
  0.8 V, R_ds_on 5 mOhm, Vbus 25.8 V, current noise 0.25 A. R, delay and node capacitance fitted together (not
  unique). Not modelled: cogging, saturation, ADC quantisation, loop jitter, MCU time, halls.
- `./benchsim compare` (4 s):

  | Test | Quantity | Bench | Sim |
  |---|---|---|---|
  | Calibration DC1.5, 10 noise draws | compensation | 0.605 V | 0.542 +- 0.091 V |
  | Calibration DC1.5, 10 noise draws | R estimate | 0.50 Ohm | 0.61 +- 0.14 Ohm |
  | Static vector 1.2 V (phases B/C) | current | 0.72 A | 0.77 A |
  | MT0 1.2 V 0.5 rad/s | fundamental | 0.70 A | 0.75 A |
  | MT0 1.2 V + D0.605 DE1 | fundamental | 0.64 A | 0.71 A |
  | MT0 1.8 V | fundamental / THD | 2.05 A / 10.0 % | 1.91 A / 9.2 % |
  | MT0 1.8 V + D0.605 DE1 | fundamental / THD | 2.02 A / 2.7 % | 1.89 A / 4.4 % |
  | MT2 1 A 2 rad/s, loop 796 us | abs(u) | 1.51 V | 1.53 V |
  | MT2 1 A + D0.605 (DT 0.2) | abs(u) / THD | 0.83 V / 21.0 % | 0.92 V / 3.9 % |

- Not reproduced: the 21 % THD of MT2 + D0.605 on the bench (zero crossing step): its cause is outside the model
  (wheel jerks / cogging, R_ds_on sensing, ...). To investigate on the board.
- Findings from the code and the model (no board):
  - calibrateDeadtimeCompensation: the coarse ramp stops on a single current reading. With 0.25 A noise it stops
    early on a noise peak (e.g. at 0.75 A instead of 1.5 A), the points then include the knee: spread 0.39-0.64 V and
    R 0.46-0.82 Ohm over 12 draws; without noise 0.583 V / 0.58 Ohm. Averaging the ramp reading would fix it.
  - PHASE_RESISTANCE 0.1664 in config.h vs ~0.5 Ohm measured (both calibrations, static vector). Used by
    tuneCurrentController (Ki), the voltage mode compensation gain and the DM1 limit Udt/R.
  - CURRENT_LPF_TF (2 ms) is overwritten by tuneCurrentController(100 Hz): effective Tf 0.32 ms.

### Virtual bench: hall sensors (real HallSensor + SmoothingSensor), no board

Libraries: candas-agent/Arduino-FOC test/gd32-deadtime dec72e1 (HallSensor), candas-agent/Arduino-FOC-drivers
fix/mxlemming-checks 624b912 (SmoothingSensor). Bench setup of bench.cpp: zero 2.09, CCW, handlers called by the
model at each hall edge. Velocity closed loop, foc_current (MT2), loop 250 us, 3 s, stats on the last 1.2 s, one run
each. Bench reference: the table of 2026-11-19 (GD32F103RC mainboard, same motor model, no compensation, so only a
qualitative comparison; no GD32F130 closed loop data yet).

| P / I / Tf | 2 rad/s sim: true w sd / stopped | bench 2 rad/s: sd / stopped | 5 rad/s sim: sd | bench 5 rad/s: sd |
|---|---|---|---|---|
| 0.5 / 10 / 0.005 | 2.29 / 1 % | 0 to 4.3 | 0.51 | 4.7 to 5.3 |
| 0.3 / 5 / 0.005 | 1.53 / 7 % | 1.35 / 15 % | 0.13 | 0.15 |
| 0.6 / 5 / 0.005 | 1.25 / 0 % | 1.19 / 12 % | 0.07 | 0.16 |
| 1.0 / 5 / 0.005 | 1.72 / 3 % | 1.06 / 11 % | 0.06 | 0.20 |
| 0.6 / 5 / 0.02 | 1.73 / 3 % | 1.37 / 16 % | 0.13 | 0.07 |
| 1.0 / 5 / 0.02 | 2.10 / 1 % | 1.11 / 3 % | 0.63 | 0.16 |

- Same picture as the bench: 5 rad/s fine with the tuned sets, the library defaults oscillate, 2 rad/s stick-slip with
  every set (sd 1.2-2.3 rad/s). Fewer stops than on the bench: no cogging in the model (dry friction only).
- Angle error of `motor.electrical_angle` vs the true angle at 5 rad/s (P 0.6): mean 0.3 deg, sd 0.2 deg; at 2 rad/s
  sd ~20 deg (the SmoothingSensor extrapolates with a speed estimate that varies a lot). -5 rad/s: same (0.3 / 0.1).
  10 deg placement error on A + 4 deg hysteresis: speed estimate sd 0.07 -> 0.45 rad/s, angle error -4.1 / 6.8 deg.
- With the halls iq ripples more than with the ideal encoder (sd 0.27 vs 0.05 A at 5 rad/s, default PI), so the mean
  dead-time voltage seen by the current loop is lower (uq 1.78 vs 2.27 V).
- Torque 0.8 A: 10.0 rad/s, uq at the 4 V limit (bench F103: 12.7 rad/s): back-EMF or friction slightly high in the
  model at speed, not fitted (no GD32F130 data).
- `./benchsim compare` unchanged (open loop and calibration only).

### Virtual bench: cogging torque (optional), no board

Model: `cog * sin(ncog * mech angle + cogph)` added to the motor torque, ncog 270 = LCM(27 slots, 30 poles) per turn
(18 per electrical period; slot count assumed, to count on the motor), rotor starting in a detent. Amplitude not
measured on this motor: off by default. Same libraries as above, P 0.6 I 5 Tf 0.005, MT2, 3 start angles each.

| tc / cog [Nm] | torque 0.3 A (0.146 Nm) | torque 0.8 A: w / iq | 2 rad/s: sd / stopped | 5 rad/s: sd |
|---|---|---|---|---|
| 0.05 / 0 (default) | turns, 9.7 rad/s | 10.0 / 0.14 A | 1.07-1.25 / 0 % | 0.06-0.07 |
| 0.05 / 0.10 | turns | 10.0 / 0.14 A | 1.04-1.19 / 0 % | 0.05-0.07 |
| 0.05 / 0.15 | **does not move** | | | |
| 0.10 / 0.05 | | 9.7 / 0.25 A | 0.99-1.08 / 0 % | 0.05-0.06 |
| 0.15 / 0 | | 9.4 / 0.35 A | 0.45-0.88 / 0 % | 0.05-0.06 |
| bench (F103 board, 2026-11-19) | does not move | 12.7 / 0.45 A | 1.06-1.35 / 11-15 % | 0.07-0.20 |

- At 270 per turn the cogging is filtered by the wheel inertia (86 Hz at 2 rad/s): almost no effect in motion, it
  only adds to the breakaway torque (tc + cog). It does not reproduce the bench stops (0 % in the sim).
- Consistent with the stall map of 2026-11-20 (stalls at one electrical sector, 1x electrical, not per slot).
- The bench data say tc + cog >= ~0.15 Nm (0.3 A does not move the wheel) and ~0.22 Nm at 12.7 rad/s (0.8 A run):
  the default friction (0.05 Nm + 0.002 Nm.s) is too low at speed. Not changed: the open loop fit does not depend on
  it, and the data come from another board. Needs a friction identification on the GD32 board (spin-up at a known
  current then coast-down: J, tc, B).
- `./benchsim compare` unchanged (cog 0). Open loop 1.8 V with cog 0.1: fundamental 1.915 A, THD 10.8 % (9.2 %
  without).

### Virtual bench: current sense offset errors, 1 rad/s stall maps replayed, no board

New plant parameters `offa/offb` (offset error left after the start-up calibration) and `gaina/gainb`, `J`, `B`;
benchsim mode 1 prints the hall edge metrics of lowspeed_campaign.py / stall_sectors.py (cv, stalls = interval > 3x
nominal, mean time per hall state / nominal). Protocol of the 2026-11-20 stall maps: velocity +-1 rad/s, PI 0.2 / 0.3 /
0.01, MT2, compensation on (0.605 V, GD32 plant; the bench used 0.38 V on the F103 board with the hall velocity decay,
not in this library). Mean time per hall state / nominal in the order 1 5 4 6 2 3; sim 44 s per direction.

| case | sim forward | sim backward | bench forward | bench backward |
|---|---|---|---|---|
| no offset, J 0.01 (default) | 1.00 everywhere, cv 6 %, 0 stalls | same | | |
| -0.047 / -0.047 A, J 0.01 | slow 1 (1.75), cv 35 %, 0 stalls | slow 1 (1.76), 0 stalls | | |
| -0.047 / -0.047 A, **J 0.003** | **5 / 4 (2.23 / 1.79)**, cv 83 %, 47 stalls | **2 / 3 (1.91 / 2.07)**, 42 stalls | 5 / 4 (1.21 / **2.27**), 56 stalls (boot offsets, warm) | 2 / 3 (1.37 / **1.75**), 48 stalls |
| -0.047 / -0.047 A, J 0.002, tc 0.15 (88 s) | 4 (2.83), 81 stalls | 2 (2.88), 80 stalls | | |
| -0.008 / -0.007 (XO), J 0.002, tc 0.15 (88 s) | flat (<= 1.18), 7 stalls | flat (<= 1.21), 15 | 2 / 3 (1.66 / 1.42), 21 | 5 (2.61), 71 |
| -0.027 / -0.010 (XO + shift), same | 4 / 6 (1.41 / 1.30), 26 | 2 / 3 (1.49 / 1.30), 19 | 4 / 6 (1.46 / 1.54), 23 | 5 (2.17), 50 |
| no offset, same | flat, cv 63 %, 12 stalls | flat, 13 | | |

- A current sense offset of a few tens of mA gives the bench signature: a slow hall state once per electrical period,
  opposite between the two directions, cv ~80 %, tens of stalls, and offsets of 0.02-0.04 A move it by 1-2 states.
  The ideal encoder (sensor=0) gives the same: it is the current measurement, not the halls.
- **Only with a lighter rotor**: with the default J 0.01 the 2.4 Hz torque ripple is filtered by the inertia (speed
  ripple +-, same slow state in both directions, no stall). J 0.002-0.005 reproduces the bench; the slow state
  location depends on J (5/4 vs 2/3 at 0.003, 5/3 at 0.005) and on the friction.
- Conflict: with J 0.003 the 5 rad/s loop with P 0.6 I 5 oscillates in the sim (sd 1.5 rad/s, bench GD32F103: 0.16);
  tc 0.15 breaks the compare check MT2 + D0.605 (|u| 1.00 vs 0.83 V). Defaults unchanged (J 0.01, tc 0.05):
  J, tc and B need a measurement on the GD32 board (spin-up at known current, coast-down).
- The XO cases match less well: the bench offsets while running are not the ones measured at 0 V (conclusion of
  2026-11-20), the sim uses the 0 V values.

## 2026-12-08 — Native firmware on the board model (test_native/benchfw), no board

The bench firmware itself (src/main.cpp, lib/testbench, gd32f130 flags without BENCH_PROFILE) with SimpleFOC
candas-agent test/gd32-deadtime dec72e1 and Arduino-FOC-drivers fix/mxlemming-checks 624b912, compiled for the PC.
Only the SimpleFOC hardware_api (6PWM, low side ADC), the pins (halls, Vbus), RTT and the clock are simulated; the
model is ../benchsim/plant.cpp. Loop period 219 us (286 us with the observer), from the 2026-11-18 measurements.

- Start-up as on the board: Vbus 25.79 V, real `calibrateOffsets()` with the driver enabled, hall state 2, aligned.
  Driver disabled: measured currents ~-10 A (R_ds_on sense with the MOSFETs off, as noted on the board).
- examples/smoke.txt: DC1.5 -> 0.576 V (bench 0.605 V); closed loop 2 / 5 rad/s on the halls; overcurrent cut after
  17 ms at a 3 V static vector; heartbeat cut 2.0 s after the last command; run timeout XT2 at 2.0 s.
- Open loop 1.8 V 0.5 rad/s, D0 / D0.605 DE1: fundamental 1.905 / 1.881 A, THD 9.4 / 4.3 % (benchsim 1.915 / 1.892 A;
  bench 2.05 / 2.02 A, 10.0 / 2.7 %).
- Python tools through `./simfw serve=5555` + `BENCH_SIM=127.0.0.1:5555` (tools/board_mem.py sim backend):
  bench_cmd.py X D S unchanged output; ol_run.py 1.8 V 0.5 rad/s D0.605 DE1: ia fundamental 1.883 A, sensor - open
  loop angle 79.8 deg el., spread 0.0 (bench 2026-11-18 without compensation: 74.6 deg, spread 17 deg from the
  wheel jerks, not modelled).

## 2026-12-08 — Native firmware: B-G431B-ESC1 profile (test_native/benchfw, simfw_esc1), no board

Same sources built with the esc1 flags (board_esc1.h: 12 V, 25 kHz, dead_zone 0.02, 3 shunts 3 mOhm x -64/7, Serial),
same library checkouts (dec72e1 / 624b912: generic code identical to feat/deadtime-compensation 52c1205 of the esc1
measurements, only the GD32 driver differs, replaced here). Model side (board profile in simfw.cpp): Vbus 12.0 V,
3rd phase current measured, noise 0.04 A, no offset shift with the MOSFETs off, coss 2 nF; no halls (open loop and
observer only, as on the bench).

- Switching delay fitted on the 2026-11-18 calibration (DC1.5, 0.113 V, ratio 0.47: effective dead time shorter than
  programmed): tsw -0.45 us -> 0.105 V, -0.30 us -> 0.155 V, **-0.43 us -> 0.111 V** (R est. 0.50 Ohm, bench 0.49).
- Open loop MT0 0.5 rad/s, peak true phase current (bench: peak measured): DB0.3 D0 0.30 A / D0.113 0.33 A (bench
  0.40 / 0.43 A, wheel only oscillated; sim mean speed 0.38 / 0.34 rad/s: slips too); DB0.6 D0 0.83 A / D0.113 0.85 A
  (bench 0.70-1.0 / 0.79 A, wheel turns, sim 0.50 rad/s).
- Loop time 60 / 80 us (observer) is an estimate for the STM32G431 at 170 MHz: **not measured** (`XP` on the ESC1
  would give it). Native speed ~5x real time; the browser build runs in real time.
- bench_cmd.py D through `simfw_esc1 serve` + BENCH_SIM (`--port rtt --env esc1`): expected Vbus x dead_zone 0.24 V,
  observer on.
- GD32 build unchanged: smoke.txt calibration 0.5756 V as before (3rd ADC noise only drawn on shunt boards).
- Web page: board buttons (GD32F130 split / B-G431B-ESC1, `#esc1`), one wasm build per board; ESC1: open loop presets
  only, no halls drawn. Fixed: the Vectors view never showed (SVG elements have no `.hidden` property).

## 2026-12-08 — Native firmware: every board on Serial (no RTT in the simulation)

Sim builds add `-DBENCH_FORCE_SERIAL` (include/config.h: undefines BENCH_USE_RTT, default BENCH_SERIAL_BAUD
115200; no effect on the MCU envs). The RTTStream stub is gone; one SimSerial in simfw.cpp feeds the script, the
server (W/O) and the page. Same libraries (dec72e1 / 624b912). Results unchanged: gd32f130 smoke.txt calibration
0.5756 V, overcurrent / heartbeat / timeout cuts at the same times; esc1 DC1.5 0.1108 V; bench_cmd.py D through
`simfw serve` + BENCH_SIM (`--port rtt`) OK; web page runs both boards.

## 2026-12-08 — Web virtual bench: model tabs (Motor, Mechanics, Power stage, Halls), no board

simfw: every model parameter readable / settable while running (`sim_get`, `sim_set`, also `set k=v` in scripts):
R, Ld, Lq, KV, R_ds_on, switching delay (dead time recomputed at once), node capacitance, diode drop, Vbus, noise,
J, B, dry friction, load, cogging, sensing offsets / gain errors, hall errors, loop times. Checks: gd32f130
smoke.txt unchanged (0.5756 V, same cut times); esc1 `set tsw=0.3e-6` then DC1.5 -> 0.357 V (0.111 V by default).
Page: real Vbus 20 V kept across Restart, the firmware start-up then warns "Vbus measured 19.98 V differs from
SUPPLY_VOLTAGE 26"; "Copy to the firmware" -> MR0.48 MID0.0003686 MIQ0.0003686 MK17 accepted (Commander prints L
with 3 decimals: 0.000). No console errors on either board, EN / FR.

## 2026-12-08 — Web virtual bench: Studio view, no board

Page view laid out like SimpleFOC Studio's form view (Studio: MIT, JorgeMaker/SimpleFOCStudio; layout taken from its
README screenshots, no code copied). Read back each frame from the firmware (`sim_params`: modes, target, enable,
the 4 PID + LPF, downsample, limits, shaft angle / velocity, Iq, sensor offset, motor parameters, dead-time
settings); writes are Commander commands (MVP..., MC, MT, MLC/MLV/MLU, MCD, MSM, M<target>). New sample channel:
motor.shaft_angle. Checked in Chromium, gd32f130: MVP0.5 then M5 -> velocity oscillates around 5 rad/s (default P
0.3 steadier), jog +1 -> target 6, MC2 + M10 -> angle 10.1 rad; esc1: closed loop modes greyed out (no sensor),
open loop values read back (voltage limit 0.6, Iq PI 0.69 / 313.7 from the 300 Hz tuning). No console errors, EN / FR.

## 2026-12-08 — Web virtual bench: one Studio-like view, no board

The separate bench view is gone (redundant with the Studio layout). One view: Studio rows (read out, modes, device;
real time graph; PID / general settings / jogging / command line) plus the motor cross-section / vectors next to the
graph, dead-time compensation and threshold in the general settings (D, DT, read back), the bench commands as custom
commands (DC1.5, D, DE1, DB<board open loop U>, DO1/DO0, X, XC; user list kept in localStorage), and the hardware
tabs (Real motor, Mechanics, Power stage, Halls) next to the PID tab. Checked in Chromium: custom command DC1.5 ->
0.559 V (motor running in velocity mode during the calibration), comp. field 0.6 -> D0.6 read back 0.6, user custom
command added, ESC1 open loop read back, EN / FR, 400 px wide layout. No console errors.

## 2026-12-08 — Web virtual bench: English only

French texts and the language button removed (one text table). Same checks as the previous entry, both boards, no
console errors (the calibration while running varies with the moment it starts: 0.559 / 0.623 V).

## 2026-12-08 — Web virtual bench: steady graph

The graph shimmered: the vertical scale followed the noisy extremes each frame and the 1-in-N decimation picked
different samples each frame. Now each pixel column covers a fixed slot of sim time (aligned on absolute time) drawn
as min / max of its samples, the scale snaps to tick steps, grows at once and shrinks after 1.5 s only; true values
drawn wide and pale under the firmware values (moving dashes flickered too); read-out and header numbers at 8 Hz.
Headless Chromium (software rendering): 27-29 frames/s with 4 s and 30 s windows, sim still real time, no errors.

## 2026-12-08 — Web virtual bench: motor sound

Sound synthesised from the model (not recorded): loop averages of the true iq and of |i|^2 (new channels, plant
integrals: no PWM ripple folded in; GD32 smoke.txt unchanged, 0.5756 V), high-passed at 25 Hz, plus a tone at the PWM
frequency x sim speed, level from Vbus / (8 L f_pwm) and the modulation depth; Web Audio buffers scheduled each frame.
Spectrum of 2 s captured in Chromium (44.1 kHz): GD32 velocity 2 rad/s, low lines 22-29 Hz; 5 rad/s, 68-75 Hz, i.e.
6 x the electrical frequency (4.8 / 11.9 Hz: hall commutation ripple); 16 kHz PWM line on the GD32 (89-93 % of the
energy before the gain change), none on the ESC1 (25 kHz, above the audio band). Final levels: rms 0.05 (GD32),
0.02 (ESC1 open loop 0.5 rad/s), peak 0.23, volume slider on top.

2026-12-08, benchfw web: the sound button and volume slider moved from the Device group to the motor view header
(right of Cross-section / Vectors). Checked in Chromium: sound starts, view switching unchanged, no page errors.

2026-12-08, benchfw web: real-time monitor, cross-section and vectors merged into one full-width "Motor (simulated)"
panel with three tabs (monitor by default, sound button on the right). Only the visible tab is drawn; the
recording and the sound go on in the background. Checked in Chromium on both boards: tabs switch, no page errors;
page height 1787 px at 1440 px width.

2026-12-08, benchfw web: "General device settings" moved into a "Device" tab of the Configuration group (after PID).
Checked in Chromium: MLV7 sent from the tab and read back 7 (log "Limits| vel: 7.000"), tabs switch, no page errors.
Page height unchanged (1787 px at 1440 px width): the custom commands column sets it now.

2026-12-08, benchfw web: the "Jogging" group renamed "Target" (target field, increment, jog buttons), easier to find.

2026-12-08, benchfw web: target on the top row (field, jog buttons ◀◀ ◀ ■ ▶ ▶▶, step) next to the control loop and
torque modes; the Device group removed: Restart next to the board buttons, fault banner full width under the top row.
Top row as a wrapping flex row. Checked in Chromium: M3 typed in the field read back 3.000, ◀ gives 2, Restart
re-enables; no horizontal overflow at 1440 / 1280 / 1000 / 800 / 400 px; page height 1787 px at 1440 px.

2026-12-08, benchsim / benchfw: bus model. Capacitor `cbus` fed from the supply `vbus` through `rsup`; the supply
sources up to `isrc` (0: no limit) and absorbs at most `isink` (lab supply: 0). Inverter input current = phases tied
to the + rail (high side on, or upper diode during the dead time). The firmware's VBUS ADC reads the capacitor.
Board profile (simfw): GD32 1000 uF, ESC1 100 uF (estimates, not measured), rsup 0.1 Ohm, isink 0, isrc 0.
benchsim default cbus=0 (ideal bus): output identical to the previous binary (mode 0, 1, 3). simfw cbus=0: smoke.txt
identical to the previous build (apart from the new bus field of `?`); with the profile: calibration still 0.5756 V,
closed loop values change slightly (bus ripple).
GD32 velocity 10 rad/s -> 0 (MC1, lab supply): bus 25.8 -> 35.0 V peak, back to 27.6 V after 3 s (hunting near 0
rad/s, present with the ideal bus too). With isink 20 A (battery-like): bus stays at 25.8 V. Page: header figure
"bus [V]", graph signals "Vbus - supply" and "I supply", Power stage sliders (capacitance, supply resistance,
absorb, limit).

2026-12-08, benchfw web: "Power source" choice at the top of the Power stage tab: Lab power supply (rsup 0.1 Ohm,
absorbs 0 A, no limit), Battery (0.2 Ohm pack estimate, absorbs 50 A), Custom (shows the three source sliders).
Checked in Chromium, GD32 10 -> 0 rad/s: lab supply peak bus 35.1 V, battery 25.8 V; Defaults returns to the lab
supply; no page errors.

2026-12-08, benchfw web: Power stage tab split in three: Power stage (source preset, voltage, bus capacitance,
R_ds_on, diode drop), PWM (switching delay, node capacitance, loop times), Current sense (noise, offsets, gain
errors). Checked in Chromium on both boards: 4 / 4 / 5 sliders, a change survives a tab switch, no page errors.

2026-12-08, benchfw: simulated board without board choice. `include/board_sim.h` (`BOARD_SIM`): SUPPLY_VOLTAGE, PWM
frequency, dead zone, sense resistance, amplifier gain, 2/3 measured phases and encoder lines are variables set by the
simulation before setup() (defaults = GD32F130 board); builds sim-hall, sim-encoder, sim-sensorless. Encoder:
SimpleFOC `Encoder` added to bench.cpp under `ENCODER_A_PIN` (only board_sim.h defines it), A/B quadrature model in
plant.cpp (counts from the power-up position, `ppr` lines), aligned by initFOC at start-up.
Checks: gd32f130 and esc1 native builds give byte-identical outputs to before (smoke.txt, ESC1 open loop script).
sim-hall smoke.txt: calibration 0.5756 V as the GD32 build, closed loop values within the float differences of
BENCH_FAST_MATH (not in the sim build). sim-encoder: "PP check: OK", velocity 5 rad/s -> estimated 5.002, true 5.002;
-3 rad/s -> -2.90 / -2.88. sim-sensorless: open loop 1.8 V, 0.5 rad/s. Page: three sensor buttons replace the board
buttons; firmware settings (marked ↻) restart the firmware: dead zone 2 % -> `D` prints expected Vbus*dead_zone
0.5200 V (26 x 0.02); no page errors. With the hall PID defaults the encoder velocity loop oscillates +-0.3 rad/s at
2 rad/s.

2026-12-08, benchfw sim-sensorless: MXLEMMING observer linked as the motor sensor (`OBSERVER_LINKED` in
board_sim.h, bench.cpp: linkSensor(&observer), CW, zero 0, no manual update, DO0 ignored), no open loop start.
Start from standstill, 0.5 A torque (MC0) 3 s then velocity 3 rad/s (MC1) 3 s, true w at the end of each step:
- defaults (firmware R 0.1664 vs model 0.48, R_ds_on noise 0.25 A, dead time uncompensated): -0.01 / 0.16 / -0.13
  rad/s, observer estimate 148 / 3.9 / 2.9 (does not start, the estimate drifts);
- MR0.48: 0.59 / -0.05 / 5.46 (estimate 4.0: runs in velocity, wrong speed);
- MR0.48 + noise 0.02: 5.52 at the end (estimate 5.77);
- MR0.48 + ideal power stage (tsw 0, dz 0.001, coss 0): torque starts (11.9 rad/s), velocity 3.00 (est 3.07);
- MR0.48 + D0.58 (calibrated compensation): 12.07 rad/s in torque, velocity 3.01 (est 2.87).
The dead-time distortion and the resistance error stop the observer at low speed, the sensing noise matters less.
Page: sensorless closed loop modes enabled, start-up MC1 M2 ME1; with Copy to the firmware + D0.58: true 2.09 rad/s.

2026-12-08, benchfw sim-sensorless, start in torque mode (MC0, MLC4) from standstill, true w / observer estimate at
0.5 s and 2 s (board_sim.h: TORQUE_TARGET_MAX removed, the target is limited by the current limit only):
| firmware R / comp | 0.5 A | 1 A | 2 A | 3 A |
|---|---|---|---|---|
| 0.1664 (default) / 0 | 0.4 / 3.1, no | 0.0 / 63, no | 0.0 / 103, no | -0.1 / 143, no |
| 0.48 (MR) / 0 | 0.5 / 2.6, no | -0.4 then 10.3 / 10.0 (late) | 10.3 / 9.8 at 0.5 s | 10.3 / 10.6 at 0.5 s |
| 0.48 / D0.58 | 6.4 then 13.0 | 12.0 at 0.5 s | 12.3 at 0.5 s | 12.4 at 0.5 s |
With the right resistance a high current starts it (the dead-time voltage error acts like an extra resistance
~Vdt / I, smaller at high current); with the firmware R a third of the model's the estimate runs away whatever the
current. Model R 0.48 (fitted to the bench calibration) vs firmware 0.1664 (MXLEMMING README value): to check which
one the real setups have.

2026-12-08, benchsim plant: phases with the MOSFETs off (driver disabled, not the dead time) only let the current
decay through a body diode, then hold it at zero (`blockOff`). Before, with the driver off, the explicit step let the
phase inductance ring with the node capacitance and the current grew (sim-hall, 3 s after ME0: |i| ~1 A, also
with coss 0), heard in the page as a pure tone (705 Hz with the 219 us loop, 250 Hz sensorless: the ringing aliased
by the loop averages). After: 0.000 A 10 ms after ME0; page sound after ME0: rms 0.0000 (was 0.003, 82 % in the
705 Hz line). benchsim outputs identical (mode 0, 1, 3); simfw gd32f130 smoke.txt: calibration 0.5756 V unchanged,
closed loop values move slightly (the start-up has disabled phases), overcurrent cut 16.2818 s (was 16.2834).
Target 0 with the motor enabled still sounds (velocity loop hunting on the halls, 20-60 Hz rumble, as before).

2026-12-08, benchfw sim board: the firmware starts with the model's motor data (simfw before setup(): R, Ld, Lq,
KV from the model, observer flux linkage recomputed as its constructor does). A Real motor change in the page
changes only the model (wrong data for the firmware) until "Copy to the firmware" or the next start-up. Real boards
and the gd32f130 / esc1 native builds unchanged (config.h R 0.1664).
Effect: current PI from R 0.48 (Pq 0.23, Iq 301.6, was 104.6). Velocity 2 then 5 rad/s (true w after 3 s / 2 s):
sim-hall 2.31 / 4.96; sim-encoder 1.97 / 4.99 (no more +-0.3 rad/s oscillation at 2 rad/s); sim-sensorless velocity
does not start (0.00 / 0.09), torque 1 A starts (10.3 rad/s at 2 s), 0.5 A does not. Page: model R set to 0.96,
`MR` still answers 0.480.

2026-12-08, benchfw web: description under the title and footer notes replaced by an (i) button next to the title
opening a dialog "What this tool does, and does not do" (what runs, what is simulated, what is not). No board name
in the page any more (defaults described as a hoverboard hub motor and power stage fitted to one test bench).
Checked in Chromium: no "GD32" / "ESC1" in the visible text, the dialog opens and closes (Escape), page height
1670 px at 1440 px width (was 1787), no page errors.

2026-12-08, benchfw web: one read out. The header figures (true velocity, measured / true Iq, |U|, bus, sim time)
were duplicates of the read out or the graph: true velocity and Iq now sit under the firmware Velocity and Current,
a Bus item (true) was added, |U| dropped (Vq/Vd in the graph), sim time / rate is a small status next to Restart.
Sensor buttons replaced by a Sensor select at the top of the Control card (above control loop and torque mode).
Checked in Chromium: height 1663 px at 1440 px width (was 1670), 2279 at 1000, 2899 at 400, no horizontal
overflow; selecting Encoder reboots (#encoder, "Align sensor" in the log); read out "1.958 | true 1.959 | 0.168 |
true 0.116 | 25.8"; no page errors.

2026-12-08, benchfw sim board: pole pairs as a parameter (`pp`, default 15). Model and firmware together at the
start-up (board_sim.h: POLE_PAIRS = sim_pole_pairs, set before setup(); motor.pole_pairs, observer flux linkage,
hall cpr = 6 pp in bench_setup() under BOARD_SIM only). Real boards unchanged (config.h POLE_PAIRS 15 under
#ifndef; gd32f130 smoke.txt overcurrent cut 16.2818 s as before). Page: "Pole pairs ↻" in Real motor, cross-section
drawn with 2 pp magnets and 3 round(1.8 pp / 3) teeth (27 for 15, same phase colouring), halls 120 deg el. apart.
Velocity 2 then 5 rad/s, true w (native): sim-hall pp 15 / 7 / 4: 2.31 / 1.32 / 0.63 then 4.96 / 4.90 / 5.58
(fewer hall edges: worse at low speed); sim-encoder 1.97 / 1.91 / 2.03 then 4.99 / 4.93 / 4.97 (PP check: OK at
15 and 7, "fail - est. pp 4.57" at 4); sim-sensorless torque 1 A: 10.2 / 10.3 / 10.2 rad/s at 2 s. Page, hall
pp 7, velocity 3: 3.51 firmware / 3.53 true, 14 magnets, 12 teeth, no errors.

2026-12-08, benchsim plant (also benchfw / page): optional model effects, all off by default.
- Magnetic saturation `lsat`, `isat`: Ld, Lq x 1 / (1 + x lsat / (1 - lsat)), x = (|i| / isat)^2 (apparent inductance
  in the voltage equations; the firmware keeps the nominal L).
- Back-EMF harmonics `h5`, `h7` (phase back-EMF sin + h5 sin 5 + h7 sin 7, transformed to d/q; torque from the same
  back-EMF vector, 1.5 pp psi (gd id + gq iq); fundamental alone: gd 0, gq 1 exactly).
- Current sense settling `tset`: reading x (1 - exp(-t_on / tset)), t_on = (1 - D - tdf) Ts / 2 with the duties of the
  ending period (0 when the low side never turns on).
With the defaults, outputs identical byte for byte: benchsim modes 0-3, simfw gd32f130 smoke.txt, simfw_sim-hall
velocity 2 / 5 rad/s. Effects (sim-encoder): velocity 30 rad/s limited to 10 rad/s by the 4 V voltage limit: at that
modulation the low-side window is ~13 us, tset 1 us changes nothing, 3 us changes the readings (dbg ia -0.80 vs
-0.68 A, noise included). h5 5 % + h7 3 %, torque 2 A: 10.10 rad/s (10.05 without). lsat 40 % at 3 A: runs, iq true
0.229 (0.264). Not measured on the bench: no values fitted for these effects yet (defaults 0).
Page: the new parameters (Real motor: Saturation, Saturation current, Back-EMF H5 / H7; Current sense: Settling
time), a help text for every parameter (tooltip, "Show help" toggles a line under each slider, kept in the browser),
a bar under the configuration tabs with the changed parameters, Copy link and Reset all, a • on tabs with changes,
the configuration in the address (#encoder&h5=0.05&pp=7&rsup=0.2&isink=50 loads with the battery preset). Checked in
Chromium: link loads 4 changes, PP check OK at pp 7, Copy link puts the address in the clipboard, Reset all goes
back to #encoder; height 1663 px at 1440 (1942 with help), 3192 at 400 (motor tab), no overflow, no page errors.

2026-12-08, benchfw / benchsim: scenario sweep for bugs (no hardware).
Native: 3 builds x 29 parameter sets (pp 1 / 30, pwm 4 / 50 kHz, dz 0, csn 3, cbus 0, source limit, battery,
fw_vsup 12, vbus 12 / 42, saturation, harmonics, tset 5 us, noise 0, loop 20 / 1000 us, R 0.05 / 1.5, kv 60, ppr 16,
hall errors, cogging 0.2, load 0.4, J 0.001, L x4, current sense errors) x 15 steps (velocity +-2/5/10, torque +-1 A
in the 3 torque modes, angle, open loop velocity / angle, disable, re-enable while spinning). Checks: nan/inf, exit
code, faults, |w| > 60, bus out of 5-45 V, firmware vs true velocity. Browser (Playwright): every control loop x
torque mode x sensor, jog buttons, views, every slider to min and max on every tab (firmware restarts included),
garbage address, restart storm + sensor change during the start-up, bad commands (ZZZ, MC9, M1e9), run timeout
(XT1: banner), custom commands, sensor zero, zero target, copy to the firmware, PID selector, info dialog.
Bugs found and fixed:
1. Plant: bus voltage rising at standstill (lab supply, 0 V command: 25.8 -> 28.0 V in 10 s). Hard turn-on charged
   the node capacitance for free (now drawn from the bus: Cn (V - vn) at the high side turn-on), and with coss 0 a
   current crossing zero in the dead time switched the diode clamp rail to rail at each step (now held at zero).
   After: 25.80 V, supply 4 mA (default), 25.81 V with coss 0. benchsim modes 0-3 identical (ideal bus); simfw with
   a bus capacitor changes slightly (gd32f130 smoke: overcurrent cut 16.2821 s, was 16.2818).
2. Page: a configuration link pasted in the tab already showing the bench (or back / forward) only changed the hash:
   nothing loaded. Now reloads on hashchange (garbage hash -> defaults, own changes do not reload).
3. Page: the start-up sends MT2 before MC1. Found (bench.cpp, real boards too): doMotor forces foc_current by
   writing motor.torque_controller, not updateTorqueControlType(): after the voltage open loop start the velocity
   PID limit stays at the open loop voltage, 0.3, read as 0.3 A (MVL: 0.300) instead of CURRENT_LIMIT 2 A. With
   cogging 0.2 Nm the hall velocity loop never started; with MT2 first: limit 2 A, starts. The tools send MT2 before
   MC1 (campaign, lowspeed_campaign, bug_repro...): bench measurements not affected. Firmware not changed (to decide).
Not bugs (physics / known limits): PP check fail for pp <= 5 at kv 17 (alignment at 1 el. turn/s: back-EMF > align
voltage at low pp), sensorless not starting or drifting with inconsistent data (pwm 50 kHz, wrong vbus, kv 60,
noise 0), hall velocity loop hunting at target 0, unstable with J / 10, open loop overcurrent when switched in while
spinning the other way, "Pause" freezes the graph only (as Studio). Dead-time calibration in the page while the motor
ran: 0.65 / 0.49 / 0.52 V (hall / encoder / sensorless), at rest 0.576; after ME0 at other rotor positions 0.34-0.64
V: the known simulated spread (0.542 +- 0.091 V, 10 noise draws) is much larger than the bench (0.382 / 0.375 V):
the sense noise model is probably too strong or too white (fidelity item).

2026-12-08, bench.cpp fix (user OK): doMotor forces foc_current in closed loop with
motor.updateTorqueControlType(TorqueControlType::foc_current) instead of writing torque_controller, so the velocity
PID limit becomes CURRENT_LIMIT (2 A) after the voltage open loop start (was 0.3, the open loop voltage, read as A).
Native: MC1 then MVL -> 2.000 (gd32f130, sim-hall; esc1 sim: no aligned sensor, closed loop refused as before);
hall cogging 0.2 Nm, velocity 2 rad/s: starts (1.91 rad/s true after 3 s, never moved before). smoke.txt
(gd32f130) closed loop 2 rad/s now uses up to 1.3 A: true 3.93 rad/s at 3 s (overshoot, was 1.77), 5 rad/s 5.00,
overcurrent cut 16.2676 s. Same behaviour as the tools that sent MT2 before MC1. Not tested on the bench yet.

2026-12-08, current sense noise of the GD32 model fitted to the bench: 0.25 -> 0.20 A (simfw GD32 profile and sim
board, benchsim, plant default). Correction of an earlier note: the repeatable calibration (0.382 / 0.375 V) was the
F103 board (shunts); on the GD32 only one calibration exists (0.605 V), its repeatability was never measured.
Fit: residual rms of the measured phase current around its fundamental, open loop 1.8 V 0.5 rad/s, as ol_run.py
(new test_native/benchfw/noise_check.py on a simfw trace). Bench 0.24 A without / 0.20 A with D0.605 DE1.
| noise [A] | 0.10 | 0.15 | 0.20 | 0.25 |
|---|---|---|---|---|
| residual without / with comp [A] | 0.163 / 0.119 | 0.199 / 0.165 | 0.241 / 0.212 | 0.285 / 0.261 |
| DC1.5, 12 draws: mean / sd / range [V] | 0.576 / 0.017 / 0.541-0.603 | 0.581 / 0.032 / 0.515-0.618 | 0.570 / 0.049 / 0.447-0.629 | 0.523 / 0.058 / 0.450-0.635 |
Without noise: 0.587 V. benchsim compare after: calibration 0.572 +- 0.050 V (was 0.542 +- 0.091), R 0.581 +- 0.071
Ohm (was 0.609 +- 0.136), the other rows unchanged within 0.001 except MT2 + D0.605 THD 3.38 % (3.86): all ok.
smoke.txt seed 12345: calibration 0.4952 V (one draw, was 0.5756), overcurrent cut 16.2843 s.
Prediction to check on the bench (GD32, DC1.5 five times): spread sd ~0.05 V, range ~0.45-0.63 V. The spread comes
from the library (coarse ramp stopped on one reading, see the 2026-12-08 virtual bench entry), not from the model.

2026-12-08, library bug hunt on the virtual bench (no hardware), see docs/equiv-tests.md "Found with the virtual
bench". Library candas-agent/Arduino-FOC test/gd32-deadtime dec72e1, drivers 624b912, simulated encoder / hall /
sensorless builds, XR1. Tools: test_native/benchfw/fuzz/limits_fuzz.py (controller limits read back after random
MT/MC/ML*/ME/M sequences: 60 sequences x 25 commands, no inconsistency), run_fuzz.py (random sequences with a 0.5 ms
trace, true-state invariants: 40 seeds x 3 builds; only control dynamics: angle mode on halls overshoots the velocity
limit, up to 3.5 rad/s for 2; sensorless angle_nocascade current peaks 3.4 A for 1 A with a wrong observer angle at
the 3 V limit) and targeted command probes. Found (to confirm on the board, low values, then report upstream):
non-finite Commander values poison the PIDs until ME0/ME1 (M1e39, +-inf, +-nan); MCD-1 freezes move() with the last
torque kept (target 0 -> motor accelerates 5 -> 7 rad/s); MC6 without callback holds the last current setpoint;
negative LPF Tf (MVF / MQF) diverges (MQF-0.01: -7 rad/s at the voltage limit for a +2 target). Design notes: Uq / Ud
limited separately in foc_current (|U| 1.044 V for 1 V), estimated_current (MT3) at standstill gives 0.10 A for 1 A
(dead-time loss larger than R I = 0.48 V, no compensation in XR1).

2026-12-08, runaway search on the virtual bench (no hardware). Same library commits as above (dec72e1 / 624b912),
simfw sim-encoder / sim-hall / sim-sensorless, XR0, MT2 (foc_current, 2 A limit). True speed after the given times.
| case | target | true speed [rad/s] | cut |
|---|---|---|---|
| encoder zero_electric_angle + 0 / +1.0 rad el. (MSE at runtime) | vel 1 | ~1.0 / ~1.0 | - |
| encoder zero + 1.57 rad el. | vel 1 | -0.25 -> -2.76 in 4 s (growing) | - |
| encoder zero + 2.1 rad el. | vel 1 | -15.8 | - |
| encoder zero + 2.1 rad el. | angle 3 rad | -15.8 | - |
| encoder zero + 3.14 rad el. | vel 1 | -10.0 | - |
| hall offset (model hoff) 0 / 30 / 60-110 deg el. | vel 1 | 4.6 overshoot / -1.3 / 0 (stalls) | - |
| hall offset 120 / 150 / 180 deg el. | vel 1 | -15.4 / -11.6 / -10.0 | - |
| hall offset 120 | angle 3 rad | -15.4 | - |
| hall offset 120 | voltage 0.3 V | -4.6 after 2 s | - |
| hall offset 120, 35 s | vel 1 | stopped at 30 s | run timeout (fault 1) |
| encoder MSD-1 flip while running | vel 1 | 1.0 (no effect after init) | - |
| ME0 at 5 rad/s, coast 0.2 s, ME1 | vel 5 | 3.8 -> 5.0, no transient | - |
A sensor-to-rotor error beyond ~90 deg el. turns the feedback positive: the motor runs backwards at the speed where
back-EMF meets the 2 A current limit, whatever the target, and the current stays below the 6 A overcurrent cut, so
only the 30 s run timeout stops it (no overspeed / direction cut in bench.cpp safety()). With the library ones
(MCD-1, MQF-0.01) these are the runaway cases found. Proposal (not done, safety change to agree first): an overspeed
cut, |shaft_velocity| > limit or sign opposite to a velocity target for > N ms -> fault 4.

2026-12-08, runaway cuts added to bench.cpp safety() (not yet on a board). Closed loop only, XS<rad/s> (0 = both
off): overspeed |shaft_velocity| > 15 rad/s (1.5 x VELOCITY_LIMIT, angle mode on halls overshoots 10) for 100 ms ->
fault 4; wrong direction: more than 2 rad/s against or above the velocity target, or away from the angle target (error
> 1 rad), without slowing down by 0.5 rad/s within a 500 ms window -> fault 5. Same library commits (dec72e1 / 624b912).
Virtual bench, XR0 MT2:
- cut: hall offset 120 deg (fault 4), 150 / 180 deg (fault 5), 120 deg angle mode (4); encoder zero +2.1 rad el. vel
  and angle (4), +3.14 (5); MCD-1 then target 0 (5, was 5 -> 10.6 rad/s); MQF-0.01 cut earlier by overcurrent.
- not cut: encoder zero +1.57 rad el. (exactly 90 deg: -1.4 rad/s after 6 s, below the 2 rad/s threshold); hall offset
  0-90 deg.
- no false cut: reversals +-3 / +-7 / +-9 rad/s on the 3 builds, also at MLC0.4; step 9 -> 1; target 0 10 s; angle
  0 -> 20 -> -20 rad; halls 0.5 / 1 / 1.5 / 2 / 3 rad/s 25 s x 3 seeds; run_fuzz.py 40 seeds x 3 builds (random
  modes, limits, MCD, targets up to +-8 rad/s / 20 rad): only overcurrent cuts, as before. smoke.txt unchanged
  (overcurrent cut 16.2843 s). Margin on halls at 0.5-1 rad/s: longest wrong-direction episode 113 ms for 500 ms.
- side finding: velocity mode on the halls at 0.5-1 rad/s hunts (true speed -3.3 to +5.1 rad/s for a 1 rad/s target,
  bench PID MVP0.4 MVI1 MVF0.01 defaults); to compare with the board.
Cloud build run 48157700918 ok (perf_dev_f103, gd32f130, esc1). Page republished.
To check on the board: no cut in the usual campaigns (lowspeed_campaign, perf_run, trace_run, hall_calib), XS0 if one
trips, then a provoked case at low values (wrong zero electric angle with MSE, MLC0.5, target 1 rad/s).

2026-12-09, virtual bench: STM32F103 board model fitted on the low speed campaigns of 2026-11-20 (no hardware).
Builds: simfw f103 / f103-dev profile (test_native/benchfw/simfw.cpp) with SimpleFOC dev ae7b3ad, + hall velocity
decay b691018, + compensation d0f4aa3 (candas-agent feat/deadtime-compensation-dev), both (d0f4aa3 + b691018
cherry-picked, same content as the local 7074ac1); drivers dev 1f67e02. Board profile: loop 431 us (+31 us with the
compensation active), tsw 0.5 us fitted on DC1.5 (0.392 V without noise, Est. R 0.56 / bench 0.38 V, R 0.57), noise
0.18 A, hall edge errors from the hall_calib.py table. Model additions: static friction ts / Stribeck vs (no
measurable effect in the end, left at 0), hall falling edge errors hda / hdb / hdc. Protocol and metrics of
tools/lowspeed_campaign.py (test_native/benchfw/sim_lowspeed.py, PC reads every 2-6 ms), 3 passes = 3 noise seeds,
17 bench rows (test_native/benchfw/lowspeed_compare.py).
- With the old guesses (J 0.01, tc 0.05) the model ran smoothly everywhere (dev 2 rad/s: 0 stalls, cv 10 %).
- The stalls are a limit cycle of the velocity loop on the hall estimate whose onset depends on the inertia: dev
  2 rad/s 26 / 18 / 6 / 0 stalls for J 0.004 / 0.0035 / 0.0045 / 0.005 (tc 0.08); the compensation and the hall
  decay move the system across that edge, as on the bench.
- Grid J x tc (B 0.003 fixed), error score log stalls + iq sd / 0.05 A + speed / 2 %: best J 0.004, tc 0.12 Nm
  (28.5; J 0.0035: 42-64, 0.0045: 63-111). Independent check: iq mean at +-3 rad/s 0.267 / -0.269 A (bench
  0.275 / -0.267). Coast down 12.7 rad/s -> 0 in ~0.35 s (bench "~0.6 s", rough).
- Current sense offsets left after the start-up calibration (bench measured -0.02 to -0.05 A): -0.03 A on both
  phases brings the 1 rad/s rows with the soft PI and the P 0.2 I 1 row in (score 25.7), and reproduces the stall
  map: forward slow state 5 (2.19 x nominal), backward states 2 / 3 (1.50 / 1.54); bench (boot offsets): forward
  4 / 5 (2.27 / 1.21), backward 2 / 3 (1.37 / 1.75). Shifting the offsets by 0.02 A moves the slow sector, as on
  the bench (XO): the 1x electrical torque dip found on the bench is consistent with offsets of a few tens of mA.
Final profile J 0.004, tc 0.12, B 0.003, offsets -0.03 / -0.03 A (model / bench, stalls / cv / iq sd / true speed):

| row | model | bench |
|---|---|---|
| dev +2 / -2 | 30.3 / 91 % / 0.39 / 1.80; 10.0 / 74 % / 0.35 / 1.84 | 24 / 89 % / 0.42 / 1.85; 22.5 / 89 % / 0.42 / 1.84 |
| decay +2 / -2 | 3.0 / 66 % / 0.29 / 1.86; 0 / 33 % / 0.19 / 1.95 | 12 / 80 % / 0.30 / 1.84; 4.2 / 58 % / 0.26 / 1.89 |
| comp 0.38 V +2 / -2 | 0 / 43 % / 0.21 / 1.86; 0 / 15 % / 0.15 / 1.97 | 1.0 / 46 % / 0.26 / 1.87; 2.0 / 47 % / 0.25 |
| both +2 / -2 | 0 / 20 % / 0.15 / 1.98; 0 / 12 % / 0.14 / 1.99 | 0 / 24 % / 0.17 / 1.98 (both directions) |
| both +1 / -1 | 16.7 / 90 % / 0.25 / 0.85; 12.0 / 83 % / 0.24 / 0.87 | 11 / 84 % / 0.27 / 0.85; 7.7 / 76 % / 0.24 / 0.86 |
| both, PI 0.2 / 1, +1 | 21.7 / 103 % / 0.18 / 0.91 | 12 / 86 % / 0.19 / 0.93 |
| both, PI 0.2 / 0.3, +1 / -1 | 5.3 / 62 % / 0.14 / 0.96; 0.3 / 41 % / 0.14 / 0.97 | 3.9 / 55 % / 0.16 / 0.96; 6.0 / 65 % / 0.17 / 0.95 |
| both, PI 0.2 / 0.3, +2 | 0 / 10 % / 0.13 / 1.99 | 0 / 23 % / 0.15 / 1.99 |
| dev 5 rad/s | 0 / 16 % / 0.15 / 4.99 | - / 36-44 % / 0.14 / 4.99 |

Limits: the offsets make the model direction dependent (forward stalls more than backward), the bench much less;
the bench offsets drift between sessions. The 5 rad/s interval cv of the bench (36-44 %) is not reproduced (16 %):
it would need irregular PC reads (exponential intervals give 40 % but also skipped hall states the bench did not
show); the raw edge logs (data/2026-11-20/*_edges.csv, not in the repository) would tell. The F103 static vector of
2026-11-19 (0.5 / 0.7 / 0.9 V -> 0.42 / 0.89 / 1.54 A on phase B) does not fit (model 0.18 / 0.38 / 0.67 A) while
the later calibration does: to measure again. Mechanics on the GD32F130 profile left at the old guesses (same
motor type, not checked on that board).

2026-12-09, virtual bench: 1 rad/s on the STM32F103 model (profile of the entry above), library both = d0f4aa3 +
b691018, compensation 0.38 V (DM0, DT0.2), soft PI 0.2 / 0.3 / 0.01, sim_lowspeed.py, 3 passes, +-1 rad/s 15 s.
| config | +1: stalls / cv / true speed | -1: stalls / cv / true speed |
|---|---|---|
| ST0 (bench setup), offsets -0.03 A | 5.3 / 62 % / 0.96 | 0.3 / 41 % / 0.97 |
| measured table ST1 (SV0 / SV1 / SV2 / SV3) | 4.7 / 3.7 / 3.0 / 8.0 stalls | 1.0 / 2.0 / 3.7 / 8.7 stalls |
| ideal grid ST2 SV2 | 5.0 / 62 % / 0.95 | 0 / 41 % / 0.97 |
| offsets 0 (upper bound) | 0 / 23 % / 0.99 | 0 / 22 % / 0.99 |
| ST1 SV2, no tracking | 4.0 / 65 % / 0.94 | 4.0 / 64 % / 0.93 |
| ST1 SV2, XA20 for 45 s at 2 rad/s then XA0 | **0 / 19 % / 0.99** | **0 / 16 % / 1.00** |
- In the model the velocity estimates change little; the current sense offsets decide 1 rad/s.
- New bench command XA<tau> (lib/testbench/src/bench.cpp, off by default): running offset tracking from the
  correlation of the velocity PI current setpoint with sin / cos of the electrical angle, total shift limited to
  0.1 A. Tried first: the mean phase voltage over electrical periods (physics only, independent of the loop), biased
  by ~0.1 V (~0.05 A) by the hall edge errors (they put a real DC into the phase currents): dropped. Per-loop steps
  were below the float resolution of the ADC volt offsets (1.65 V): applied by 0.1 mA steps.
- Convergence at +-2 rad/s, soft PI, ST1 SV2, tau 20 s, 60 s: offsets (-0.03, -0.03) -> shift (+0.022..0.028,
  +0.025..0.040), (0.04, -0.02) -> (-0.041..-0.053, +0.013..0.025), i.e. within ~0.01 A, for J 0.003-0.006, tc
  0.06-0.18, noise 0.18-0.3 A, another seed, hall table errors of ~2 deg. Biased with ST0 (a -0.021 for +0.03, -0.097
  for -0.04): needs the measured table. Diverges to the 0.1 A limit with PI 0.4 / 1 (the correlation phase depends on
  the velocity loop): soft PI only. Tracked offsets change nothing at +-2 and 5 rad/s (0 stalls, cv 10-16 %).
- Runtime sensor switch ST1 -> ST0 while the SmoothingSensor was not updated gave a wrong angle (true id -0.4 A at
  iq 0.6): test artefact, avoid switching sensors between the tracking and the test.
To try on the board (F103, combo_f103 env, compensation 0.38 V, soft PI, low values): ST1 SV2, M2, XA20, ME1 45 s,
XA, XA0, then lowspeed_campaign.py --targets 1:15,-1:15 without reflashing, and the stall map; compare with XA not run.

## 2026-12-08 - offset drift tool (no board)

Question: do the current sense offsets drift in the first minutes after power-on (MCU, amplifier, ADC warming)?
Data so far: error at 0 V -0.021 / -0.025 A just after a reflash (board already warm, so not only warm-up), -0.047 /
-0.047 A after ~1 h of tests; no time series after a cold start. The firmware calibrates ~1 s after reset, over 2 s
(2000 x 1 ms, driver enabled at 50 %), after the F1 ADC self-calibration.
New `tools/offset_drift.py`: mean measured currents every 20 s for 15 min from the first read after power-on, reads
only (no XO). `--mode off` (default, motor never enabled): driver disabled, R_ds_on reading not 0 A (~-11 A), only its
change counts (amplifier / ADC / reference drift; useless if saturated). `--mode zero` ⚡: 0 V open loop as
offset_trim.py, ~5 s enabled per point (total drift, MOSFETs included). `both`: the two per point. Checked against
simfw_f103_combo (serve): 0 V reading -0.022 / -0.029 A for the -0.03 A model offsets, +-5 mA between points.
To run on the board: cold board (> 30 min off), start the tool, then power on; `--mode both` if the owner is there.

## 2026-12-08 - virtual bench: velocity observer SV5, offset tracking from the observer (XA source 1), no board

STM32F103 model (J 0.004, tc 0.12, offsets -0.03 / -0.03 A), combo library (d0f4aa3 + b691018), compensation 0.38 V
(DM0 DT0.2), ST1 (measured hall table), sim_lowspeed.py, 5 passes, stalls / interval cv / true speed.
New SV5 (lib/testbench/src/hall_table.cpp): between edges the velocity follows J dw/dt = kt (i_sp - d), bounded as
V2 (sector width / time since the edge: a stopped rotor is seen); at each edge the mean of the prediction over the
sector is compared with the measured mean: shift (SG l2 = 1) and disturbance d (l3 = 0.6, reduced in proportion
below 70 ms sectors). SJ<J> (default 0.004), SG<l1>,<l2>,<l3>, SU (commands limited to 20 characters: pitfalls.md).
Tried and dropped: Luenberger on the angle with a sector constraint (velocity bias +/-20 % depending on the gains),
angle integral correction (l1: removes the 5 % bias but more stalls, interacts with the 1x ripple).

| soft PI 0.2 / 0.3 / 0.01 | +1 | -1 | 2 / 5 rad/s |
|---|---|---|---|
| SV2 | 2.8 / 58 % / 0.95 | 2.8 / 59 % / 0.94 | 0 stalls, cv 10 / 15 % |
| SV5 | 0.6 / 32 % / 0.96 | 1.0 / 34 % / 0.96 | same |
| SV5, observer J 0.002 / 0.006 | 1.4 / 2.4 stalls | 0.2 / 0.4 stalls | same |
| model J 0.003: SV2 / SV5 | 4.8 / 1.8 | 7.2 / 2.4 | |
| model J 0.006: SV2 / SV5 | 0.6 / 0 | 1.2 / 0 | |
| model tc 0.06: SV2 / SV5 | 2.6 / 0.2 | 3.2 / 0 | |
| model tc 0.18: SV2 / SV5 | 5.6 / 0.6 | 7.0 / 1.0 | |
| noise 0.3 A: SV2 / SV5 | 5.6 / 2.4 | 6.2 / 2.6 | |
| offsets 0: SV2 / SV5 | 0 / 21 % : 0 / 14 % | 0 / 19 % : 0 / 12 % | |

XA source 1 (`XA20,1`): correlation of the per-sector disturbance of SV5 (d that fits the sector alone, at the
middle angle of the sector) instead of the PI setpoint; sign opposite to source 0 (the soft PI answers the ripple
~180 deg late, which is also why source 0 depends on the PI gains). Learning at 2 rad/s, 3 x 22 s (the 30 s run
timeout cut the 45 s single run of the earlier procedure: use several runs), shift found vs true error:
- -0.03 / -0.03 A: +0.025 / +0.030 (PI soft) and +0.023 / +0.030 (PI 0.4 / 1); also at 5 rad/s (+0.025..0.027 /
  +0.031..0.034, both PI) and at 1 rad/s soft PI (+0.023 / +0.030); diverges at 1 rad/s with PI 0.4 / 1 (stalls).
- +0.04 / -0.02: -0.049 / +0.021 (soft), -0.048 / +0.020 (0.4 / 1); -0.05 / +0.02: +0.046 / -0.023, +0.044 / -0.021.
- J 0.003 / 0.006, observer J 0.002 / 0.006, tc 0.06 / 0.18, noise 0.3, other seed: within 0.005-0.015 A.
- offsets 0: -0.006..-0.007 / 0.000 (residual bias).
With source 0, SV5 instead of SV2 breaks the convergence (J 0.003: 6.8 / 17.4 stalls after learning).

After learning (source 1 with SV5 at 2 rad/s, XA0), then +-1 / +-2 / 5 rad/s:
| | +1 | -1 | 2 / 5 rad/s |
|---|---|---|---|
| SV2 soft PI | 0 / 18 % / 0.99 | 0 / 18 % / 0.99 | 0, cv 10 / 16 % |
| SV5 soft PI | 0 / 12 % / 0.99 | 0 / 16 % / 0.97 | 0, cv 10 / 15 % |
| SV5 soft PI, model J 0.003 / offsets +0.04 -0.02 / noise 0.3 | 0 / 17, 11, 18 % | 1.4, 0, 0 stalls | 0 |
| SV2 soft PI, model J 0.003 | 0 / 23 % | 0 / 25 % | 0 |
| SV2 / SV5, PI 0.4 / 1 | 12.8 / 14.2 stalls | 14.4 / 35.6 stalls | 0 |
- Learned offsets remove the 1 rad/s stalls with either estimate; the 1 rad/s limit with PI 0.4 / 1 is the PI.
- To try on the board (F103, combo_f103, comp 0.38 V, ST1): SV5, soft PI, M2, XA20,1, 3 x ME1 22 s / ME0, XA (shift),
  XA0, then lowspeed_campaign.py at +-1 rad/s with SV2 and SV5; also XA20,1 with PI 0.4 / 1 at 2 rad/s (should give
  the same shift). Shift on the board can also be compared with offset_drift.py --mode zero.

### Kalman filter SV6 (virtual bench, same model and protocol as above)

SV6: Kalman filter on (velocity, disturbance), updated at the edges only (2x2 covariance, cheap without FPU),
measurement = mean velocity over the sector (noise from the edge angle error, SK<deg>), process noise = white
acceleration + random walk of d; between edges the open loop prediction bounded as V2. First version (prediction
of the linear model, ignoring the bound): 3-4 stalls at +-1 rad/s, true speed 0.88. With the bounded output as the
predicted end value and mean: +1 / -1 rad/s stalls 1.2-2.0 / 1.0-1.6, cv 41-44 %, true speed 0.89-0.93, for edge
error 1-5 deg, acceleration noise 5-100, d walk 0.1-1 (almost insensitive); SV5 0.6 / 1.0, cv 32-34 %, 0.96. 2 and
5 rad/s unchanged. XA source 1 with SV6 at 2 rad/s: shift +0.012 / +0.042 (soft PI), +0.024 / +0.032 (PI 0.4 / 1)
for +0.03 / +0.03. Conclusion: no gain over SV5. The 1x offset ripple is a periodic disturbance, not a random walk;
a Kalman filter would need sin / cos states for it, which is what XA source 1 removes at the source. Kept as SV6.

### Web page: F103 profile with XA source 1 (virtual bench)

New sensor option "Hall F103 (table)" in the web page (web/simfw_f103.js, build_web.sh f103, combo library
d0f4aa3 + b691018). Checked in headless Chromium through the command line at real time: ME0 ST1 SV5 D0.38 MVP0.2
MVI0.3 M2 XA20,1, 3 x (ME1 22 s, ME0), XA: shift +0.0260 / +0.0315 A for the -0.03 / -0.03 A model offsets, then
XA0 M1 ME1: 1 rad/s running, no fault, no page error. Published (artifact version 1796771522-3a89).

### Higher speeds (virtual bench, F103 model, soft PI, ST1)

5 / 10 / -10 rad/s, 3 passes: SV2 and SV5 identical (0 stalls, true speed 5.00 / 9.99, cv 15 / 30 %: at 10 rad/s
the 4 ms PC reads are close to the 7 ms sector, the cv is a sampling artefact); same after a 60 s XA20,1 learning
at 2 rad/s (XT0 in the simulation), with SV5 or SV2. Learning at 5 / 10 rad/s: shift +0.022 / +0.036 and
+0.021 / +0.041 A for +0.03 / +0.03. 14 rad/s not reachable with the bench limits (VELOCITY_LIMIT 10, voltage
limit 4 V, overspeed cut 15): 11.7 rad/s.

### Smoothness after the offset learning: true rotor speed (virtual bench, F103 model, soft velocity PI, ST1)

No stall after learning, but the true speed (model) at 1 rad/s still has sd 0.12 rad/s, min 0.60 (SV5). Causes,
offsets 0 unless stated, 8 s at 1 rad/s: current sense noise 0 -> sd 0.06 (min 0.88); hall edge errors 0, friction
low, compensation off: no change. The R_ds_on sense noise (0.18 A) goes through the current PI into the real
current (true iq sd 0.04 A, white) and the inertia integrates it into a slow speed wander that the soft velocity
loop corrects slowly. Current LPF Tf (MQF/MDF 1-10 ms): no gain, worse from 5 ms. Lower current PI bandwidth
(MQP/MQI and MDP/MDI, auto-tuning gives 100 Hz: 0.23 / 105), learned offsets, sd / min of the true speed:
| current PI | +1 rad/s (4 seeds) | R 0.12 / 0.25 | J 0.003 | noise 0.3 | -1 | 2 / 5 / 10 rad/s |
|---|---|---|---|---|---|---|
| 100 Hz | 0.11-0.13 / 0.53-0.66 | 0.12 / 0.13 | 0.14 / 0.40 | 0.19 / 0.43 | 0.10 / 0.64 | sd 0.09 / 0.08 / 0.06 |
| 50 Hz (0.12 / 52) | 0.08-0.10 / 0.66-0.75 | 0.09 / 0.10 | 0.11 / 0.63 | 0.16 / 0.48 | 0.09 / 0.66 | sd 0.07 / 0.07 / - |
| 25 Hz (0.06 / 26) | 0.07-0.16 (one seed oscillates) | 0.20 / 0.16 | | 0.12 | | sd 0.06 / 0.05 / 0.04 |
Without learning, 50 Hz alone: sd 0.25, min 0.45 (100 Hz: 0.31 / 0.11). Velocity step 0 -> 3 rad/s: t90 0.61 s
(100 Hz) vs 0.67 s (25 Hz). 25 Hz is fragile (estimate oscillation with another seed or R); 50 Hz is a consistent
~25 % gain. estimated_current torque mode (XR1 MT3, no current sense in the loop) tried quickly: speed stuck at
~0.65 rad/s (limits in that mode), not investigated further.

## 2026-12-09 - Virtual bench: closed loop voltage limit settable (MLU), cloud workflow

Libraries: d0f4aa38 (sim-*, gd32f130, esc1), combo d0f4aa38 + b6910183 (f103), drivers 624b9125; Emscripten 7.0.3.
- Page: the sound changes from ~10-12 rad/s: the back-EMF (~0.32 V per rad/s) reaches FOC_VOLTAGE_LIMIT 4 V, uq
  stays at 4.00 and the speed at ~10.0 (sim-hall) / ~10.4 rad/s (F103) whatever the target. The page "Voltage limit"
  (MLU) had no effect: bench.cpp sets FOC_VOLTAGE_LIMIT again every loop.
- `BENCH_SIMULATOR` (virtual bench builds only): MLU sets the closed loop limit (clamped to the driver limit 24.7 V).
  MLU8: target 12 -> true 12.00 rad/s, uq 4.68 V (sim-hall), 12.08 rad/s, uq 4.53 V (F103); target 14 -> 13.99 /
  13.91 rad/s. Board firmware unchanged (constant FOC_VOLTAGE_LIMIT). Smoke test unchanged (3 cuts). Page checked
  in headless Chromium (no error, true 12.006 rad/s), artifact republished (1796803944-9f4b).
- .github/workflows/virtual-bench.yml: native builds + smoke test + page on every push (run 48256301510 green).
- Page: "Overspeed cut [rad/s]" field in the Device tab (XS, read back as sim_params()[46], 0 = off). MLU20 + XS0,
  target 25: true 25.03 rad/s (Hall), 25.05 rad/s (F103), no page error; artifact 1796804233-a133.
- Page: a restart keeps the scroll position; firmware settings changed by the user (MLU, MLC, MLV, MCD, XS, XT, XI,
  D, DT, PID) sent again after a restart (checked: MLU8, PWM frequency change -> MLU 8 after the restart); phone
  layout (< 700 px: sticky read-out + target bar + graph, bottom tabs Control / Firmware / Hardware / Console; checked
  in iPhone 13 emulation, no horizontal overflow, no page error; laptop layout unchanged and restored on widening).
- Page: lab supply front panel (voltage / current / CV-CC / ON-OFF, settings vbus and isrc). Checked: current limit
  0.5 A + MLU20 XS0 M30 -> CC, bus 13.8-14.0 V during the acceleration (slower), then CV 25.8 V 0.12 A at 30 rad/s;
  OFF -> board off (0 V, firmware stopped), ON -> new start-up with vbus 36 V and MLU6 kept; no page error (phone and
  laptop).
- Page: overspeed cut off by default (XS0 in the start-up commands, like XT0); the start-up commands are no longer
  recorded as user settings (they overwrote a typed XS15, and the F103 profile's D0.38 / PID would have followed a
  sensor change). Checked: XS 0 at start, MLU20 M20 -> 20.0 rad/s, no cut; XS15 + Restart -> XS 15 kept.
- Page: overcurrent cut off by default (XI0 in the start-up commands, Device tab "Overcurrent cut [A]", read back as
  sim_params()[47]). bench.cpp: under BENCH_SIMULATOR only, XI0 = no cut (the board keeps `imax > overcurrent_a`, so
  0 A would cut at once). Checked: XI 0 at start; MLU6 ME1 M20 then M-20 -> Cq up to 1.9 A, no cut; same with XI1
  -> "MOTOR DISABLED: overcurrent"; XI4 + Restart -> XI 4 kept; smoke test unchanged (overcurrent | heartbeat lost |
  run timeout), no page error.
- Page: a sensor change (or any restart) keeps the control: control loop, torque mode, target and the user's last
  ME (a safety cut is still cleared by a restart); Reset all goes back to the start-up values. Checked: MC1 MT2 M5 on
  Hall -> Encoder -> Sensorless -> F103, each 1 2 target 5, enabled, 4.87-5.00 rad/s; MC0 M0.5 ME0 -> Hall: 0 2,
  target 0.5, disabled; no page error.
- bench.cpp: `ST5` links the HallSensor alone (plain SimpleFOC, 60 deg electrical steps, known alignment), `ST0`
  back to the SmoothingSensor; ST0 / ST5 on every board with hall sensors (ST1..ST4 still table boards only). Page:
  "Hall (smoothing)" and "Hall (raw)" (same simfw_sim-hall.js, ST5 at the start-up). Checked in the page (true
  values, 0.1 s means over 3 s): smoothing M5 5.00+-0.03 rad/s, Cq 0.12+-0.02 A; raw 5.00+-0.03, 0.12+-0.01; M10 both
  10.0; M2 both oscillate (1.8 +- 1.4..1.7 rad/s, default velocity PI). "S" prints hall mode 5. Native builds
  (gd32f130, f103, esc1, sim-*) OK, smoke test unchanged, no page error.
- Page scenario sweep (Playwright, headless Chromium, scripts not kept): 5 sensors x 5 control loops x 3 torque
  modes, supply OFF/ON while running, Restart while disabled, Reset all, reload with a hash, 6 sensor changes in
  1 s, overcurrent / overspeed / run timeout cuts + Re-arm, 18 malformed commands, pause / speeds / views, phone
  panes / picker / supply buttons, 14 extreme model settings, Device / PID fields kept over a restart, jog, custom
  commands, F103 "Learn offsets" (done in 73 s). No page error, no NaN in the page. Fixed:
  - cut banner said "> 4 A" / "30 s" whatever XI / XT: now the set threshold (XI, XS) or the command (XT);
  - "Hall F103" showed the Pole pairs slider (and took pp from the link or another sensor) though that firmware
    has 15 compiled in: motor 1 pole pair, firmware 15, velocity 12 rad/s for target 1. pp is now hidden and not
    applied on a real board profile (kept for the other sensors);
  - bench.cpp prints "Vbus at start-up [V]: 8.1 / 0.026" instead of nan (F103: run time reading only).
  Seen, not bugs (as on the bench or by design): hall velocity loop hunting at target 0 with the default PI
  (MVI10: +-2.8 rad/s, MVI2 or the F103 soft PI: still; same with the hall decay fix), sensorless from rest
  below ~3 rad/s (firmware reads the target speed, rotor still: no open-loop start), closed loop forces MT2,
  a lower supply voltage with the firmware still assuming 26 V (fw_vsup) gives a weaker motor.
- bench.cpp, BENCH_SIMULATOR only: voltage (MT0) and DC current (MT1) torque control kept in closed loop (the board
  still forces MT2); updateTorqueControlType + updateVoltageLimit so the velocity PI limit follows the mode.
  smoke.txt sends MT2 before its closed loop step (cuts unchanged). Page: Cq / Cd shown as "–" in voltage mode
  (not measured, SimpleFOC keeps an old value). Checked on the 5 sensors x MC0/1 x MT0/1/2: the select keeps the
  mode, velocity 4.8-5.2 rad/s at M5 (F103 MT0: 3.4 after 2.5 s, its soft PI tuned in amps), MT0 MC0 M1.5 V ->
  2.8 rad/s; mode kept over a Restart; no page error.
- test_native/benchfw/page_test.js: 30 pass / fail checks of the page in headless Chromium (scenarios of the sweep
  that found bugs), 78 s, 30/30 locally. Mutation check: the old "> 4 A" banner put back -> 29/30, exit 1. Added to
  the web job of virtual-bench.yml (playwright 1.63.0), before the page artifact upload.

2026-12-09, simulation (simfw_sim-hall, libraries d0f4aa3 / 624b912, BENCH_SIMULATOR): braking with a wrong hall
zero. Common hall offset `hoff` (all 3 halls, electrical degrees) = sensor zero error; MLU10, MC1 MT2, 20 rad/s then
M0 (velocity PI saturated in braking), lab supply (isink 0, 1000 uF): the braking energy charges the bus. Trace
0.5 ms, bus from `?` every 5 ms; means over the braking (until true w < 0.5 rad/s). Figure docs/brake_zero_error.png.

| hoff | MLC5: stop [ms] | bus peak [V] | true id mean | true iq mean | fw iq | MLC2: stop [ms] | bus peak | true id | true iq |
|---|---|---|---|---|---|---|---|---|---|
| -60 | 188 | 28.7 | +4.42 | -1.98 | -4.84 | 408 | 45.2 | +1.76 | -0.84 |
| -45 | 134 | 37.1 | +3.81 | -2.84 | -4.76 | 293 | 51.6 | +1.48 | -1.23 |
| -30 | 106 | 42.7 | +2.93 | -3.61 | -4.68 | 238 | 54.6 | +1.11 | -1.54 |
| -15 | 90 | 45.7 | +1.76 | -4.28 | -4.62 | 210 | 56.2 | +0.63 | -1.76 |
| 0 | 85 | 47.0 | +0.63 | -4.53 | -4.59 | 200 | 56.8 | +0.13 | -1.86 |
| +15 | 85 | 46.5 | -0.76 | -4.55 | -4.61 | 203 | 56.5 | -0.34 | -1.82 |
| +30 | 90 | 43.8 | -1.90 | -4.25 | -4.64 | 218 | 55.2 | -0.87 | -1.68 |
| +45 | 107 | 39.0 | -3.10 | -3.56 | -4.73 | 258 | 52.5 | -1.30 | -1.40 |
| +60 | 141 | 29.8 | -3.99 | -2.69 | -4.80 | 342 | 47.1 | -1.65 | -1.02 |

- In braking a positive offset gives negative true id (field weakening), a negative one positive id (flux boost);
  the firmware still reads its full iq (-4.6..-4.8 A): the current vector is turned by the error, true iq ~ I cos(err),
  id ~ -I sin(err). Same |i| (5.1-5.3 A peak).
- Braking torque down with |err| (stop 85 -> 107 / 141 ms at +45 / +60), less energy back to the bus (peak 47.0 ->
  39.0 / 29.8 V): the id current only heats the windings. Field weakening brakes a little better than the same
  flux boost (stop 107 vs 134 ms at 45 deg). With the zero right the velocity PI (MVI10) overshoots to -8 rad/s.
- Same with the error in the firmware instead of the halls: MSE<zero_electric_angle> = 2.090 (start-up value) +
  err, halls exact, MLC5: err -60 / -45 / 0 / +45 / +60 deg -> stop 196 / 133 / 85 / 107 / 141 ms, bus peak 28.0 /
  37.0 / 47.0 / 39.2 / 29.8 V, true id +4.47 / +3.77 / +0.63 / -3.05 / -3.98 A: same as hoff with the same sign
  (within 0.1 A, 8 ms): a zero angle too large by err = halls shifted by +err. Field weakening in braking for
  zero_electric_angle too large.
- Calibrations in the simulator (simfw_sim-hall). `SA` (SimpleFOC alignment) with the halls shifted by hoff: zero
  2.0944 for hoff -15..+30, 3.1416 for -30..-60, 1.0472 for +45..+60: only multiples of 60 deg el. (pi/3), the
  correct zero being 2.090 - hoff, so up to 30 deg left. Braking 20 -> 0 rad/s after SA (MLC5): hoff +30 / -30 ->
  residual 30 deg, true id -2.03 A, iq -4.20 A, stop 91 ms (85 ms exact); hoff +45 -> -15 deg, id +1.84 A.
  `XO` (DB0 MC4 MT0 ME1, noise 0): offa 0.05 -> measured ia at 0 A 0.044 -> 0.000 A ("offset error removed a 0.0440").
- Page: a blocking command (SA, DC, XM) ran ~3 s of sim time inside one sim_run with no sample (the page saw only
  the end: motor still). simfw.cpp: delay() / delayMicroseconds() inside sim_run advance the model by loop_us steps
  and record a sample each (blockingAdvance); page: when a sim_run returns more than 2 x the asked time, its samples
  are replayed at the sim speed, the firmware waiting. Checked: SA on Hall -> 3 s of replay, true velocity +1.1 ..
  -0.5 rad/s in the cross-section, then "Alignment done"; page_test.js 32/32 (SA replay check added); native
  builds unchanged (smoke test: 3 cuts).
- bench.cpp `SA`: shaft_velocity set to 0 before the alignment. It is not updated while the motor is disabled (the
  open loop target, or the last hall estimate), and the SmoothingSensor adds its 30 deg el. phase correction whenever
  it is not 0: SA after an open loop run (MC3 M3, ME0, 10 s) or 1 s after a closed loop stop gave 2.6180 instead of
  2.0944 (simfw_sim-hall, halls exact). Now 2.0944 for MC3 M3 / MC1 M5, 0.3, 1, 6 s after ME0. Board firmware too
  (no limit or safety change). Same trap for plain SimpleFOC with a SmoothingSensor (initFOC after an open loop run).
- Page custom commands: sequences (`;`, `@<ms>` sim time wait, `{ctl}` = DB / MT / MC / M / ME as when pressed; DB
  read back as sim_params()[48]), defaults "Align sensor (halls, motor moves)" ME0;SA and "Re-centre current offsets"
  ME0;@1500;DB0;MC4;MT0;ME1;@20;XO;ME0;{ctl}. Without the waits XO was refused (DB0 applied in the next loop) or,
  with the rotor still coasting, removed real back-EMF current (b 0.0357 A for no offset). Checked (offa 0.05,
  noise 0, from M5): removed a 0.0440 b 0.0037 A, back to MC1 MT2 M5 enabled at 5.00 rad/s, DB0.3 restored.
- Phone: the long sequence in its button widened the page (layout 429 px for a 390 px screen: the browser zoomed out
  and the bottom tab bar left the screen); the command text now wraps. page_test.js measured the overflow against
  innerWidth, which grows with the page: now against screen.width (the bug put back -> 29/34), a tab that cannot be
  tapped is a failure, not a crash; + checks SA zero after a run and the re-centre sequence: 34/34.
- Reverted the SA velocity reset (the tool keeps SimpleFOC's defects): SA after an open loop run again gives 2.6180
  (30 deg off) in simfw_sim-hall, the SimpleFOC behaviour; page_test.js checks SA at standstill (3 s after ME0,
  2.0944), 34/34.
- Page library choice (2026-12-09). Default: official simplefoc/Arduino-FOC dev ae7b3add + Arduino-FOC-drivers dev
  1f67e02e (still the dev heads), `-dev` builds (BENCH_NO_DEADTIME), started with XR1 MLU4 (dead-time init commands
  D* skipped); "dev + bench changes" = the earlier builds (d0f4aa3 / combo, drivers 624b912) in XR0. M5 true velocity:
  hall 5.03 (dev) / 5.04 (bench), f103 5.06, encoder 5.01, sensorless 4.92 (dev). Re-centre sequence: under XR1 the
  open loop voltage is voltage_limit, DB0 alone left it at 4 V and XO refused; the sequence now sends DB0;MLU0 with
  SimpleFOC dev and {ctl} restores MLU (sim_params()[31]). page_test.js + library checks (default dev / XR1 / no
  dead-time fields, bench selected -> fields shown, link, M5, re-centre): 38/38.
- Torque mode at the friction threshold, is the motion jerky because of the dead time? (2026-12-09, native
  simfw_sim-hall / simfw_sim-encoder, XR1 MLU4 D0 MT2 MC0, M0.2 2 s then M0.105, last 10 s of 30 s; model Kt 0.487
  Nm/A, dry friction 0.05 Nm, 0.105 A = 0.051 Nm). True velocity, mean and 20 ms min..max:
  hall: dead time, noise 0: 0.52 (0.47..0.58); no dead time (dz=0 tsw=0), noise 0: 0.76 (0.72..0.80); with the
  current noise 0.2 A: 0.72 (0.42..0.97) / 0.70 (0.45..0.94), 1 s means wandering 0.53..0.89 in both.
  encoder: noise 0: 0.35 (0.28..0.44) / 0.77 (0.72..0.83); noise 0.2: 0.51 (0.15..0.88) / 0.47 (0.00..0.89).
  The slow up/down (seconds) comes from the current noise, with or without dead time; without noise the motion is
  smooth with dead time too (fast ripple slightly larger). The dead time lowers the true torque by ~1 % at this
  current (speed 0.52 vs 0.76 at the threshold): the PI regulates the current sampled mid-period, the ripple shape
  changes with the dead time (at rest: measured iq 0.138 A, true 0.117 A). From rest, noise 0, M0.13 did not start
  (true iq 0.117 A with the hall sector at 20 deg el. from the rotor).

## 2026-12-09 — Characterisation routines checked against the model (test_native/benchfw/charac_check.py, no board)

Native firmware on the board model (simfw = gd32f130 on dt d0f4aa3, simfw_f103_combo = f103 on combo, drivers
624b912, rebuilt: the old f103 binary cut on overcurrent with XI0), one fresh start per measurement, results against
the model's true values. Full tables: docs/charac-check-2026-12-09.md. GD32F130 / F103:
- `XO` (offsets a +0.05 b -0.03 left after start-up): removed +0.055 / -0.033 and +0.052 / -0.026 A. Without noise
  +0.044 / -0.037: the ADC step is 0.04 A (12 bit, 8 mOhm x 2.5), the current noise dithers it. Good.
- `DC1.5`: compensation 0.565 / 0.295 V for a dead-time voltage Vbus (td + tsw) fpwm of 0.659 / 0.555 V (-14 / -47 %),
  Est. R 0.59 / 0.69 for 0.485 Ohm (+22 / +42 %). Noise 0: 0.587 / 0.372 V; noise 0 and coss 0 (instant
  commutation): 0.702 / 0.498 V, R 0.490 / 0.480. The bias is the current dependent commutation (the loss grows with
  the current: the two-point line fit at low currents gives a steeper R and a smaller intercept), plus noise.
  Offsets left (+0.05 / -0.03): 0.502 / 0.350 V, R 0.67 / 0.62. Note: the F103 tsw was fitted to make DC1.5 give the
  bench value (noise 0): if the routine under-estimates on the board too, the real dead time is larger.
- `XM` (characteriseMotor): not usable. (1) the library applies the dead-time compensation only in motor_ready and
  characteriseMotor runs in motor_calibrating: the bench option `XM<V>,<comp>` has no effect (identical numbers),
  so the 2026-11-22 board differences with / without were spread, not the compensation. (2) without dead time
  (tsw = -td, coss 0) R 0.66 / 0.65 = 2R/1.5 (+33 %: the 2x of "Est. R" and correction factor 1.5, simplefoc#572).
  (3) with the dead time R 1.6-4.9 (gd32), 1.05-2.0 (F103), L 0.05-1.2 mH for 0.369, Ld inf at noise 0.
- `SA` with the halls (shifted 20 deg el.): the zero only moves in 60 deg steps: 20 deg error left (gd32), 17 deg
  (F103 with the hall table). Angle error measured as atan2(true id, true iq) in closed loop (id* = 0).
- KV (closed loop 3 / 6 / 9 rad/s, uq - R iq over the electrical speed): one point 15.5 / 16.2, slope 16.2 / 16.8
  for 17. No compensation: one point 13.8 / 14.5, slope 12.3 / 16.7. Zero 20 deg off: 16.5-17.7 / 17.1-18.5.
- Friction (torque mode, steady speeds ~2-8 rad/s, Kt from the true KV): tc 0.050 / 0.124 Nm, B 0.0020 / 0.0024 for
  0.05 / 0.12, 0.002 / 0.003. F103 with offsets left: tc 0.137, B -0.013; zero 20 deg off: B 0.0024 / 0.0111.
- Inertia (velocity 8 rad/s then MC0 M0, coast-down fit): the current PI lags the falling back-EMF, the true iq is
  ~0.017 A during the coast (16 % of the friction on the GD32 model): measured iq now in the fit. J 0.0117 / 0.0054 for
  0.010 / 0.004 with the firmware velocity, 0.0105 / 0.0043 with the true one: the velocity estimate lags in the
  deceleration (+17 / +35 %). Zero 20 deg off: +20-75 %.
Order confirmed: Vbus, offsets, dead time (DC), R from the DC fit (not XM), sensor zero (finer than SA with halls),
KV from a slope over speeds, friction, inertia; offsets again when warm.
- New routines checked on the model (test_native/benchfw/charac_new.py, same builds; tables in
  docs/charac-check-2026-12-09.md), GD32F130 / F103:
  - Dead time + R: static voltage vector (MC4 MT0, 6 angles x 2 directions x 6 amplitudes up to ~1.3-1.6 A phase),
    fit of u_ab = R i_ab + Clarke(g(ia), g(ib), g(ic)) with the per phase loss of a finite commutation (node swing
    in Coss Vbus / i: Ud (1 - i0 / 2|i|) above i0, linear below). R 0.490 / 0.502 for 0.485, Ud 0.700 / 0.475 for
    the plateau 0.702 / 0.498 (library DC1.5: R 0.590 / 0.690, 0.565 / 0.295 V); offsets left: R 0.467 / 0.473.
    Right for Coss 2.5-10 nF and tsw 0.3-1.2 us (R 0.479-0.492, Ud within 2 %); a tanh loss gives R +10-23 % though
    its residual is smaller: kept the physical shape. Knee i0 0.08-0.11 A (a compensation threshold DT).
  - Flux + sensor zero: closed loop at +-3, 6, 9 rad/s, slopes of ud and uq over the electrical speed:
    psi = |slope|, angle error = atan2(-slope_d, slope_q). Halls shifted 20 deg el.: error measured 20.8 / 21.7 deg
    (true 20.1 / 22.4), zero - error -> true error -0.8 / +0.5 deg (SA left 20 / 17). KV 16.6-17.9 for 17. Same sign
    for sensor direction -1 (GD32F130) and +1 (F103 table, zero 0 after ST1).
  - Inertia: torque mode at ~4 rad/s, steps +1 x / -0.6 x the friction current (0.6 s), fit w - w0 =
    (1/J) int (Kt iq - tc - B w) dt - b t over the steps: J 0.0108 / 0.0049 for 0.010 / 0.004 (coast-down 0.0109 /
    0.0056). The derivative form was biased by the velocity noise; without the bias term b a few mA of current
    sense bias (dead-time sampling, measured 0.121 for 0.116 A true) made J wrong on small speed changes.

## 2026-12-09 — ADRC velocity control on the model (XD, BENCH_SIMULATOR only, no board)

bench.cpp: `XD<wc>,<wo>,<b0>` (virtual bench builds only, board firmware unchanged): linear ADRC, third order ESO on
the shaft angle (angle, velocity, total disturbance f, dw/dt = b0 iq + f), iq = (wc (target - w_est) - f_est) / b0
within the current limit, replaces the velocity PI output in velocity mode with foc_current (PI reset each loop).
With XF set the bench friction feed-forward is added by loopFOC outside the ESO input, so the ESO only estimates
what the feed-forward leaves. Builds: simfw_f103_combo (combo), simfw (gd32f130, dt d0f4aa3), drivers 624b912.
At 2 rad/s (F103, XD5..10,40,121.5) f_est -28..-34 rad/s^2 for -(tc + B w) / J = -31.5.

Steady speed, sim_lowspeed.py F103 (ST1 SV5 D0.38 DT0.2, PI 0.2 / 0.3 / 0.01 as on the bench, 3 passes), +-1 rad/s:
PI 0.0-0.7 stalls, cv 33-37 %, true speed 0.95-0.97; ADRC 5,40 / 10,40: 0-0.3 stalls, cv 33-40 %, true 1.00-1.01;
wo 80: iq sd x2 (0.27-0.31 A); wo 20: 1.0-3.3 stalls; J +-30 % in b0: 0-2 stalls. +-2, 5 rad/s: all alike.

Transients (test_native/benchfw/adrc_compare.py, true velocity, mean of 3 noise seeds, b0 = Kt / J):
| control | load step at 2 rad/s: dip [rad/s] / back within 10 % [s] | start 0 -> 1 rad/s: time to 0.9 [s] / overshoot | reversal +2 -> -2: time to -1.8 [s] |
|---|---|---|---|
| PI (soft, as on the bench) | 0.74 / 0.98 | 1.30 / +0.42 | 1.51 |
| PI + friction ff XF0.25 | 0.63 / 1.37 | 0.06 / +0.44 | 0.16 |
| ADRC 5,40 | 0.83 / 0.56 | 1.13 / +0.91 | 1.01 |
| ADRC 10,40 | 0.62 / 0.28 | 0.64 / +0.75 | 0.59 |
| ADRC 10,40 + friction ff XF0.25 | 0.59 / 0.31 | 0.37 / +0.55 | 0.38 |
| ADRC 10,40, J +30 % | 0.41 / 0.22 | 0.49 / +0.57 | 0.50 |
| ADRC 10,40, J -30 % | 0.87 / 1.06 | 0.78 / +0.76 | 0.65 |

| control | load step at 2 rad/s: dip [rad/s] / back within 10 % [s] | start 0 -> 1 rad/s: time to 0.9 [s] / overshoot | reversal +2 -> -2: time to -1.8 [s] |
|---|---|---|---|
| PI (soft, as on the bench) | 0.21 / 0.12 | 0.25 / +0.09 | 0.20 |
| PI + friction ff XF0.1 | 0.25 / 0.39 | 0.12 / +0.35 | 0.15 |
| ADRC 5,40 | 0.12 / 0.00 | 0.56 / +0.07 | 0.72 |
| ADRC 10,40 | 0.07 / 0.00 | 0.35 / +0.16 | 0.26 |
| ADRC 10,40 + friction ff XF0.1 | 0.07 / 0.00 | 0.30 / +0.14 | 0.24 |
| ADRC 10,40, J +30 % | 0.06 / 0.00 | 0.18 / +0.59 | 0.22 |
| ADRC 10,40, J -30 % | 0.11 / 0.00 | 0.44 / +0.10 | 0.31 |

- ADRC rejects an unknown load much better: F103 back within 10 % in 0.28 s (PI 0.98, PI + friction ff 1.37),
  GD32F130 dip 0.07 rad/s (PI 0.21, PI + ff 0.25).
- The known friction is best handled by the feed-forward: start 0.06 s and reversal 0.16 s on the F103 (PI 1.30 /
  1.51, ADRC 0.64 / 0.59): the ESO has to learn the friction again at each sign change. ADRC + ff: 0.37 / 0.38 s with
  the load rejection kept (0.31 s). On the GD32F130 model (more inertia, less friction) the PI is already fast at
  start and reversal (0.25 / 0.20 s), ADRC 0.35 / 0.26.
- b0 too high (J -30 %) is the bad side (F103 load recovery 1.06 s); b0 30 % low was even a bit better: take J a
  little high. Overshoot of the 0 -> 1 rad/s start 0.4-0.75 rad/s for every control on the F103 model.
- Not on the board: porting XD to the board firmware needs the user's go-ahead.

## 2026-12-10 — tools/charac_run.py: characterisation routines over RTT, checked on the simulator (serve mode, no board)
Board tool for the routines of charac_new.py, driven through bench commands and dbg reads (no firmware change). Run
`all` against `simfw serve=5555` (gd32f130 model) and `simfw_f103_combo serve=5556` (`--setup ST1,SV5`), imax 1.5 A.

| | GD32 measured | true | F103 measured | true |
|---|---|---|---|---|
| R [Ohm] | 0.472 | 0.485 | 0.514 | 0.485 |
| Ud (D) [V] / knee (DT) [A] | 0.722 / 0.090 | | 0.458 / 0.102 | |
| KV / Kt [Nm/A] | 18.08 / 0.457 | 17 / 0.486 | 16.61 / 0.498 | 17 / 0.486 |
| zero error [deg el.] | -0.4 | 0 | +0.3 | 0 |
| tc [A] / B [Nm s/rad] | 0.101 / 0.00202 | 0.103 / 0.002 | 0.246 / 0.00304 | 0.247 / 0.003 |
| J [kg m^2] | 0.01104 | 0.010 | 0.00450 | 0.004 |

- Inertia: a torque step from a velocity-mode settle failed (`M<i>` before `MC0` is a speed target near 0, the PI
  brakes: J -0.031 / 0.014). Final version: velocity target steps 4 -> 6.5 -> 4 rad/s with the soft PI, integral fit on
  the measured iq; J +10 % / +12 % (velocity filter lag), current bias 2 / 29 mA.
- Friction in torque mode ran away on GD32 (tc margin): steady speeds in velocity mode with the soft PI
  (MVP0.2 MVI0.3), points with speed sd >= 25 % skipped. Breakaway from the torque ramp reads high (information only).
- Safety: sampling stops on fault/disable, mean |i| > 1.2 imax + 0.3, one read > imax + 1.5, |vel| > vmax; ME0, M0 and
  restore of MLC/MVP/MVI/D/DT/zero in `finally`; heartbeat XH1 kept alive with P.

## 2026-12-10 — ADC sampling window in the model, GD32 sampling point sweep on the model (no board)
plant.h/.cpp: optional ADC window (`adc_sp`, `adc_tsamp`, `adc_tconv`, `adc_tau`, `adc_ring`, `adc_ring_t`); defaults
give the old sample: simfw, simfw_f103_combo and `benchsim compare` outputs identical (same source and libraries).
The low side gate turns off at the compare edge (the switching segments centre the dead time, right for the volt-
seconds only); a window that ends after it reads the amplifier rail (1.65 V / (CS_SHUNT |CS_GAIN|) = 82.5 A).

- **Duty centre**: the bench firmware centres the PWM at driver.voltage_limit / 2 = 0.95 x 26 / 2, duty 0.475, not 0.5
  (2026-11-22 entry). Peak duty 0.515 at 1.2 V, 0.525 at 1.5 V; with the bench limits (ia / ib first valid 0.555 /
  0.565 at 1.2 V, 0.565 / 0.575 at 1.5 V) the windows end **1.25 us (ia) and 1.56 us (ib)** after the trigger, not
  0.47 / 0.78 us. (DRIVER_VOLTAGE_LIMIT_RATIO 0.95 is in the first commit of this repository, 2026-11-24: very likely
  the same firmware; to confirm on the board by reading the compare registers.)
- `sampling_sim.py` with adc_tsamp 1.25 us, adc_tconv 0.31 us, gd32f130 profile: valid from sp 0.565 (1.2 V) and 0.575
  (1.5 V) up to 0.995, below: rail reads, overcurrent cut (fault 2), as on the bench (fitted, not a validation). The
  bench saw ia valid one step before ib without a cut: partial reads near the limit, i.e. adc_tau > 0 (not fitted:
  the CSV of 2026-11-22 is not in the repository).
- **Consequence (to check on the board)**: with sampling_point 0.98 the ib window is valid only up to a duty of
  0.98 - 1.56 / 31.25 = 0.93, below the driver limit 0.95: at phase amplitudes above ~13.7 V (high speed) ib would
  read wrong. The 2026-11-22 entry concluded 0.98 was safe at full voltage with the 0.5 centre.
- XO with any valid sp: offsets within +-10 mA of the model's zero (noise), no sampling effect in the model unless
  adc_ring is set (amplitude and decay unknown: to measure on the board, offsets / mean current vs sampling point and
  duty).

## 2026-12-10 — Runaway when the ADC can8.1 / 0.026 the current? (model only, test_native/benchfw/adc_runaway.py)
gd32f130 profile, sampling point 0.98, GD32 window (tsamp 1.25 us, tconv 0.31 us), velocity loop foc_current, targets
10 -> 45 rad/s, simulator-only limits lifted (MLU14, XS0). **On the bench the case cannot happen with the current
limits**: FOC_VOLTAGE_LIMIT 4 V and the 15 rad/s overspeed cut keep the peak duty <= ~0.61 (limit 0.93).

| case (forward / reverse alike) | speed at target 42-45 | true \|i\| mean / peak | measured iq | cut |
|---|---|---|---|---|
| ideal ADC | 40.3 rad/s (voltage limit) | 0.3 / 0.5-1.4 A | 0.25 A | - |
| window, tau 0 (rail reads 82.5 A) | 37.5 | 0.9-1.2 / 5.5-6.6 A | 2.0 A (= current limit) | **none** |
| window, tau 0.3 / 1 us (partial reads 25-50 A) | 39.8 / 40.7 | 0.5 / 2.5-3.3 A | 1.5-1.8 A | none |
| rail sign flipped, tau 0 or 1 us | falls, cut | spike 11-15 A | -57 / +22 A | overcurrent ~2 ms after |
| rail sign flipped, cut off (XI0) | 29.5 / -33, oscillating | 3.3-3.9 / 43-46 A | 1.1 A | - |

- With the sign of the model (high side on: node at the bus, the inverting reading gives -rail), the wrong reads look
  like a large current along the motion: the current PI lowers the voltage, the speed stalls ~3 rad/s below the
  voltage limit. **No runaway**, but true peaks of 5.5-6.6 A go unseen: the bad reads only cover part of each electrical
  period, the cut needs 10 loops in a row above 4 A.
- With the opposite sign (amplifier clamp or phase reversal with the node far above its input range: unknown) the
  error turns the feedback positive: current spikes until the overcurrent cut (11-15 A), 43-46 A peaks without it.
- To measure on the board, safely (open loop, low voltage, like the 2026-11-22 sweep): the sign and size of the reads
  at an invalid sampling point (`ol_run.py --out` keeps the raw ia / ib), and whether they are rail reads or partial.
- Possible firmware guard: discard or flag a phase whose duty leaves less than the window before the compare edge.

## 2026-12-10 — Low speed limit of the MXLEMMING observer on the model (test_native/benchfw/obs_floor.py, no board)
gd32f130 profile (lib d0f4aa38), velocity loop on the halls with the soft PI (MVP0.2 MVI0.3), observer in parallel
(DO1, passive), its angle against the true rotor angle. Floor = lowest speed from which the p95 of |error| stays
< 30 deg el. Cells in the script output: bias / sd / p95 [deg el.].

| case | floor, no load | floor, 0.3 Nm load (~0.6 A) | p95 at 1 rad/s (no load / load) |
|---|---|---|---|
| ideal (no noise, no dead time) | <= 0.25 | - | 2 |
| no dead time, noise 0.2 A, R right | <= 0.25 | 1 (the hall drive stalls below) | 6 / 6 |
| **today**: firmware R 0.1664, no compensation | **5** | **8** | 58 / 75 |
| R 0.48 (MR0.48), no compensation | 5 | - | 57 |
| R + library compensation D0.72 DT0.09 (charac_run values) | 5, **worse below 2** (bias +-158 deg) | - | 172 |
| R + compensation, threshold 0.2 A | 1 | - | 27 |
| **R + XV0.72,0.09** (observer voltage with the loss) | **1** | **1** | 27 / 11 |
| XV with R 0.1664 / R +10 % | 1 / 1 | 2 / 1 | 27 / 35 (load) |
| XV with Ud -15 % / +15 %, i0 x 2 | 2 / 2 / 2 | - | 30 / 48 / 42 |
| XV with offsets 0.03 / -0.02 A | 3 | 1 | 130 / 24 |

- **The dead time sets the floor**: noise and R alone allow 0.25 rad/s. Without any correction the observer is biased
  +14..+60 deg and usable from ~5 rad/s (8 with load).
- **The library compensation does not help the observer as tuned for the current**: its linear ramp gives the full D
  from DT, the real loss is only Ud / 2 at i0 and grows slowly; at low speed the phase currents (~0.1 A, friction) sit
  on that knee and the observer integrates ~0.3 V too much. A wider ramp (DT 0.2) or XV both reach ~1 rad/s.
- XV (BENCH_SIMULATOR only, bench.cpp `observerUpdate`): Ualpha/Ubeta given to the observer = commanded + library
  compensation - commutation loss, per phase from the current setpoint. Needs Ud and i0 within ~15 %
  (tools/charac_run.py deadtime gives them) and the current offsets within ~0.01-0.02 A at no load (XA tracking).
- The observer R matters little at these currents (R 0.1664 vs 0.48: floor 1 unloaded, 2 with 0.6 A); config.h
  PHASE_RESISTANCE 0.1664 is ~3x below the model and the DC estimate (~0.5): to correct once measured on the board.
- Passive observer only: with the observer driving the FOC (sensorless) the error feeds back; not tested yet.

## 2026-12-10 — Dead-time compensation shape: observer floor and current quality (model only)
Physical loss shape (Ud |i| / (2 i0) below the knee, Ud (1 - i0 / (2|i|)) above) as an experiment on the library
(test_native/benchfw/patches/dt-physical-shape.patch on d0f4aa38: DT < 0 selects it, knee = -DT), against the library's
linear ramp. gd32f130 model, D 0.72, i0 0.09 (charac_run values), MR0.48.

Observer (obs_floor.py, p95 of the angle error [deg el.], passive observer on the halls):

| compensation | floor no load | p95 at 1 rad/s no load / 0.3 Nm |
|---|---|---|
| none | 5 rad/s | 57 / 75 |
| ramp DT 0.09 (= i0, what charac_run applied) | 5 (+-158 deg below 2) | 172 / - |
| ramp DT 0.12 / 0.15 / 0.18 / 0.20 / 0.22 / 0.24 / 0.30 | - | 163 / 62 / 28 / 27 / 30 / 33 / 38 (load 25-33) |
| physical shape (knee 0.09) | 1 rad/s | 27 / **9** |
| none + XV (observer voltage corrected) | 1 rad/s | 27 / 11 |

Current quality (dt_shape.py, true ia distortion h2-h13 / 6th harmonic of true iq):

| compensation | 2 rad/s 0 Nm | 5 rad/s 0 Nm | 2 rad/s 0.3 Nm | 5 rad/s 0.3 Nm |
|---|---|---|---|---|
| none | 3 % / 1 mA | 6 % / 3 mA | 11 % / 53 mA | 14 % / 69 mA |
| ramp DT 0.09 | 4 % / 5 mA | 10 % / 7 mA | 8 % / 11 mA | 8 % / 15 mA |
| ramp DT 0.24 | 3 % / 1 mA | 6 % / 3 mA | 4 % / 17 mA | 6 % / 23 mA |
| physical shape | 3 % / 0 mA | 7 % / 5 mA | **1 % / 3 mA** | **3 % / 3 mA** |

- The place of the compensation (per phase in setPhaseVoltage, Ualpha/Ubeta without it) is right: with a compensation
  equal to the loss, the observer needs no correction. The linear ramp at DT = knee over-compensates ~0.3 V at the
  low speed currents (~0.1 A): the current PI absorbs it, the observer integrates it (back-EMF 0.16 V at 0.5 rad/s).
- Best linear ramp for the observer: DT 2.0-2.2 x i0 (least squares on the shape: 2.6 x i0). tools/charac_run.py now
  applies DT = 2.2 x i0 (checked on simfw serve: i0 0.087 -> DT 0.191).
- The physical shape is best everywhere: same observer floor as XV, much lower torque ripple under load. Cost: one
  division per phase (F103 without FPU: to measure). Candidate for a library change, after the board measurements.

## 2026-12-10 - VESC-style dead-time compensation on the observer (model, GD32 profile)
VESC (vedderb/bldc master, motor/mcpwm_foc.c `update_valpha_vbeta`, read verbatim): `foc_dt_us` compensates only the
voltage given to the observer (comment "not used to control the switching times"); the PWM (`foc_svm(mod_alpha_raw,
...)`) is not compensated. Shape: hard sign of the filtered measured currents (id_filter/iq_filter rotated to a, b, c),
magnitude foc_dt_us * f_zv (modulation units), no knee; the modulation is then EMA-filtered (0.01 at 0 rpm). Optional
measured phase voltages (phase filters) replace the magnitude below `foc_phase_filter_max_erpm`.
Model: obs_floor.py, simfw, XV<Ud>,0.001 (hard sign of the current setpoints) vs XV0.72,0.09 (physical shape).
p95 |error| deg el. at 0.5/1/2/3/5 rad/s: R 109/39/22/15/7 (floor 2); R+XV 66/29/21/19/16 (floor 1);
R+XV-hardsign 167/176/163/70/35 (none); loaded 0.3 Nm: L:R+XV floor 1, L:R+XV-hardsign floor 3.
The hard sign flips the 0.72 V term at each zero crossing of a small current: worse than no compensation unloaded.
VESC softens this with filtered currents and the heavy modulation filter (not reproduced here).

## 2026-12-10 - MESC-style dead-time compensation (model, GD32 profile)
MESC (davidmolony/MESC_Firmware master, MESC_Common/Src/MESCpwm.c, `#ifdef DEADTIME_COMP`, read verbatim): after SVPWM,
each CCR is moved by +/- `FOC.deadtime_comp` timer ticks by the hard sign of the measured phase current (threshold
-30 mA, so a near-zero current gets +). The step is measured by `MESCmeasure_GetDeadtime` (TEST_TYPE_DEAD_TIME_IDENT):
one phase on, the others at 0, the on-time is servoed to hold 1 A and averaged (phase U result used for all three).
DEADTIME_COMP_V default 0. The flux observer (MESCfluxobs.c) reads FOC.Vab, computed from Vd/Vq before the CCR step:
it sees the uncompensated command (like SimpleFOC). Source comment: "slight audible buzz", "ineffective" near zero.
Model: library ramp with DT0.001 (hard sign of the current setpoints, D0.72).
dt_shape.py THD / iq h6 at 2 and 5 rad/s, 0 Nm: 44 % / 7 mA, 42 % / 11 mA (none: 3 % / 1 mA, 6 % / 3 mA);
0.3 Nm: 10 % / 9 mA, 10 % / 12 mA (physical shape: 1 % / 3 mA, 3 % / 3 mA; none 11 % / 53 mA, 14 % / 69 mA).
obs_floor.py p95 at 0.5/1/2/3/5 rad/s: R+comp-hardsign 177/176/166/86/36 (no floor); loaded floor 2 (ramp DT0.24: 1 / 2).
(R+comp-shape rows in that run used simfw, not simfw_shape: not valid; shape results are in the earlier entry.)

## 2026-12-10 - Dead-time compensation methods on a "good board" profile (model)
Profile: simfw (gd32f130 firmware), model tsw=-0.53e-6 (effective dead time 0.3 us instead of 1.58), coss=0.5e-9,
noise=0.02 (shunt + amplifier instead of R_ds_on 0.20). Same motor, Vbus, 16 kHz, firmware loop. charac_run deadtime on
this profile: R 0.489, Ud 0.135 V, i0 0.042 A (GD32 profile: 0.72 V, 0.09 A). Comp values D0.135, DT 0.042 / 0.11 / -0.042.
dt_shape.py --board good:
```
case                 2 rad/s 0 Nm                  5 rad/s 0 Nm                  2 rad/s 0.3 Nm                5 rad/s 0.3 Nm              
none                THD    6% iq6   4mA w sd 0.01  THD    9% iq6  10mA w sd 0.01  THD    5% iq6  11mA w sd 0.01  THD    6% iq6  16mA w sd 0.01
ramp DT0.042        THD    7% iq6   7mA w sd 0.01  THD    6% iq6   6mA w sd 0.01  THD    1% iq6   1mA w sd 0.01  THD    1% iq6   2mA w sd 0.01
ramp DT0.11         THD    6% iq6   5mA w sd 0.01  THD   12% iq6  16mA w sd 0.01  THD    1% iq6   1mA w sd 0.01  THD    1% iq6   1mA w sd 0.01
physical i0 0.042   THD    5% iq6   1mA w sd 0.01  THD    7% iq6   5mA w sd 0.01  THD    0% iq6   1mA w sd 0.01  THD    1% iq6   1mA w sd 0.01
hard sign (MESC)    THD   20% iq6   5mA w sd 0.01  THD   16% iq6   4mA w sd 0.00  THD    2% iq6   1mA w sd 0.01  THD    2% iq6   2mA w sd 0.01
iq mean [A]: 2/0: 0.11, 5/0: 0.12, 2/0.3: 0.73, 5/0.3: 0.74
```
obs_floor.py (G: = good board unloaded, GL: = 0.3 Nm; ~ = hall drive stalls, not an observer result):
```
# simfw, frame offset +4.9 deg el. (G:none at 5.0 rad/s)
case                         0.25              0.5                1                2                3                5   floor
G:none             +42/ 26/ 94     +24/  8/ 39     +14/  4/ 20      +6/  2/ 10      +3/  2/  5      -0/  1/  2    1.0
G:ramp-i0          -38/ 72/148      -7/ 53/ 78      -3/ 11/ 17      -4/  4/ 10      -5/  2/  8      -6/  1/  7    1.0
G:ramp-2.6i0        +7/ 12/ 30      -2/ 10/ 16      -4/  2/  7      -5/  1/  6      -5/  1/  6      -6/  0/  6    0.25
G:hardsign         -79/ 90/168     -11/ 66/100      -4/ 12/ 19      -5/  4/ 10      -5/  2/  8      -6/  1/  7    1.0
G:XV                +3/ 11/ 22      -3/  6/  9      -3/  2/  6      -4/  1/  5      -4/  1/  5      -5/  0/  5    0.25
G:XV-hardsign      -54/ 88/170      -8/ 57/ 88      -4/ 12/ 19      -5/  5/ 11      -5/  3/  9      -6/  1/  7    1.0
GL:none           +110/  1/110~    +69/ 40/110~    +17/  5/ 25      +8/  3/ 12      +5/  2/  7      +1/  1/  2    1.0
GL:ramp-i0        -160/  2/161~   +157/ 71/164~     -4/  1/  6      -5/  0/  6      -5/  0/  6      -6/  0/  6    1.0
GL:ramp-2.6i0     -160/  2/161~   +157/ 71/164~     -4/  1/  6      -5/  0/  5      -5/  0/  5      -5/  0/  6    1.0
GL:hardsign        -70/  1/ 70~    -90/ 68/173~     -4/  1/  6      -5/  0/  6      -5/  0/  6      -6/  0/  6    1.0
GL:XV             +152/ 10/161~    +76/ 56/134~     -4/  1/  6      -5/  0/  5      -5/  0/  5      -5/  0/  6    1.0
GL:XV-hardsign     -70/  1/ 70~    -90/ 68/173~     -5/  1/  7      -5/  1/  6      -5/  0/  6      -6/  0/  6    1.0
cells: bias / sd / p95 of |error| [deg el.], ! = motor disabled during the run, ~ = true speed < 80 % of the target (the hall drive stalls: not an observer result)
# simfw_shape, frame offset +4.9 deg el. (G:none at 5.0 rad/s)
case                         0.25              0.5                1                2                3                5   floor
G:none             +42/ 26/ 94     +24/  8/ 39     +14/  4/ 20      +6/  2/ 10      +3/  2/  5      -0/  1/  2    1.0
G:shape             +3/ 13/ 24      -2/  5/  9      -3/  2/  6      -4/  1/  5      -4/  1/  5      -5/  0/  5    0.25
GL:none           +110/  1/110~    +69/ 40/110~    +17/  5/ 25      +8/  3/ 12      +5/  2/  7      +1/  1/  2    1.0
GL:shape          +144/  9/152~    +73/ 52/127~     -3/  1/  5      -4/  0/  5      -5/  0/  5      -5/  0/  5    1.0
cells: bias / sd / p95 of |error| [deg el.], ! = motor disabled during the run, ~ = true speed < 80 % of the target (the hall drive stalls: not an observer result)
```
Summary: the defect is ~5x smaller; with load every method removes the 6th harmonic (iq6 1-2 mA, THD 0-2 %), and all
observer floors are 1 rad/s (lower speeds stall on the halls). Unloaded, the hard sign still adds THD (16-20 % vs 6-9 %
none) and the observer floor goes from 0.25 (ramp 2.6 i0, XV, shape) to 1 rad/s with ramp DT = i0 / hard sign / XV hard sign.

## 2026-12-10 - Sign source of the dead-time compensation: setpoints vs measured currents (MESC buzz, model)
MESC takes the sign from the raw measured phase currents. Model: simfw / simfw_shape rebuilt with the new XL<Tf>
command (bench.cpp, BENCH_SIMULATOR: current LPF time constant; gd32f130 default 0.00032). `dt_shape.py --mesc`
[--board good]: every case XL0 (unfiltered dq currents, also in the PI loop); measured = DM1 (deadtime_comp_use_measured).
New column hf: rms of the true iq minus its harmonics 0-13 (broadband part up to the 2.2 kHz trace Nyquist rate).
GD32 profile (Ud 0.72, i0 0.09, noise 0.20 A):
```
case                 2 rad/s 0 Nm                  5 rad/s 0 Nm                  2 rad/s 0.3 Nm                5 rad/s 0.3 Nm              
none                THD   3% iq6   1mA hf  25mA   THD   6% iq6   3mA hf  44mA   THD  11% iq6  52mA hf  49mA   THD  13% iq6  65mA hf  59mA 
hard, setpoints     THD  44% iq6   7mA hf  26mA   THD  42% iq6  11mA hf  43mA   THD  10% iq6   8mA hf  49mA   THD  10% iq6  11mA hf  60mA 
hard, measured      THD  18% iq6   5mA hf 174mA   THD  16% iq6  11mA hf 161mA   THD   5% iq6  16mA hf  93mA   THD   5% iq6  15mA hf  93mA 
phys, setpoints     THD   3% iq6   0mA hf  24mA   THD   7% iq6   5mA hf  43mA   THD   1% iq6   2mA hf  49mA   THD   3% iq6   3mA hf  60mA 
phys, measured      THD   8% iq6   4mA hf 103mA   THD   8% iq6   6mA hf 108mA   THD  10% iq6  34mA hf  74mA   THD  14% iq6  48mA hf  76mA 
iq mean [A]: 2/0: 0.11, 5/0: 0.12, 2/0.3: 0.73, 5/0.3: 0.74
```
Good board (Ud 0.135, i0 0.042, noise 0.02 A):
```
case                 2 rad/s 0 Nm                  5 rad/s 0 Nm                  2 rad/s 0.3 Nm                5 rad/s 0.3 Nm              
none                THD   6% iq6   4mA hf  17mA   THD   9% iq6  10mA hf  37mA   THD   5% iq6  11mA hf  24mA   THD   6% iq6  15mA hf  43mA 
hard, setpoints     THD  19% iq6   5mA hf  17mA   THD  15% iq6   4mA hf  37mA   THD   2% iq6   1mA hf  24mA   THD   2% iq6   1mA hf  43mA 
hard, measured      THD  15% iq6   1mA hf  23mA   THD  22% iq6   2mA hf  39mA   THD   2% iq6   1mA hf  24mA   THD   2% iq6   0mA hf  43mA 
phys, setpoints     THD   5% iq6   1mA hf  17mA   THD   7% iq6   5mA hf  37mA   THD   0% iq6   0mA hf  24mA   THD   1% iq6   2mA hf  43mA 
phys, measured      THD   8% iq6   4mA hf  18mA   THD  13% iq6  11mA hf  37mA   THD   1% iq6   1mA hf  24mA   THD   1% iq6   1mA hf  43mA 
iq mean [A]: 2/0: 0.11, 5/0: 0.12, 2/0.3: 0.73, 5/0.3: 0.74
```
GD32: the hard sign of the measured currents raises the broadband iq ripple from 25-44 to 161-174 mA unloaded (the
buzz); the physical shape on measured currents still 103-108 mA (its slope Ud/(2 i0) = 4 Ohm > R 0.48: negative
resistance on the noise, and it loses the 6th harmonic correction under load, 34-48 mA). From the setpoints both add no
ripple; physical shape best. Good board: the noise is 10x smaller, the measured sign adds little ripple (23 vs 17 mA);
the buzz MESC reports is not reproduced (MESC loop at the PWM rate, -30 mA threshold, real noise spectrum not modelled).

## 2026-12-10 - Web page: boards and motors as presets (simulated board builds), no board
Page: Board (GD32F130 split, Gen 1 F103, B-G431B-ESC1) x Motor (hoverboard wheel, hoverboard wheel of the F103 bench)
x Sensor (hall smoothing / raw, encoder, sensorless), all on the three SimpleFOC dev builds (simfw_sim-*-dev.js,
official Arduino-FOC ae7b3add, drivers 1f67e02). New start-up keys of the simulated board (include/board_sim.h,
simfw.cpp): fw_align (ALIGN_VOLTAGE), fw_cbw (CURRENT_BANDWIDTH), fw_csdrv (offset calibration with the driver on;
bench.cpp: CS_CALIBRATE_DRIVER_ON, true on the real boards), fw_R (phase resistance given to the firmware, 0 = model R).
- F103 preset + F103 bench motor on simfw_sim-hall_dev vs the former simfw_f103-dev_dev (same commands as the page:
  XR1 MLU4 MVP0.2 MVI0.3 MT2 MC1 M1/M3): identical traces bit for bit (max |dw| 0) at 1 and 3 rad/s, noise 0 and 0.18.
  The difference found on the way: the dedicated build gives the firmware PHASE_RESISTANCE 0.1664 (config.h), the
  simulated board the model R 0.48 (current PI I 104.6 vs 301.6): fw_R=0.1664 in the F103 bench motor preset.
  Not modelled on the generic build: the F103 run-time Vbus reads (constant bus here: no effect) and TORQUE_TARGET_MAX.
- ESC1 preset on simfw_sim-sensorless_dev vs simfw_esc1_dev (EXTRA_DEFS=-DBENCH_NO_DEADTIME), open loop 0.5 rad/s
  MLU0.6: same statistics (w 0.5007 sd 0.052, peak ia 0.8275 A); traces not identical (the sensorless build links the
  observer as the sensor: other start-up timing). With noise=0 the dev observer gives NaN angles (zero currents).
- ESC1 sensorless (observer as the sensor) does not start from standstill in the model, M5 velocity or 1 A torque:
  the observer angle wanders, uq/ud at the 4 V limit, |i| ~0.2 A; with noise=0.2 (GD32 level) it starts at 5 rad/s.
  Written in the ESC1 description; not tested on the board.
- Default motor: the firmware gets the model R (0.48); the F103 bench motor keeps 0.1664 as on that bench (with it the
  GD32 sensorless start at M5 fails: 0.28 rad/s).
- page_test.js: 43/43 (boards x sensors start-ups, #f103 link, board change to ESC1). GD32 smoke: calibration 0.576 V.

## 2026-12-10 - ESC1 sensorless start in the model: marginal, not "no start" (model, no board)
User report: the observer worked on the real ESC1 (conditions not logged). Model (simfw_sim-sensorless_dev, ESC1
preset, XR1 MLU4 MT2 MC1 M5 from standstill): default (loop with observer 80 us estimated, noise 0.04) 0 starts in 10
seeds; loop_obs_us 90 / 100 start (2 seeds at 100), 120 no start, 150 4.69 rad/s or no start by seed, 175 3.42;
noise 0.15 / 0.2 start. The start depends on unmeasured estimates: page description corrected (no claim that it
does not start), page_test no longer checks the ESC1 sensorless speed. To settle: XP loop time on the ESC1.

## 2026-12-10 - Loop time jitter in the model: ESC1 sensorless torque start (model, no board)
User: on the real ESC1 the observer as the sensor from standstill in torque mode worked. Model (ESC1 preset,
simfw_sim-sensorless_dev, XR1 MLU4 MT2 MC0 M1): no start at the default estimates; scan of the loop time with the
observer at noise 0.04: starts at 70 / 79 / 79.5 / 80.5 / 81 / 90 / 100 / 119 / 120 / 121 us, no start at 40, 60, 80 us
= exact multiples of half / whole PWM periods (25 kHz: 40 us). An exactly periodic loop locked to the PWM samples the
same point every loop: a model artefact. New key loop_jit (simfw.cpp, default 0: native results unchanged): each loop
lasts loop_us x (1 + u), u uniform +-loop_jit. ESC1 at 80 us: loop_jit 0.002 no start (3 seeds), 0.01 and 0.03 start
(3 / 3 seeds each, 11.7 rad/s at 1 A; velocity M5: 5.0 rad/s, 3 / 3). Page: loop_jit 0.01 on every board (estimate,
"Loop jitter" slider in the PWM tab). page_test 44/44, new check: ESC1 sensorless torque 1 A from standstill starts.
Seen on the way: after a sensor change from a running hall motor to sensorless (velocity 5 kept), switching to torque
1 A left the ESC1 at 0 rad/s; from a fresh start it runs. Not investigated.

## 2026-12-10 - Earlier dead-time / observer studies re-run with loop jitter (model, GD32 profile)
simfw / simfw_shape rebuilt with loop_jit; obs_floor.py and dt_shape.py take `--extra k=v` (model parameters added to
every case). GD32 loop 219 us = 7.008 half PWM periods: not locked (the sampling point drifts slowly). Same runs with
loop_jit 0 and 0.01 (frame reference: ideal case at 8 rad/s, so the numbers differ from the earlier tables):
```
== loop_jit 0
# simfw, frame offset -1.1 deg el. (ideal at 8.0 rad/s)
case                          0.5                1                2                3                5                8   floor
ideal               +1/  3/  6      +1/  1/  2      +1/  0/  1      +1/  0/  1      +1/  0/  1      +0/  0/  0    0.5
today              +52/ 22/ 96     +40/ 11/ 58     +29/  7/ 41     +25/  6/ 34     +18/  4/ 25     +14/  3/ 18    5.0
R                  +57/ 30/126     +39/ 11/ 57     +28/  7/ 40     +24/  6/ 33     +18/  4/ 24     +13/  3/ 18    5.0
R+comp-th0.24      +28/ 14/ 49     +20/  8/ 33     +13/  5/ 21     +12/  4/ 18      +9/  3/ 13      +6/  2/  9    2.0
R+XV                -3/ 31/ 65     +10/ 12/ 27      +6/  6/ 17      +7/  5/ 14      +5/  2/  9      +4/  2/  7    1.0
L:today            +79/ 34/116~    +51/ 14/ 75     +40/ 11/ 58     +34/  8/ 47     +26/  6/ 34     +19/  4/ 25    8.0
L:R+XV            +170/ 68/163~     -4/  4/ 11      +0/  3/  6      +1/  3/  5      +1/  2/  4      +1/  1/  2    1.0
L:R+comp-th0.24   -170/ 58/178~     +1/ 17/ 29      +2/  7/ 12      +1/  4/  8      +0/  2/  4      -0/  1/  3    1.0
# simfw_shape, frame offset -1.1 deg el. (ideal at 8.0 rad/s)
case                          0.5                1                2                3                5                8   floor
ideal               +1/  3/  6      +1/  1/  2      +1/  0/  1      +1/  0/  1      +1/  0/  1      +0/  0/  0    0.5
R+comp-shape        +9/ 26/ 58      +9/ 12/ 27      +6/  6/ 16      +7/  5/ 14      +5/  2/  9      +4/  2/  7    1.0
L:R+comp-shape    +167/ 66/164~     +2/  4/  9      +2/  2/  6      +2/  2/  5      +1/  1/  3      +1/  1/  2    1.0
case                 2 rad/s 0 Nm                  5 rad/s 0 Nm                  2 rad/s 0.3 Nm                5 rad/s 0.3 Nm              
none                THD   3% iq6   1mA hf  22mA   THD   6% iq6   3mA hf  42mA   THD  11% iq6  53mA hf  45mA   THD  14% iq6  69mA hf  56mA 
ramp DT0.09         THD   4% iq6   5mA hf  22mA   THD  10% iq6   7mA hf  42mA   THD   8% iq6  11mA hf  45mA   THD   8% iq6  15mA hf  56mA 
ramp DT0.24         THD   3% iq6   1mA hf  22mA   THD   6% iq6   3mA hf  41mA   THD   4% iq6  17mA hf  45mA   THD   6% iq6  23mA hf  57mA 
physical i0 0.09    THD   3% iq6   0mA hf  22mA   THD   7% iq6   5mA hf  41mA   THD   1% iq6   3mA hf  45mA   THD   3% iq6   3mA hf  56mA 
hard sign (MESC)    THD  44% iq6   7mA hf  23mA   THD  42% iq6  11mA hf  41mA   THD  10% iq6   9mA hf  45mA   THD  10% iq6  12mA hf  56mA 
iq mean [A]: 2/0: 0.11, 5/0: 0.12, 2/0.3: 0.73, 5/0.3: 0.74
== loop_jit 0.01
# simfw, frame offset -1.1 deg el. (ideal at 8.0 rad/s)
case                          0.5                1                2                3                5                8   floor
ideal               +1/  3/  7      +1/  1/  2      +1/  0/  1      +1/  0/  1      +1/  0/  1      +0/  0/  0    0.5
today              +63/ 28/125     +38/ 11/ 56     +29/  7/ 42     +25/  6/ 34     +19/  4/ 25     +14/  3/ 19    5.0
R                  +69/ 43/153     +36/ 11/ 55     +28/  7/ 40     +24/  6/ 33     +18/  4/ 24     +13/  3/ 18    5.0
R+comp-th0.24      +31/ 14/ 53     +15/  8/ 28     +13/  5/ 22     +12/  4/ 17      +9/  3/ 14      +6/  2/  9    1.0
R+XV                -2/ 52/120      +4/ 14/ 29      +6/  7/ 19      +6/  4/ 12      +6/  3/ 10      +4/  2/  7    1.0
L:today            +86/ 31/116~    +51/ 15/ 75     +40/ 11/ 58     +34/  8/ 47     +26/  6/ 34     +19/  4/ 24    8.0
L:R+XV            -108/108/165~     -4/  5/ 11      +0/  4/  7      +1/  3/  6      +1/  2/  4      +1/  1/  2    1.0
L:R+comp-th0.24   -138/ 97/163~     +1/ 22/ 38      +2/  8/ 16      +1/  5/ 10      +1/  2/  5      -0/  1/  3    2.0
# simfw_shape, frame offset -1.1 deg el. (ideal at 8.0 rad/s)
case                          0.5                1                2                3                5                8   floor
ideal               +1/  3/  7      +1/  1/  2      +1/  0/  1      +1/  0/  1      +1/  0/  1      +0/  0/  0    0.5
R+comp-shape       +17/ 39/105      +4/ 15/ 30      +6/  7/ 19      +6/  4/ 12      +6/  3/ 10      +4/  2/  7    2.0
L:R+comp-shape    -169/130/177~     +2/  5/ 10      +2/  3/  7      +2/  2/  6      +1/  1/  3      +1/  1/  2    1.0
case                 2 rad/s 0 Nm                  5 rad/s 0 Nm                  2 rad/s 0.3 Nm                5 rad/s 0.3 Nm              
none                THD   4% iq6   1mA hf  22mA   THD   7% iq6   4mA hf  41mA   THD  11% iq6  52mA hf  45mA   THD  13% iq6  65mA hf  59mA 
ramp DT0.09         THD   4% iq6   6mA hf  22mA   THD  11% iq6   9mA hf  42mA   THD   8% iq6  12mA hf  45mA   THD   8% iq6  19mA hf  59mA 
ramp DT0.24         THD   4% iq6   1mA hf  22mA   THD   7% iq6   4mA hf  41mA   THD   4% iq6  18mA hf  46mA   THD   6% iq6  26mA hf  59mA 
physical i0 0.09    THD   4% iq6   0mA hf  22mA   THD   8% iq6   7mA hf  41mA   THD   1% iq6   1mA hf  45mA   THD   3% iq6   2mA hf  59mA 
hard sign (MESC)    THD  45% iq6   7mA hf  23mA   THD  43% iq6   9mA hf  41mA   THD  10% iq6  10mA hf  45mA   THD  10% iq6  16mA hf  59mA 
iq mean [A]: 2/0: 0.11, 5/0: 0.12, 2/0.3: 0.73, 5/0.3: 0.74
```
Conclusions unchanged: today floor 5 (8 loaded), ramp 2.6 i0 / XV / physical shape 1-2 rad/s, the floor moves by one
step only where p95 sits at the 30 deg limit (R+comp-shape 1 rad/s: 27 -> 30 deg). Current quality within +-1 % THD
and +-4 mA iq6; physical shape still best under load (1-3 mA), hard sign still 42-45 % THD unloaded.

## 2026-12-10 - Web page: one motor (measured wheel)
User decision: one hoverboard wheel in the simulation (other wheels may be measured later). Motor "Hoverboard wheel":
R 0.48, L 0.369 mH, KV 17, 15 pp, hall edges and mechanics (J 0.004, tc 0.12, B 0.003) of the F103 bench wheel; the
firmware is given the model R (fw_R 0, adjustable). Link #f103 -> board f103, motor wheel, hall.
With the measured dry friction (0.12 instead of 0.05 N.m) the ESC1 sensorless velocity start from standstill is
uncertain in the model (simfw_sim-sensorless_dev, loop_jit 0.01, 3 seeds): M10 3/3, M5 1/3, M2 0/3; torque 1 A starts.
Written in the ESC1 description; page_test 44/44 (ESC1 sensorless velocity: no fault only; torque start checked).

### 2026-12-11 - virtual bench: motor view first, torque mode at start-up (web page only)
The page opens on the Cross-section view (first button) and starts in torque mode, FOC current, target 0.3 A
(init `MT2 MC0 M0.3 ME1` for all sensors); velocity stays reachable through Control loop. F103 board init keeps only
its velocity PI (`MVP0.2 MVI0.3`). With the wheel friction (0.12 N.m) 0.3 A turns the wheel at about 8 rad/s on GD32
hall. page_test 45/45 (new start-up check: mech view shown, MC0 MT2, wheel turning). No web JS rebuild (index.html only).

### 2026-12-11 - virtual bench: firmware loop rate instead of sim time (web page only)
The status line shows the firmware loop rate (loops per second of sim time, filtered; what XP measures on a board)
in place of the sim time, followed by "real time" or the slow-down factor. Page values: GD32 hall 4.60 kHz,
sensorless 3.54 kHz, F103 hall 2.34 kHz, ESC1 hall 16.70 kHz, sensorless 12.52 kHz (model loop times, not measured
on ESC1: docs/bench-todo.md). page_test 46/46 (new check: loop rate shown, GD32 hall ~4.6 kHz).

### 2026-12-11 - virtual bench: Limits pop-up (web page only)
A "Limits" button in the Target card (phone: free cell after the torque menu) opens a non-modal pop-up with the
current, velocity and voltage limits and the overspeed / overcurrent cuts: the same firmware values as the General
tab (MLC, MLV, MLU, XS, XI), read back, closed with x, Escape or a click outside. The limits that bound the current
mode in SimpleFOC dev (FOCMotor::move / loopFOC, ae7b3add) are marked: voltage limit in voltage torque, current limit
in the current modes (also the velocity PID output), plus the velocity limit in angle and angle open loop.
page_test 48/48 (new: pop-up sends MLC and syncs the General tab, marks per mode, closes; phone: fits the screen).

### 2026-12-11 - virtual bench: Tuning and Load pop-ups, phone settings sheets (web page only)
Pop-ups generalised (one open at a time, non-modal, x / Escape / click outside; next to the button on a computer,
a sheet above the panel bar on a phone).
- Tuning (Target card, "PID" on a phone): the PID of the loops the current mode runs (torque DC: q; FOC: q, d; velocity:
  + velocity; angle: + angle; voltage torque and open loops: none, said so), sent as M<pid><field> and read back.
  Phone: P, I, Tf only (D and ramp in the PID tab).
- Load (motor card): the model load torque tl (0-0.4 N.m), as the Mechanics tab; the button shows "Load •" when loaded.
- Phone only: a gear after the Board, Motor and Sensor menus and after the supply ON button opens the matching tabs
  (board: power stage, PWM, current sense; motor: real motor, mechanics; sensor; supply: power stage) in a sheet
  (the Configuration card, moved there while open; long description clamped to 2 lines, tap to expand).
page_test 52/52 (new: Tuning rows per mode and MVP, Load sets tl and clears, phone Board sheet and PID pop-up fit).

### 2026-12-11 - virtual bench: Supply tab separate from the board's Power stage (web page only)
The Power stage tab mixed the bench supply and the board. Now: Supply tab = power source (lab supply / battery /
custom), source voltage, source resistance, current it can absorb, current limit (the Supply card + / - set the same
values); Power stage tab = the board only (firmware supply voltage, bus capacitance, R_ds_on, firmware align voltage,
firmware current bandwidth, diode drop). Phone: the Supply gear opens the Supply tab only, the Board gear Power stage,
PWM and Current sense. A board change still resets the supply to the board's nominal voltage. No model change.
Open point (not changed): on R_ds_on boards the model has two values for the same resistance (R_ds_on 5 mOhm for the
conduction drop, sense resistance 8 mOhm for the current reading). page_test 53/53.

## 2026-12-11 - Model: one R_ds_on on the R_ds_on boards (model, no board)
On the GD32F130 and F103 boards the current is read across the low side MOSFETs, but the model had two values for
that resistance: rds 5 mOhm (conduction drop, a default never measured) and the sense resistance 8 mOhm (CS_SHUNT of
the board files, "R_ds_on of the low side MOSFETs"). New cfg key rds_sense (simfw.cpp, SIM_RDS_SENSE): 1 on the
GD32F130 / simulated / F103 profiles, the model's rds = CS_SHUNT (8 mOhm); 0 on the ESC1 (shunts: rds is its own
value). The page shows one slider "Sense resistance = R_ds_on" (Current sense) on those boards and hides R_ds_on in
Power stage; ESC1 keeps both. charac_check.py truth R + rds 0.488 Ohm (was 0.485).
Re-run with the same commands as 2026-12-10 (loop_jit 0.01), old binaries kept for a same-seed comparison:
- obs_floor.py, simfw (51 cases) and simfw_shape (3 cases): observer floor unchanged on all 54 rows; angle errors move
  by 0-1 deg el. above the floor, a few degrees at 0.5 rad/s (below the floor, where they are random).
- dt_shape.py: one cell changes (physical i0 0.09, 2 rad/s 0.3 Nm: THD 1 % -> 2 %), all others identical.
- CI smoke test (examples/smoke.txt): same three safety cuts. page_test 54/54 (new: R_ds_on display per board).
Conclusions of the dead-time and observer studies unchanged.
CI page test failed once after this change (sensorless: M5 -> 4.46 rad/s), not caused by it: native same-seed runs
give 4.96-4.98 rad/s with either R_ds_on. Cause: since the torque start (2026-12-11), MC1 M5 switches from torque to
velocity and the speed dips for ~1 s (page, sensorless GD32: 4.1-4.7 rad/s mean over that second, then 5.00); the
check averaged from the command. page_test now waits 1 s before measuring; 3 local runs 54/54.

### 2026-12-11 - virtual bench: "Read across the MOSFETs" checkbox in Current sense
rds_sense is now a checkbox of the Current sense tab (firmware setting, new start-up). Checked (GD32F130, F103
presets): the current is read across the low side MOSFETs, the firmware's sense resistance is the R_ds_on of the Power
stage tab (8 mOhm, SIM_RDS), no shunt slider. Unchecked (ESC1 preset, R_ds_on 5 mOhm): the shunt slider. Simulated
board: sim_cs_shunt = rds when checked. Board-file builds (Python studies) unchanged: rds = CS_SHUNT. "Offsets, driver
on" is a checkbox too. page_test 54/54 (ESC1 / GD32 states, unchecking shows the shunt).

### 2026-12-11 - virtual bench: phone without the panel bar
The Control / Firmware / Hardware / Console bar is gone on phones: Hardware was fully covered by the gears (Supply,
Board, Motor, Sensor sheets); Firmware by Limits (Device) and the PID pop-up, which now also shows D and Ramp on a
phone (second group) and the motion downsample when the velocity loop runs (computer too); Control held Sensor zero
(now in the sensor sheet) and Zero target (= the stop button outside angle mode). The console opens in a sheet (">_" in
the motor card row; the sound button is an icon on phones). About 60 px more height for the motor view.
page_test 57/57 (new: no bar or panes, each sheet fits, Sensor zero and the command line in their sheets, a command
sent from the console sheet, PID pop-up with 5 columns in two groups).

### 2026-12-11 - virtual bench: firmware output under the motor view on phones (trial)
The free space under the motor view shows the last lines of the firmware output (read only) and a "Command…" button
that opens the console sheet with the keyboard on the command line. Its height fills the screen exactly (page without
scroll); under 100 px free (short screens) it is hidden and the ">_" button comes back. iPhone 13: about 150 px,
iPhone SE: shown; 360 x 560: hidden. Known: at 320 px wide (iPhone SE) the supply line, the target bar and the view row
already overflowed before this change. page_test 57/57 (new: bottom console shown with text, page fits, tap opens
the console).

## 2026-12-11 · virtual bench: phase A current in the graph (page)
- web/index.html: new graph signals "Ia" (measured, CH.mia) and "true Ia" (model, CH.ia); the list shows their RMS over 0.1 s (mean of a sine is 0). page_test 57/57.
- Seen with it (hallraw build, gd32 + wheel presets, velocity 5 rad/s, load 0.3 N·m): HallSensor alone gives a stepped phase current with a spike at each hall edge; after ME0, ST0, ME1 (SmoothingSensor) no steps or spikes, not a perfect sine. Speed ripple ~±0.6 rad/s in both.
- Note: ST (sensor switch) is refused while the motor is enabled ("Disable the motor first (ME0)").
- Torque mode 0.3 A, no load: true Cq ~0.26 A (HallSensor) vs ~0.28-0.29 A (SmoothingSensor), speed ~3 vs ~8 rad/s (dry friction 0.12 N·m takes most of the torque). The mean cos over ±30 deg explains ~4.5 % only: rest not explained yet.

## 2026-12-11 · virtual bench: half-bridge view (page + model)
- benchsim/plant: scope capture of one whole PWM period on request (scope_req → scope_ready: per sub-step time, node voltages, phase currents, switch states; duties, dead time, bus voltage, ADC instants). Read only: no change of the model state or results. simfw: sim_scope_req / sim_scope (web API), build_web.sh exports them.
- web/index.html: view "Half-bridges" (phone: "PWM"): the 3 legs at a cursor instant (MOSFET on, body diode, node swing, phase current) and the period (gates H / L, dead time shaded, node voltage, ADC instant); the cursor sweeps the period in 6 s; the latest period is redrawn each frame (triggered scope).
- Seen (gd32 + wheel, velocity 5 rad/s, load 0.3 N·m): dead time 1.58 µs (0.83 set + 0.75 switching delay); phase at -0.78 A: node rises at the start of the dead time (upper diode) and stays high to the end of the next one; phase at +0.83 A: the opposite (lower diode); a phase near 0 A swings slowly (node capacitance).
- page_test: 59/59 (new: half-bridge view check, phone view hb fits; phone view buttons padding 6 px for the 4th view).
- Half-bridge view, follow-up: the period is renewed twice a second (was every frame) and a Freeze / Live button keeps it while the simulation runs on. page_test 60/60 (new: Freeze keeps, Live renews).
- Half-bridge view, current path: the left part is now a full schematic (bus, 3 legs with body diodes, star-connected motor) and the path of the current at the cursor instant (moving dashes, width ∝ current): legs, windings, rail segments, bus. State line: I bus and zero vector (freewheeling) / active vector (from or back to the bus) / dead time, with the legs on a diode or in a node swing. Derived from the scope states and phase currents (no new model data). Seen at 5 rad/s, 0.3 N·m: high sides and low sides freewheeling (phase A conducting backwards in its low MOSFET), active vector with 0.72 A from the bus, phase B near 0 A in a node swing. page_test 60/60.

## 2026-12-11 · video take (page + local foc-dt web build): dead-time compensation in voltage mode
- Local web build of sim-hall with foc-dt d0f4aa38 (not published; served in place of the dev build by the recording script). gd32 + wheel presets, SmoothingSensor (ST0), MT0 MC0 1 V, no load.
- Without compensation 0.60 rad/s; DC1.5 calibration 0.48-0.56 V (3 runs: 0.4813, 0.5242, 0.5638; R est. ~0.62 Ohm); with it, same 1 V: 2.37-2.67 rad/s.
- Current mode (MC1 5 rad/s, load 0.3 N·m) in the page: phase current RMS 0.68 vs 0.70 A, only the zero crossings slightly rounder (consistent with the earlier bench: current mode gain is a few % of THD; the PI output |u| dropped 1.51 -> 0.83 V on the GD32 bench with D0.605).
- Half-bridge view: the legs in dead time (diode, node swing) on a second state line (overlapped the legend). page_test 60/60. Video take 2: 0.61 -> 2.62 rad/s at 1 V, calibration 0.550 V.

## 2026-12-12 · native sim: hall interrupts vs polling (SP command)
- bench.cpp: SP1 HallSensor polled (use_interrupt 0, the attached interrupts ignored), SP0 interrupts (default). Sim build simfw_sim-hall_dev (foc-dev ae7b3add, drv-dev 1f67e02), gd32 + wheel presets (hall errors), loop ~217 µs, velocity mode, load 0.1 N·m, 2 s traces. Tool: test_native/benchfw/hall_poll.py.

| sensor | mode | w | angle err mean / rms / max [deg el] | vel err rms LPF / raw [rad/s] | true w sd |
|---|---|---|---|---|---|
| HallSensor | int / poll | 5 | 1.3 / 17.6 / 36.3 — 1.3 / 17.6 / 36.4 | 0.55 / 0.65 — 0.56 / 0.65 | 0.39 — 0.39 |
| HallSensor | int / poll | 10 | 0.3 / 17.6 / 35.5 — 0.4 / 17.6 / 35.4 | 0.44 / 0.70 — 0.45 / 0.71 | 0.17 — 0.17 |
| HallSensor | int / poll | 20 | -1.4 / 17.7 / 36.3 — -1.5 / 17.7 / 36.2 | 0.48 / 1.14 — 0.50 / 1.23 | 0.10 — 0.11 |
| Smoothing | int / poll | 5 | 1.5 / 5.7 / 15.0 — 1.0 / 5.6 / 15.5 | 0.55 / 0.68 — 0.55 / 0.68 | 0.41 — 0.41 |
| Smoothing | int / poll | 10 | 0.5 / 4.3 / 9.7 — -0.4 / 4.4 / 11.1 | 0.45 / 0.71 — 0.46 / 0.72 | 0.18 — 0.19 |
| Smoothing | int / poll | 20 | -1.4 / 4.0 / 8.9 — -3.1 / 5.0 / 12.8 | 0.49 / 1.18 — 0.53 / 1.26 | 0.11 — 0.12 |

- HallSensor alone: same angle in both modes (the FOC angle changes at the next loopFOC either way). Polling only moves the edge time stamps: raw velocity noise +0.46 rad/s rms at 20 rad/s (expected: loop / sqrt(6) = 89 µs on a 3.5 ms sector, 2.5 %), the velocity LPF hides most of it.
- SmoothingSensor: the extrapolation starts from the stamp, late by up to one loop when polled: mean angle -1.7 deg el at 20 rad/s (expected w_el * loop / 2 = 1.9 deg), max 8.9 -> 12.8 deg.
- Speed ripple (true w sd 0.39 rad/s at 5 rad/s) the same in both modes: not from the edge timing. Effects scale with the loop time (F103 431 µs: x2) and the speed (max ~25 rad/s at 26 V).
- Same comparison with the page's ESC1 preset (`hall_poll.py esc1`: 12 V, model loop 60 µs, not measured; hub motor with the same hall errors; 15 rad/s max tested at 12 V). No difference beyond noise: HallSensor raw velocity error 1.01 -> 1.02 rad/s rms at 15 rad/s; SmoothingSensor mean angle 1.6 -> 1.2 deg el (expected w_el x loop / 2 = 0.4 deg), max 9.8 -> 10.0 deg; true w sd identical. The polling cost scales with the loop time: ~4x smaller than on the GD32 (217 µs). Hall on the real ESC1 not tested (no halls wired in board_esc1.h).

## 2026-12-12 · web page: Halls signal in the graph
- New graph signal "Halls" (hall builds only): the code read by the firmware (dbg.hall) as 3 logic lanes A / B / C in a strip under the curves (own scale, not in the autoscale), value "5 (101)" in the list. Page check: the code is 1..6 and changes; encoder has no Halls signal. page_test 62/62.
- Seen at 10 rad/s (GD32 + wheel, torque 0.6 A, HallSensor with smoothing): the speed dips line up with the hall edges (6 per electrical period).

## 2026-12-12 · #56 `_atan2(0, 0)` = NaN: host reproduction in the motor loop (no board)
- test_native/nan56 (nan_test.cpp): BLDCMotor + Sensor + filters + PID from simplefoc/Arduino-FOC dev ae7b3add, LinearHall and MXLEMMINGObserverSensor from simplefoc/Arduino-FOC-drivers dev 1f67e02; dummy driver (12 V) and current sense, 1 kHz, voltage limit 2 V, alignment skipped (direction and zero set).
- `_atan2(±0, ±0)` = NaN (atan2f: 0 / π). 1e-30 and denormals are fine.
- LinearHall, `init(cA, cB)` with centres = readings (a = b = 0): shaft angle and electrical angle NaN while the signals do not change.
  - Velocity mode: recovers at the first change. `Sensor::getVelocity` hides the NaN (`fabsf(NaN) > 1e-8` is false → velocity 0), so the velocity PID only sees a wrong error of 2 rad/s.
  - **Angle mode: stays NaN for good** (Uq, PID integral and phase voltages NaN after 1 s of valid signals). `LPF_angle` with Tf = 0 keeps the NaN (0 · NaN), and the PID integral too.
- LinearHall `init(motor)` with a rotor that does not move: amplitude_ratio = 0/0 = NaN. **This is a separate bug, not fixed by `_atan2`**: velocity stays 0 and the angle is wrong for good (seen 2 s). Fix tested: give up when max = min (linearhall_init_guard.patch). Velocity is then right (1.00 rad/s).
- MXLEMMING: `initFOC` calls `sensor->update()` with U = 0 (motor not driven yet). With I = 0.0f exactly, flux = 0 → angle_track NaN for good: the electrical angle stays NaN after 1 s of U and I ≠ 0, so no torque. With I ≠ 0 (0.01 A) no NaN. Side observation: velocity spike of 104 rad/s at the first loop (initial observer angle π).
- Fix `if (abs_x == 0 && abs_y == 0) return 0` (atan2_fix.cpp, strong definition over the weak `_atan2`): all NaN cases gone except LinearHall init(motor). Angle mode follows, and MXLEMMING tracks the same angle as the I ≠ 0 case (angle_track 64.93 vs 64.92).
- Not checked: the phase voltages with a NaN angle. On the PC, Ua = 6 V (centre) with Uq ≠ 0; on the MCU, `_sin(NaN)` converts NaN to unsigned (UB, x86 and ARM differ). Still to do with a board: the cost of the fix in cycles, and the output with a NaN angle.

## 2026-12-12 · #67 preparation (no board): XN command, adc_noise.py, lowspeed_campaign.py T2 / T5
- bench.cpp `XN<pre>,<smp>` (STM32F1 builds only, motor disabled): RCC ADCPRE (/2, /4, /6, /8) and the sample time of the injected channels of ADC1 / ADC2, read from JSQR. `XN` alone prints the clock and the sample time of each channel. Offsets are not re-calibrated. Cloud build run 48986290613 (perf_dev_f103, dt_f103, gd32f130, esc1): success. Not run on a board yet.
- tools/adc_noise.py ⚡ (0 V): for each divider × sample time, the motor is enabled at 0 V in open loop (as offset_drift.py --mode zero), and the tool reads ia / ib from dbg for --avg s. It prints the mean (offset shift) and the noise (mean of the per-pass standard deviations). The order alternates between passes, and the initial XN is restored at the end. Default /2, /6 × 1.5, 7.5, 28.5, 71.5 cycles, 4 passes (~2.5 min). It prints the time of the 2 conversions: /6, 71.5 cycles = 15.8 µs.
- tools/lowspeed_campaign.py: configurations `T2 table SV2` / `T5 table SV5` (ST1, measured table), selected with `--configs T2,T5` (not in the default list). `--dt` / `--pi` now build on the first `--configs` entry (default C0, names unchanged: "C0 dt 0 th 0.2").
- Checked on the virtual bench (simfw_f103_combo, serve mode, 1 pass, ±1 rad/s 6 s): T2 true v 0.82 / 0.80, stalls 5 / 4, cv 102 / 104 %; T5 0.91 / 0.86, stalls 1 / 3, cv 41 / 63 %. T5 + dt 0.38: PI 0.2/0.3 cv 29 %, 0 stalls; PI 0.4/1 cv 69 %, 7 stalls (single short runs, protocol check only).

## 2026-12-12: #56 _atan2 fixes and NaN angle on the F103 (nan56_f103, 3.3 V only)
Board 6427 (STM32F103RC, ST-Link 5800...), bus off (PC2 1.8 V). Env `nan56_f103` (d04e5b1, cloud 48989447707),
SimpleFOC dev ae7b3add. No peripheral: the 6PWM duty write is wrapped (copy of its computation, ARR + 1 = 2000).

| `_atan2` (64 MHz, soft float, IRQ off) | min | mean | (0, 0) |
|---|---|---|---|
| dev | 929 | 1337 | 1041 (NaN) |
| fix A: early return | 1016 (+87) | 1419 (+82) | 201 |
| fix B: + FLT_MIN in the denominator | 965 (+36) | 1370 (+33) | 972 |

- 200 000 inputs (normal, tiny, subnormal, zero, infinity): A identical to dev bit for bit everywhere dev is not
  NaN; B differs on 6066 inputs, up to 0.74 rad, all with subnormal magnitudes (max + FLT_MIN changes the ratio).
  (0, 0) and (-0, -0): dev NaN, A and B 0. dev gave NaN on 3190 inputs (the (+-0, +-0) cases), A and B none.
- The cost of A is the two soft-float compares (no FPU on F1); on FPU targets it should be a few cycles.
- NaN electrical angle on the target: `_sin(NaN)` = `_cos(NaN)` = 0 (the float -> unsigned conversion of NaN gives 0
  in libgcc, also `(uint32_t)(NaN*2000)` = 0), `_normalizeAngle(NaN)` = NaN. setPhaseVoltage(Uq 1, NaN): Ua = Ub = Uc =
  13 V (centre of 26 V) with SinePWM and SpaceVectorPWM, duty 0.5, 1000 / 2000 counts: zero vector, same as on the
  PC. Reference angle 1.0: 935 / 1068 / 996.

## 2026-12-12: #42 stm32duino core before / after PR 3117 on the F103 (3.3 V only)
Board 6427, bus off (PC2 ~5.8 V artefact without bus). `core_before_f103` (cloud 46156882257, core 77b4c91) then
`core_pr3117_f103_u` (cloud 46157093440, core 0bac153 + `-Wl,-u,_write`). Motor disabled. regview snapshots
`core42_*` (C:\Dev\regview\snapshots), command replies in data/2026-12-12/core42_*.txt.
- Flash: 94 208 -> 90 112 bytes programmed (pages).
- Registers: RCC, every GPIO, TIM1, ADC1/2/3 identical (ADCPRE still /2 with both cores, #64). Only difference:
  NVIC TIM1_UP (25) and TIM1_CC (27) enabled with priority 0xE0 by the old core (HardwareTimer MSP), not by the PR
  core. TIM1 DIER = 0 in both: no interrupt fires, no effect on this firmware.
- Currents at rest (JDR2 2405 / 2404), Vbus 5.83 / 5.71 V (artefact), safety state identical.
- Loop (XP, motor disabled, not representative of a running motor): TOTAL 143.6 / 142.8 us, loopFOC 39.9 / 39.8.

## 2026-12-12: #64 ADC clock /6 in the F103 bench builds (3.3 V only)
`lib/testbench/src/clock_f103_adc.c` (commit "F103 bench builds: ADC clock PCLK2/6"), cloud 48990417675: perf_dev_f103,
dt_f103, perf_gd32f103_108, gd32f130, esc1 build. Map: SystemClock_Config from testbench in perf_dev_f103 and from
clock_gd32f103.c in perf_gd32f103_108. Board 6427, bus off, perf_dev_f103 flashed:
- RCC_CFGR 0x0038840A: 64 MHz, ADCPRE /6; `XN`: ADC clock 10.67 MHz, ch15 / ch14 1.5 cycles.
- Regular conversions still work: `X` Vbus 2.12 V (3.3 V artefact), 287 reads, 0 errors.
- JDR at rest (motor disabled, SWD, 4000 reads): 2402.9 / 2402.8, std 0.98 / 1.72 LSB.
- XP (motor disabled): loopFOC 42.6 us, TOTAL 103.1 us. Not compared with a BENCH_F103_ADC_RESET build of the same
  commit yet (the 28/11 firmwares are older code).
Results measured with ADC at 32 MHz before this date: compare with -D BENCH_F103_ADC_RESET.

## 2026-12-12: #64 loop time, ADC 10.7 MHz vs 32 MHz (3.3 V only)
Same commit, cloud 48991224755: `perf_dev_f103` (ADC /6) and `perf_dev_f103_adc32` (`-D BENCH_F103_ADC_RESET`, /2),
board 6427, bus off, motor disabled, XP, 2 passes each alternated:
- Every part identical (observer 2.9, loopFOC 42.6, move 10.7, debug 38.9 us avg) and TOTAL avg 102.5-102.7 us.
- **TOTAL max: 204 us at 10.7 MHz vs 148 us at 32 MHz**, repeatable; no profiled part shows it, so it is in the
  unprofiled run time Vbus read (`readVbusRuntime`, `_readRegularADCVoltage` every 20 ms). That read costs
  ~100 us instead of ~46 us: one longer loop every 20 ms. Sample time of that regular read not checked.

## 2026-12-13: #61 / #62 6PWM low sides after init and per PhaseState (3.3 V only)
Board 6427, bus off (PC2 1.8 V, firmware Vbus 1.8 V), cloud 49125045583, tools/phase_sw61.py (200 IDR samples per
pin, timer registers), raw output data/2026-12-13/sw61.txt and init62.txt. dev ae7b3ad, b61 = f2c232e (#61),
b62 = 44dc402 (#61 + #62). Low side "on" = level 0 with active low (board), 1 with active high (_hi envs).

Software 6PWM (sw61_*, PA8/PA9, PC6/PC7, PB8/PB9; PC6/PC7 ended on TIM3 remapped, TIM8 unused), % high of the low pin:
| step | dev act. low | b61 | b62 | dev act. high | b62 act. high |
|---|---|---|---|---|---|
| after init | 0 (ON) | 0 (ON) | 100 (off) | 100 (ON) | 0 (off) |
| OFF | 0 (ON) | 100 (off) | 100 (off) | 100 (ON) | 0 (off) |
| HI 0.3 (high 30 %) | 0 (ON: overlap) | 100 (off) | 100 (off) | 100 (ON: overlap) | 0 (off) |
- ON 0.3 / LO 0.3 / ON 1.0 / ON 0.0: registers identical to dev in every build (bit for bit).

Hardware 6PWM (init62_*, board pins PA10/PB15, PA9/PB14, PA8/PB13), after init:
- dev: CCER 0x0DDD (active low) / 0x0555 (active high), CCR 0, MOE 1: low sides ON in BOTH polarities.
- b62: CCER 0x0888 / 0x0000: low sides off in both polarities. Every later step identical to dev.
- So #62 also hits active high boards (the issue said otherwise).
Not done: GD32F103 (CCR > ARR, no board), pinMode window timing (option B dropped by the owner),
power test of #62 (wheel turned by hand after init, owner present).
- 2026-12-13, b62 = d6dafef (44dc402 + update event after the software low side off compare, review finding): same results after init / OFF / HI in the 4 builds (data/2026-12-13/b62_d6dafef.txt). The single-timer / no-master path the update event is for cannot happen with software 6PWM on the F103 (3 phases need 6 channels on several timers): not tested.

## 2026-12-06 - Phoque2 env, step 1 firmware (build only)
- Phoque2 (STM32G431CB + DRV8323RS) for the 5065 mount (PR #1). Env `phoque2`, docs/phoque2.md. Not run on a board.
- ststm32 20.1.0, core Moddingear/Arduino_Core_STM32 309332a (3.0.1-dev, variant_PHOQUE2), gcc 12.3.1,
  Moddingear/Arduino-FOC e40c42d, Moddingear/Arduino-FOC-drivers d559eb3. Cloud 47678438174 / 47678763147 (with esc1).
- RAM 5548 B (16.9 %), flash 69004 B (52.6 %). The global build_src_filter now excludes src/phoque2: esc1 still builds.


## 2026-12-13: #67 steps 3-4, current sense offset drift and noise at 0 V under 26 V (F103 6427)
Board 6427 (STM32F103RC, ST-Link 5800...), `perf_dev_f103` (cloud 48990417675, testbench 9f3b589, ADC /6), main supply on
(board reads Vbus 23.6 V), owner present. Supply current (owner, bench supply): 65 mA motor disabled, 116 mA enabled at 0 V.
Data: `data/2026-12-13/offset_drift_both.csv`, `adc_noise.csv` (+ .log).
- `offset_drift.py --mode both`, 15 min, started ~2 min after power-on (not a true cold start: the first minutes are missing).
  Zero mode (motor enabled at 0 V, real current 0), offsets after the start-up calibration: ia -0.027 / ib -0.036 A at
  t = 12 s, -0.036 / -0.041 at 70 s, then -0.05 to -0.06 A from ~5 min to 15 min (change -0.03 / -0.015 A). Off mode
  (MOSFETs off, ~-9 / -17 A, meaningless level): moves ~0.2 A on ia, ~0.03 on ib.
- `adc_noise.py` (/2 and /6 x 1.5 / 7.5 / 28.5 / 71.5 cycles, 4 passes, motor at 0 V, offsets calibrated at /6 1.5):

  | setting | mean ia | mean ib | sd ia | sd ib [mA] |
  |---|---|---|---|---|
  | /2 1.5 | -0.114 | +0.046 | 80.5 | 84.4 |
  | /2 7.5 | -0.084 | +0.102 | 82.9 | 78.4 |
  | /2 28.5 | -0.128 | +0.028 | 86.4 | 82.1 |
  | /2 71.5 | -0.140 | +0.019 | 86.1 | 86.2 |
  | /6 1.5 | -0.061 | -0.054 | 93.1 | 76.9 |
  | /6 7.5 | -0.103 | -0.118 | 95.6 | 81.7 |
  | /6 28.5 | -0.128 | -0.140 | 94.5 | 86.2 |
  | /6 71.5 | -0.122 | -0.123 | 93.5 | 83.4 |

- Pure noise at 0 V: sd 77-96 mA (~2 LSB), half of the 0.18 A used in the virtual bench model (measured while turning).
  Neither the ADC clock nor the sample time lowers it (/6 a bit higher on ia, 93 vs 83 mA). The settings shift the
  offsets by up to 0.16 A (ib, /2 vs /6): any change of clock or sample time needs a new offset calibration.
- ADC2 injected is off in this firmware: both phases on ADC1 (ch15, ch14).

## 2026-12-13: #67 virtual bench, F103 sense noise refitted on the 0 V measurement (no board)
Builds (native, test_native/benchfw): simfw_f103_combo (d0f4aa3 + b691018), _dt (d0f4aa3), -dev_dev (ae7b3ad),
-dev_decay (b691018), drivers 1f67e02.
- adc_noise.py protocol on the model (0 V open loop, dbg ia / ib, 4 s, 2 seeds): noise 0.18 -> sd 0.180-0.182 A,
  0.085 -> 0.086-0.087 A (board 6427, entry above: 77-96 mA). **F103 profile: SIM_NOISE 0.18 -> 0.085.**
- lowspeed_compare.py (17 bench rows), error score: noise 0.18 26.6, 0.13 44.0, **0.085 62.9**; 0.085 + cog 0.03 /
  0.06 / 0.1 Nm 58.1 / 58.0 / 65.7, + h5 0.03-0.06 h7 0.02 73-78. The score rises through iq sd: running iq sd
  0.07-0.10 A in the model vs 0.15-0.17 on the board (soft PI, comp, combo +-1 / +-2), and fewer stalls (combo soft
  +1 / -1: 1.0 / 0.0, board 3.9 / 6.0; 0.18: 6.0 / 0.3). **The 0.18 A held a running-only part (~0.13 A of iq sd)
  that the model does not contain** (not cogging, not back-EMF harmonics). Measurement or real current: unknown;
  the board can tell (iq sd turning vs at 0 V, xa_learn.py --zero, below). `noise=0.18` reproduces the earlier fit.
- XA20,1 learning (2 rad/s, 3 x 22 s, comp 0.38 V, ST1 SV5), noise 0.085, shift found vs model offsets:
  -0.03 / -0.03: +0.024..+0.030 / +0.027..+0.028 (soft PI, 2 seeds), +0.022 / +0.028 (PI 0.4 / 1), +0.023 / +0.028
  (soft, 1 rad/s); +0.04 / -0.02: -0.050 / +0.019; -0.06 / -0.05: +0.057 / +0.052; 0 / 0: -0.007 / -0.001.
  PI 0.4 / 1 at 1 rad/s still diverges (b -0.090). **Same as with 0.18: XA source 1 conclusions unchanged.**
- +-1 rad/s, soft PI, comp 0.38, 5 passes, stalls +1 / -1 (cv): offsets -0.03 SV2 0.8 / 0.2 (45 / 47 %), SV5 0 / 0
  (25 / 27 %) [0.18: SV2 2.4 / 2.6, SV5 0.6 / 0.4]; offsets 0 (= learned) SV2 0 / 0 (16 / 13 %), SV5 0 / 0 (11 / 9 %).
- True speed at +-1 rad/s, offsets 0, SV5, 8 s, 3 seeds, sd (min): noise 0.18 100 Hz 0.11-0.14 (0.46-0.69), 50 Hz
  0.09-0.12 (0.59-0.70); **0.085 100 Hz 0.066-0.086 (0.71-0.80), 50 Hz 0.053-0.077 (0.78-0.84)**; noise 0: 0.057-0.064
  / 0.049-0.059. With the measured noise the current PI at 50 Hz gains ~10 % instead of ~25 %, close to the
  noise-free floor: the 50 Hz recommendation only holds if the running-only part is a measurement error (#67 step 7).
- New tools/xa_learn.py ⚡ (#67 step 5): the learning sequence in runs under the 30 s timeout, aborts on fault,
  |iq| > 1.5 A or overspeed, prints iq / velocity sd and the shift per run, `--zero` reads the 0 V noise first.
  Checked on simfw_f103_combo serve (noise 0.085, 2 x 15 s): 0 V sd 84 / 87 mA, iq sd 0.064 A turning, shift found.

## 2026-12-13: #67 step 5, xa_learn.py on the F103 6427 under 26 V
Env dt_f103 (cloud build 49158199973, foc-testbench a7c17e0; SimpleFOC candas-agent d0f4aa3, drivers 1f67e02),
tool 104a062. Vbus read 23.4-23.7 V, owner at the bench, free wheel.
- First 2 attempts aborted at |iq| 5.9 A at the first ME1: hall signals not reaching the MCU (count stuck at 2 with the
  wheel turned by hand; a phase wire was also off). After the owner reseated the connectors: 572 edges in 20 s by hand,
  sequence 1-5-4-6-2-3 (reverse of the table order 6-4-5-1-3-2: consistent). A third attempt aborted at the 0 V part
  on dbg iq -4.06 A: stale value in open loop (tool fixed in 104a062). ia / ib with the motor disabled read ~-11.4 A
  (open MOSFETs, normal on this board); enabled at 0 V: -0.04 / -0.04 A mean, sd 93 / 85 mA.
- `--zero` (2 rad/s, PI 0.2/0.3/0.01, comp 0.38 V, ST1 SV5, XA20,1, 3 x 22 s): **0 V noise sd ia 91 mA, ib 76 mA**
  (n 779). Runs: iq +0.533 / +0.533 / +0.528 A, **iq sd 0.094 / 0.093 / 0.088 A**, velocity 2.01 / 2.00 / 2.02 (sd
  0.34 / 0.31 / 0.27); shift a +0.002 / -0.005 / +0.037, **b +0.084 / +0.100 / +0.100 (at OFFTRACK_MAX_A 0.1)**.
- `--pi 0.4/1/0.01` (from a +0.037 b +0.100): iq +0.530 / +0.529 / +0.531, iq sd 0.121 / 0.114 / 0.120 A, velocity
  2.00 (sd 0.28 / 0.25 / 0.26); shift a +0.037 / +0.037 / +0.080, b +0.100 (clamped). This pass: a +0.043, b 0.
- Running iq sd 0.09 A (soft PI) vs 0.15-0.17 A in earlier campaigns, model 0.07 A. b hits the 0.1 A clamp: true b
  error possibly larger; a moves in the last run of both passes (+0.04): to check before trusting the value.

## 2026-12-13: #67 hall table of the F103 6427 (hall_calib.py, 26 V)
Env dt_f103 (cloud 49158199973, a7c17e0), tool 07824d3, defaults (1.5 A, 4 electrical turns, 6 s/turn), owner at the
bench. 23 fwd / 22 bwd transitions, halls A B C toggle, no fault. CSV data/2026-12-13/hall_calib_6427.csv.
- Measured (lower edge / width, index = state 1..6):
  `{0, 204.9f, 333.1f, 271.0f, 87.6f, 143.0f, 30.5f, 0}` / `{0, 66.1f, 57.4f, 62.1f, 55.3f, 61.9f, 57.1f, 0}`.
- vs BENCH_HALL_TABLE_* (20/11, previous bench and motor: the owner has mounted a different bench since): lower edge -3.9 / +10.2 / +4.7 / -5.2 / -7.3 / +3.6 deg el
  (states 1..6), width +8.6 / -6.6 / +5.5 / -2.2 / +3.4 / -8.8. Ideal grid offset 28.4 deg (was 28), max edge error
  vs grid 5.4 deg. Edge 1-3 forward spread 14 deg (others <= 5).

## 2026-12-13: #67 step 5 again with the hall table of the 6427 (dt_f103_6427)
Env dt_f103_6427 (cloud 49161368766, 940d6ba: dt_f103 + table measured above), tool 104a062, owner at the bench.
- `--zero`: 0 V noise sd ia 90 mA, ib 74 mA (n 740). Runs: iq +0.534 / +0.532 / +0.534 A, **iq sd 0.088 / 0.089 /
  0.090 A**, velocity 2.00 / 2.02 / 2.01 (sd 0.23 / 0.24 / 0.24, was 0.27-0.34 with the old table); shift a -0.002 /
  -0.009 / +0.009, b -0.011 / +0.003 / -0.002. **Shift after: a +0.009 b -0.002: no clamp, near 0** (not the
  +0.04 / +0.04 expected from the 0 V mean).
- `--pi 0.4/1/0.01` (from a +0.009 b -0.002): **aborted in run 1**, phase current 1.61 A > 1.5 A: ia 0.53, ib -1.61,
  iq 1.55, velocity -4.23 rad/s (target +2), hall 1, hall_count -1824, loop_us 610, no fault. ME0 by the tool.
  Not rerun. The old table pass at PI 0.4/1 had run (iq sd 0.12).
- `--pi 0.4/1/0.01` rerun once (owner's go): **aborted again in run 1**, |iq| 1.63 A: velocity -3.88 rad/s, uq 0.34 V,
  hall 2, hall_count -1820 (-1824 at the previous abort: the wheel barely moved), loop_us 615, no fault. The negative
  velocity looks like an SV5 estimate at start-up, not real motion; the PI 0.4 / 1 winds iq up on it. To check on the
  virtual bench (SV5 start-up from rest with the 6427 table) before any rerun.

## 2026-12-13: #68 virtual bench F103: hall edges of the 6427 motor, tools checked on the model (no board)
simfw_f103 with BENCH_BOARD_6427, libraries of dt_f103 (Arduino-FOC d0f4aa3, drivers 1f67e02).
- **SIM_HALL_ERR** from the 6427 table (hall_calib_6427.csv): the direct conversion (-1.6, 2.1, 2.6, -5.4, -5.6, -3.4,
  10.1) run through `hall_calib.py` on the model gives edges 29.5 / 89.0 / 145.6 / 206.5 / 270.3 / 330.2 (board 30.5 /
  87.6 / 143.0 / 204.9 / 271.0 / 333.1): errors ~2x smaller, the open loop drag flattens them. One correction step
  (model err += board - model output) gives **-1.3, 3.1, 3.3, -8.0, -8.2, -5.5, 15.6**: hall_calib on the model then
  30.1 / 86.9 / 143.1 / 204.5 / 270.8 / 332.9, within 0.7 deg of the board. The old motor's values were a direct
  conversion (same flattening likely).
- **charac_run.py all on the model** (truth kv 17, R 0.48, J 0.004, tc 0.12 Nm, B 0.003): KV 15.93 (-6 %), Kt 0.519,
  R 0.524, tc 0.127, B 0.0039, breakaway 0.33 A, **J 0.0087 (2.2x the truth)**: the 4 -> 6.5 rad/s steps last only
  0.07-0.09 s with this J; the inertia routine is not usable for this wheel.
- **Coast-down on the model** (throwaway script: velocity 10 rad/s, ME0, board-time hall edges until stop, fit of
  J dw/dt = -tc - B w): stops in 0.24 s (20 edges); tc/J 27.9 / 32.6 / 27.1 / 32.5 (truth 30, +-10 %), B/J not
  separable (0.37-1.25, truth 0.75). With tc from the steady iq: J to ~10 %.
- `tools/coast_down.py` on the model (dt_f103 libraries, 6427 profile, `--tc 0.12`): 12 coasts from 10 rad/s
  (15 asked, the firmware VELOCITY_LIMIT holds 10.5): tc/J 29.3 / 30.7 (sd ~3), **J 0.00410 / 0.00391** (truth 0.004);
  with `--b 0.75`: J 0.00393 / 0.00412, sd of tc/J 0.1.

## 2026-12-13: #68 characterisation of the 6427 motor on the board (26 V)
Board F103 6427, env dt_f103_6427 (cloud build 49161368766, foc-testbench 940d6ba; already flashed, pyocd
"identical"), tools on 245fda6 + the fixes below. Vbus read 23.5-23.7 V, owner at the bench, free wheel, Imax 1.5 A,
heartbeat on, no board fault. Outputs in data/2026-12-13/ (charac_6427.json/.log, coast_6427*.json/.csv/.log, trace_6427_*).
- Tool fixes: `charac_run.py deadtime` sent MT0 before MC4: on the board (not the simulator) MT0 in a closed loop mode
  is forced back to foc_current, the static vector then ran current-regulated at MLC 1.5 A, never reached --imax and
  hit the 30 s run timeout (fault 1, first attempt). Fixed (MC4 first); checked: in voltage mode 0.5 V -> 0.6 A.
  `coast_down.py` now keeps the coasts done before an abort (first attempt: 7 coasts lost, abort at the -10 rad/s
  spin-up #4, mean phase current 2.17 A > 2.1 A, wheel overshoots to ~11 rad/s near the 4 V limit).
  `trace_run.py`: new `--elf`, `--imax` (MLC, was fixed 2 A) and heartbeat (XH1 + ping).
- **charac_run all**: R 0.124 Ohm, Ud 0.409 V, knee i0 0.247 A (DT 0.544 A); KV 16.89, Kt 0.490 Nm/A, zero error
  -0.5 deg el. (2.0900 -> MSE2.0986, not applied); friction iq +0.534 / 0.554 / 0.579 / 0.593 A at +2/4/6/8 rad/s,
  -0.528 / 0.553 / 0.578 / 0.587 A at -2/4/6/8 -> **tc 0.2511 Nm (0.513 A), B 0.00491 Nm s/rad**; breakaway nan
  (ramp did not resolve it); J 0.00939 (inertia routine, known biased for this wheel: ignored).
- **coast_down** `--tc 0.2511` (+-10 rad/s x 5, 20-26 edges, stop 0.25-0.30 s): tc/J forward 34.3 (sd 1.6), backward
  34.7 (sd 0.2) -> **J 0.00732 / 0.00725** (mean 0.00728); free B/J goes to ~0.01 except the first coast (0.85).
  `--b 0.674` (= B / J): tc/J 31.2 (sd 0.5) / 30.7 (sd 0.3) -> **J 0.00804 / 0.00817**, rms 0.2-0.4 deg.
- **trace_run** `--dt 0.409 --pi 0.2/0.3/0.01 --imax 1.5`, 20 s (stats after 2 s): +2: iq +0.532 sd 0.075, velocity sd
  0.16; -2: -0.528 / 0.077, 0.16; +5: +0.569 / 0.080, 0.08; -5: -0.566 / 0.082, 0.08 (548 / 549 / 1409 / 1409 edges).
  Friction against position: to analyse (edges files).

## 2026-12-13: #68 Vbus divider calibration of the F103 6427 board
Env dt_f103_6427 (cloud 49161368766, foc-testbench 940d6ba, BENCH_VBUS_RUNTIME_GAIN 29.3), motor disabled, owner's
multimeter on the board bus (0.1 V resolution). `X` "Vbus run time" read 3 times per point.

| Multimeter [V] | Board reads [V] | Mean | True / read |
|---|---|---|---|
| 18.0 | 15.98 / 16.19 / 15.98 | 16.05 | 1.121 |
| 22.0 | 19.92 / 19.95 / 19.92 | 19.93 | 1.104 |
| 26.0 | 23.49 / 23.44 / 23.63 | 23.52 | 1.105 |
| 30.1 | 27.36 / 27.55 / 27.36 | 27.42 | 1.098 |
| 36.1 | 33.02 / 32.98 / 32.98 | 32.99 | 1.094 |

- First 3 points: gain only k 1.108 (gain 32.5) or gain + offset 1.070 V_read + 0.77 V; they differ by ~0.5 V at
  36 V, so two points above 26 V were added (owner's idea; board rated 42 V, not gone there).
- 5 points, gain + offset: **V_true = 1.0706 V_read + 0.76 V (gain 31.37 + 0.76 V)**, residuals +0.05 / -0.10 /
  +0.06 / -0.02 / +0.01 V (meter resolution). Gain only (k 1.101, gain 32.2): residuals +0.34 ... -0.21 V, rejected. The 3.3 V-only reading of 2.1 V (bench.md) is a different artefact (no bus), not this offset.

## 2026-12-13: #68 virtual bench F103 refitted on the 6427 motor (no board)
Same tools on simfw_f103 (BENCH_BOARD_6427, libraries of dt_f103) as on the board this evening (ecf4b1e), parameters
adjusted until the outputs agree (3 steps). New F103 profile: R 0.109, kv 17.07, tsw 0.32 us, coss 8.6 nF, J 0.0072,
tc 0.248 Nm, B 0.0049, offsets -0.05 / -0.05 A, hall errors 0, 0.5, -0.4, -0.4, 0.3, 0.25, 0.05 (was R 0.48, kv 17,
tsw 0.5 us, coss 5 nF, J 0.004, tc 0.12, B 0.003, offsets -0.03, old motor's hall table).

| tool output | board | model |
|---|---|---|
| charac_run deadtime R / Ud / knee | 0.124 / 0.409 V / 0.247 A | 0.126 / 0.405 / 0.238 |
| charac_run fluxzero KV / Kt / zero error | 16.89 / 0.490 / -0.5 deg | 16.89 / 0.489 / -0.2 |
| charac_run friction tc / B | 0.2511 / 0.00491 | 0.2517 / 0.00475 |
| iq at +2 / 4 / 6 / 8 rad/s | 0.534 / 0.554 / 0.579 / 0.593 | 0.535 / 0.551 / 0.571 / 0.593 |
| coast_down tc/J fwd / bwd | 34.3 / 34.7 | 34.3 / 34.3 |
| edge_spacing at +2 rad/s (edges 0..5, deg) | -2.8 +2.6 +6.8 +3.0 -3.7 -5.9 | -3.0 +3.3 +7.0 +2.9 -3.7 -6.3 (offsets -0.05) |
| xa_learn --zero: iq / iq sd / velocity sd | 0.534 / 0.089 / 0.23 | 0.535 / 0.073 / 0.12 (offsets -0.04) |

- **Hall edges** (new `tools/edge_spacing.py`: board-time edges against a straight line over 13 edges): at +-5 rad/s
  the real edges are within 1 deg of the grid, same values in both directions. At +-2 rad/s the pattern grows to
  +-7 deg with the same shape: ~1/speed^2, a once-per-electrical-turn speed ripple of the wheel (~0.05 Nm), not hall
  placement. The model with ideal-ish edges and -0.05 A offsets reproduces it. **hall_calib.py's 6427 table (ST1)
  shows the same shape: it measures that ripple, not the halls**; the SIM_HALL_ERR fitted through hall_calib this
  morning (d60744f) is replaced.
- Per mechanical position: speed pk-pk 1.6-6 %, iq pk-pk 0.02-0.03 A (4 % of tc): no position-dependent friction
  worth modelling. Friction the same in both directions (iq within 0.006 A).
- Still not matched: speed and iq sd while turning (model 0.12 / 0.073, board 0.23 / 0.089 at 2 rad/s; the
  "running part" of #67); the firmware's PHASE_RESISTANCE 0.1664 vs the model's R (the simulated firmware uses R).
- **PI 0.4/1 abort (#67) replayed** (xa_learn `--zero` then `--pi 0.4/1/0.01`, ST1 SV5, as on the board): no abort
  on the model, iq 0.534, shifts -0.01 / -0.02. Still not reproduced.
- trace_run.py: the phase current check now only applies once enabled (the model reads the rail with the MOSFETs off).
- Web page: new motor preset "Hoverboard wheel (F103 bench, Dec. 2026)" (`wheel6427`: R, KV, J, friction, hall
  edges above), F103 board preset tsw 0.32 us, coss 8.6 nF, offsets -0.05; the `#f103` link opens it. page_test
  62/62 (wasm builds of the published page, unchanged). Artifact republished (version 1797199429-3c8b).

## 2026-12-13: #68 current sense gain of the 6427, first attempt (no current)
New `tools/static_vector.py` (static vector on phase A: MC4, MT0, D0, el. angle 3pi/2, DB ramped by 0.01 V up to
0.8 V until the firmware ia reaches each target; heartbeat on). Owner at the bench, 26 V, free wheel, meter (10 A DC)
in series on phase G. Result: **no current** up to 0.8 V on all 3 plateaus (ia / ib -0.05 A = offsets, el. angle
-1.571 rad as expected): phase A open through the meter (fuse / jack?). To redo. Log data/2026-12-13/static_vector_6427.log.
- Retries (owner present, go each time; ME0 after each, no fault): meter removed, same 0 A, wheel still. Tool fix:
  MC4 before MT0 (as charac_run); `--phase b|c` for a wiring check. During an A plateau: enabled 1, motor_status 4,
  voltage.q 0.3-0.5 V, electrical angle -1.571, but **motor.Ualpha = Ubeta = 0**, Ua = Ub = Uc = 12.35 V (center,
  driver limit 24.7 / supply 26), TIM1 CCER 0xddd, MOE 1, CCR1-3 949/949/949: the vector never reaches the PWM.
  Software, not wiring; same firmware ran charac_run's static vector earlier this evening (board restarted since).
  Next: compare with ol_run.py (known tool), then find why setPhaseVoltage gets no vector. Logs data/2026-12-13/static_vector_6427_[b-h].log.
- **Static vector with the meter** (owner at the bench, 26 V, free wheel, a go for each plateau, ME0 after each, no
  fault; fixed static_vector.py, 0.5 A target, 15 s hold): software phase A = **yellow wire** (vector on TIM1 CH3:
  CCR1-3 924/924/975). Meter (10 A DC, red on the board side): green -0.22 A (sign not given), blue -0.21 A, yellow
  **+0.43 A** (sum ~0). Firmware at the same time: ia +0.528 / 0.541 / 0.539 A, ib -0.369 / -0.327 / -0.340 A, at 0.44-0.46 V.
  -> **I_true / ia = 0.80** (ia reads 25 % high), I_true / (-2 ib) = 0.43 / 0.68 = **0.63** (ib reads ~1.6x the
  -I/2 of 0.21-0.22 A; which of green/blue is phase B is still unknown). Equivalent shunt with gain -50 A/V
  (CS_SHUNT 0.008): A ~0.010 Ohm, B ~0.0127 Ohm. To confirm at 1 and 1.5 A (offset part vs gain part).
  Logs data/2026-12-13/static_vector_6427_i.log, _m05.log (green), _m05_blue.log, _m05_yellow.log.
- Plateau 1 A (same setup, meter on yellow, go): 0.61 V, firmware ia +1.068 A, ib -0.593 A, meter **+0.81 A**
  (I_true/ia 0.76). Fit over 0.5 / 1 A: I_true = 0.72 x ia + 0.04 A (slope 0.72 -> equivalent shunt ~0.011 Ohm on
  A); -2 ib: slope ~0.75. Log data/2026-12-13/static_vector_6427_m10_yellow.log. Not committed yet (phase hook).
- Plateau 1.5 A (go, meter on yellow): target reached at 0.72 V (the hold had started), meter **+1.14 A** (I_true/ia
  ~0.76, fit predicts 1.12 A). The firmware run timeout (30 s, fault 1: 0.01 V ramp + 15 s hold) disabled the motor;
  the disabled-state ADC artifact (ia/ib -11 to 38 A) then tripped the tool's software cut. No real overcurrent
  (supply limit 2.5 A). Next time: --hold 8. Log data/2026-12-13/static_vector_6427_m15_yellow.log.
  **Summary A (yellow): I_true ~ 0.74 x ia + 0.03 A over 0.5-1.5 A -> equivalent shunt ~0.0108 Ohm vs CS_SHUNT 0.008.**
- **Phase B** (owner at the bench, 26 V, free wheel, meter (10 A DC, red on the board side) in series on the **blue
  wire**, one go per plateau, `--phase b --hold 8`, ME0 after each, no fault). Before: the 1.5 A A-rerun had lost the
  SWD link during the ramp (pyocd "AP error", log _m15b_yellow.log); afterwards last fault 0 and hall count ~0: the
  board most likely restarted (motor disabled at boot); cause (brown-out / noise) unknown. Tool fix: the ramp now
  targets the current of the `--phase` phase (it targeted ia, which is -I/2 with the vector on B).
  Vector on TIM1 CH2 (CCR 914/985/914): software phase B = **blue wire** (meter positive).

  | target | U [V] | ib [A] | ia [A] | meter blue [A] | I_true / ib |
  |---|---|---|---|---|---|
  | 1.0 | 0.61 | 1.021 | -0.571 | 0.78 | 0.76 |
  | 0.5 | 0.46 | 0.505 | -0.317 | 0.41 | 0.81 |
  | 1.5 | 0.73 | 1.589 | -0.838 | 1.17 | 0.74 |

  Fit: **I_true = 0.70 x ib + 0.06 A** (residuals < 6 mA) -> equivalent shunt ~0.0114 Ohm (A: 0.74 x ia + 0.03,
  ~0.0108 Ohm), vs CS_SHUNT 0.008. Both phases read ~30-35 % high: a common gain error (shunt value or amplifier
  gain), not a per-phase one. Logs data/2026-12-13/static_vector_6427_b05/b10/b15_blue.log.
- **Step 3, loop time while running** (owner at the bench, 26 V, free wheel, no meter, go; `perf_run.py`, velocity
  2 rad/s, MLC2, 10 XP reads of 256 loops, ME0 after, no fault, Vbus 23.5-23.8 V): observer 1.4 / 2.7 us, **loopFOC
  354.4 / 374.0 us**, move 84.9 / 100.4 us, debug 40.6 / 55.8, safety 15.9 / 31.5, recorder 0.8 / 2.1, commands
  2.5 / 3.8, **TOTAL 505.5 / 608.1 us (avg / max) -> ~2 kHz loop**. At rest on this firmware: TOTAL 150 / 251 us.
  loopFOC is ~9x its value with the motor disabled (~40 us on the perf_dev_f103 builds): to explain (interrupt load
  while the PWM / ADC run? dt_ build extras?) before using this figure in the F103 model. data/2026-12-13/perf_6427.csv.

## 2026-12-13: #68 env dt_f103_6427_cal, calibrated current sense and Vbus read of board 6427 (no board)
`BENCH_6427_CS_CAL` (board_stm32f103_split.h): CS_SHUNT 0.0108 (phase A), gain_b rescaled to 0.0114 Ohm, run time Vbus
31.37 x v + 0.76 V; CURRENT_LIMIT, CALIB_MAX_CURRENT(_LIMIT), OVERCURRENT_A and TORQUE_TARGET_MAX x 0.74 (owner's
choice: same real currents as dt_f103_6427). Tool arguments in amps are now real amps (~35 % more real current than
the same number on dt_f103_6427). Checked on the virtual bench (simfw_f103 with gaina 0.351 / gainb 0.429, the ADC
model kept at 0.008 Ohm: SIM_CS_SHUNT_ADC): static vector 0.3 V, noise 0, offsets 0: uncalibrated build ia 0.407 /
ib -0.198 A, calibrated build 0.301 / -0.139 A for true 0.314 / -0.157 A (within one ADC step, 0.03 A); Vbus read
23.54 V vs 25.97 V for 26.0 V. Not run on the board yet.
- Vbus offset explained by the EFeru reference schematic (docs/20150722_hoverboard_sch.pdf, supplies sheet): the
  run time divider is 15k + 15k / 1k (ratio 31, measured 31.37) on the collector of the TIP127 Darlington Q2 that
  switches the board supply, not on +BATT: the 0.76 V offset is its Vce(sat) (load / temperature dependent).
## 2026-12-13: #68 virtual bench F103 refitted again, with the current sense gains of the 6427 (no board)
The sense gains measured this evening (reads 35 % / 43 % high, 3bd7921) change what the tools read: the first fit
(gains 0) put the true values ~30 % off. Same procedure (charac_run all, coast_down, trace_run + edge_spacing at
2 rad/s), 5 steps. New profile: **R 0.129, kv 17.19, tsw 0.39 us, coss 7.1 nF, J 0.0052, tc 0.177 Nm, B 0.0035**,
offsets -0.05, gains 0.351 / 0.429, loop 505 us (was R 0.109, kv 17.07, tsw 0.32, coss 8.6, J 0.0072, tc 0.248,
B 0.0049).

| tool output | board | model |
|---|---|---|
| charac_run R / Ud / knee | 0.124 / 0.409 / 0.247 | 0.121 / 0.411 / 0.257 |
| KV / Kt | 16.89 / 0.490 | 16.83 / 0.491 |
| tc / B | 0.2511 / 0.00491 | 0.2551 / 0.00486 |
| iq at 2 / 4 / 6 / 8 rad/s | 0.534 / 0.554 / 0.579 / 0.593 | 0.538 / 0.559 / 0.580 / 0.599 (tc then lowered 1 %) |
| coast_down tc/J | 34.3 / 34.7 | 33.6 / 33.7 (J then lowered 2 %) |
| edge_spacing +2 rad/s | -2.8 +2.6 +6.8 +3.0 -3.7 -5.9 | -3.2 +3.3 +6.8 +2.8 -3.4 -6.1 |

The deadtime fit (R, Ud) is sensitive and not monotonic in (R, tsw): R and Ud within +-0.005. Web preset `wheel6427`
and F103 board preset updated; page_test 62/62.

## 2026-12-14: #67 lowest velocity held with the SV5 observer, F103 6427 model (no board)
simfw_f103 built from main cc46837 with `-DBENCH_BOARD_6427` (libraries of dt_f103: Arduino-FOC d0f4aa38, drivers
1f67e02), model `gaina=0 gainb=0` (= the calibrated currents of dt_f103_6427_cal), offsets -0.05 A, noise 0.085 A,
loop 505 us. foc_current, soft PI 0.2/0.3/0.01, D0.38 DT0.2, **ST2 SV5** (ideal grid: the model's edges are ~ideal like
the board's). New `test_native/benchfw/lowspeed_floor.py`: 30 s per target, 3 passes, both directions. Criterion: in
every pass no stall (edge interval > 3x nominal), no backward edge, true speed within 10 %; floor = lowest target
from which all higher ones pass.

| config | floor +/- [rad/s] | cv at the floor | first failing target |
|---|---|---|---|
| no XA | 1.25 / 1.25 | 27-28 % | 1: 2-4 stalls, cv 51 %, true 0.93 |
| XA20,1 learned 60 s at +-2 (same direction), then XA0 | 0.6 / 0.7 | 18 / 17 % | 0.5 / 0.6 |
| XA learned at +2 only, both directions | 0.6 / 0.85 | 18 / 14 % | -0.7: 4 stalls |
| XA left on during the run | **0.6 / 0.6** | 10 / 12 % | 0.5: 0.3-1.7 stalls, cv 19-37 % |

- XA finds +0.047/+0.054 A learning at +2, +0.057/+0.049 at -2 (true +0.05/+0.05): the 0.005-0.01 A difference
  decides below 0.85 rad/s, so the correction learned in one direction is worse for the other. Perfect offsets
  (XO0.045,0.048) give the same as XA: 0.85 OK, 0.5 stalls. Without noise, -0.6 still stalls: noise is not the limit.
- **ST1 with the 6427 table on this model is inconsistent** (XA hits the 0.1 A bound on b): the table holds the
  board's offset ripple, the model's edges are ideal. With it, no XA: 1 rad/s passes (cv 38 %), 0.7 fails.
- Board reference (old motor, 18-20/11): 2 rad/s clean, 1 rad/s with stalls. This model underestimates the running
  ripple ~2x: the floors above are optimistic.
- MXLEMMING observer, passive (obs_floor.py cases for F103 via a wrapper; floor p95 < 30 deg el.): no dead-time
  correction 3 rad/s (offsets -0.05 or 0); D0.38 DT0.2 1.5 rad/s with offsets 0, 3 with -0.05; XV0.41,0.25
  (simulator only) 1 with offsets 0, 2 with -0.05. Ideal inverter, no noise: <= 0.5.
- Bracket for the missing running ripple (14/12): same runs with `noise=0.18` (white, stands in for the unknown
  running part): at 2 rad/s iq sd 0.14 A, velocity sd 0.21 rad/s (board 0.15 / 0.23; model at 0.085: 0.07 / 0.12).
  Floors: no XA 1.25 / 1.25 (unchanged), XA kept on 0.85 / 0.7 (was 0.6 / 0.6). Cause of the ripple still unknown.
## 2026-12-14: #69 charac_run.py checked on the virtual bench (no board)
foc-testbench branch claude/project-thread-02aqyt (on main cc46837), simfw built with Arduino-FOC d0f4aa3, drivers
624b912 (f103: + BENCH_BOARD_6427). `charac_run.py all` against `simfw serve` (real time), true values of the model:

| | F103 6427, gains 0 (= env _cal) | true | GD32F130 | true |
|---|---|---|---|---|
| R motor [Ohm] | 0.1283 (fit 0.1363 - rds 0.008 of the model) | 0.129 | 0.4799 | 0.48 |
| KV | 17.21 | 17.19 | 16.87 | 17 |
| tc [Nm] | 0.1762 | 0.177 | 0.0514 | 0.05 |
| B [Nm s/rad] | 0.00372 (other run 0.00360) | 0.0035 | 0.00181 (other runs 0.00199, 0.00204) | 0.002 |
| J [kg m^2] | 0.00522 | 0.0052 | 0.01008 | 0.01 |
| breakaway [A] (4 ramps) | 0.378 (0.339 ... 0.402) | 0.368 | 0.100 (0.098 ... 0.102) | 0.103 |
| zero error [deg el.] | -0.1 | ~0 | -0.2 | 0 |

ESC1 (deadtime only, `--rds 0.005`): R 0.4820 for 0.48. Same model with the 6427 sense gains (env dt_f103_6427):
KV 17.11 (voltage only), R, tc, J ~x0.72 / x1.4 as the gain.
- Changes: XO before the static vector (offsets -0.05 A gave R +17 %), 2 A (`--dt-imax`), 0.6 s per point, fine knee
  grid (a 4 % step of i0 moved R by up to 8 %), rotor pulled in by a ramp (the GD32 wheel swung over the limit).
  KV / zero: coasts at iq 0 with id +-1 A (new bench command `XJ<A>`, d current target), integral of uq / ud on the
  hall edge angle: at iq 0 alone the dead-time knee bends uq with the speed (+6 % GD32, -17 % instant commutation),
  the velocity estimate lags (KV -16 %). J: free coasts (ME0) on the hall edges with tc and B (coasts in torque mode
  with id: +-7 %). Breakaway: first edge of a torque ramp from 0.9 tc, median of 4 (2 edges: +11 %).
- Still open: B within ~10 % (GD32: steady iq noise), L from the +-id coasts 1.3-2x too high (not used), ESC1 needs
  open loop routines for KV, friction, J (no sensor). Board check of XJ and the routines: to do (owner present).
- Later (same night): friction 4 s per speed, 2 passes -> B F103 +1.4 / +2.9 %, GD32 -0.5 / +1.5 % (scatter of one
  2.5 s mean iq per speed: +-0.005 A). B from the free coasts with a and b free: F103 -4.6 %, GD32 -3 % (printed only).
  L from the +-id coasts: 0.61 mH F103 / 0.45 GD32 for 0.369 (dead-time residual and loop delay; loop_us=100: 0.44 /
  0.40); new experimental step `inductance` (voltage steps of the static vector, recorder each loop, common tau,
  R_inc from the levels): F103 0.406 mH (+10 %, tau up 2.7 / down 1.8 ms), GD32 unusable (tau ~3 loops). Not in all.

## 2026-12-14: #68 calibrated env dt_f103_6427_cal on the board (26 V, owner at the bench)
Board F103 6427, env `dt_f103_6427_cal` (cloud 49180625586 = 803ea8d: CS_SHUNT 0.0108 A / 0.0114 B, Vbus gain 31.37
+ 0.76 V, current limits x0.74, overcurrent 2.96 A). Flashed with the bus on, motor disabled at start.
- **Vbus** (`X`): 26.08 V for 26.0 V on the multimeter (was 23.4-23.7 V before the calibration).
- **static_vector 1 A, --hold 8, --imax 1.85** (multimeter in series): phase A (yellow) U 0.68 V, ia 1.020 A, meter
  **1.05 A** (+3 %, was 1.068 read for 0.81 real); phase B (blue) U 0.70 V, ib 1.018 A, meter **1.08 A** (+6 %, just
  above +-0.05 A). The B shunt 0.0114 came from a fit with a +0.06 A offset; a pure gain fits ~0.0108 (as A). Not changed.
- **charac_run all** (`--imax 1.1 --dt-imax 1.5 --coast-id 0.74`: the real currents of 13/12 x 0.74; rds 0.0111 of the
  env), data `data/2026-12-14/charac_cal_6427.{json,log}` (local, not versioned):

| | 13/12 dt_f103_6427 (old gains) | x0.74 (expected) | 14/12 _cal |
|---|---|---|---|
| R [Ohm] | 0.124 | ~0.17 (/0.74) | fit 0.1912, **motor 0.1801** |
| Ud [V] / knee i0 [A] | 0.409 / 0.247 | - / 0.183 | 0.380 / 0.130 (DT 0.285) |
| KV / Kt [Nm/A] | 16.89 / 0.490 | same | **17.86 / 0.4629** |
| tc [Nm] (A) | 0.2511 (0.513) | 0.186 (0.380) | **0.1683 (0.364)** |
| B [Nm s/rad] | 0.00491 | 0.0036 | 0.00317 |
| J [kg m^2] | 0.00728 (coast_down) | 0.0054 | **0.00525** (free coasts, 4 within 2 %) |
| breakaway | nan | - | 0.418 A = 0.194 Nm (1.15 x tc; 0.390 ... 0.560) |
| zero error [deg el.] | -0.5 | - | -1.1 (MSE2.1095, not applied) |

- KV +5.7 % although it is voltage only: matches the Vbus correction (x1.07; the firmware applied ~7 % more than it
  computed before). Kt follows. Friction iq 0.374-0.418 A over 2-8 rad/s, both directions within 1 %.
- J agrees with the virtual bench profile (0.0052) and with coast_down 13/12 x 0.74. ME0 after each test, no fault.

## 2026-12-14: #7 XV on the board 6427 (26 V, owner at the bench)
**Corrected 2026-12-28 (night, 9): XV stayed on in the "without XV" runs that follow an XV run. Only the first run after each flash is without XV; the comparison below is void.**

Board F103 6427, cloud build 49287683600 = 4ddf41d: envs `dt_f103_6427_cal` (cases none/ramp) and
`dt_f103_6427_cal_shape` (cases shape). trace_run.py `--pi 0.2/0.3/0.01 --imax 1.1 --duration 20`, sensor
`ST1;SV5;DO1`, XV = `XV0.380,0.130`. none: `--dt 0`; ramp: `--dt 0.380 --dt-th=0.285`; shape: `--dt 0.380 --dt-th=-0.130`.
Data `data/2026-12-14/xv_<case>_<S>{,_edges,_obs}.csv`, stats `xv_ripple_stats.txt` (ripple_stats.py, default skip).
Wheel free. ME0 after each run, no board fault (Vbus 25.9-26.2 V).

Observer angle error [deg el.] bias / sd / p95 |e-bias| / locked pk-pk; iq sd [A]; velocity sd [rad/s]; loop [us]:

| case | 1 rad/s | 2 rad/s | 5 rad/s |
|---|---|---|---|
| none | +37.3 / 16.7 / 27.3 / 40.9; 0.073; 0.277; 665 | +7.6 / 8.2 / 14.3 / 25.3; 0.070; 0.190; 738 | +6.4 / 4.1 / 8.0 / 14.2; 0.091; 0.305; 743 |
| none+XV | +7.1 / 30.3 / 33.4 / 78.5; 0.098; 0.376; 735 | +7.8 / 8.3 / 14.3 / 25.6; 0.071; 0.198; 738 | +6.4 / 4.1 / 8.1 / 14.1; 0.092; 0.306; 743 |
| ramp | +7.3 / 24.7 / 37.4 / 45.2; 0.087; 0.350; 840 | +8.1 / 9.1 / 15.8 / 27.5; 0.076; 0.202; 843 | +6.8 / 4.3 / 8.5 / 14.8; 0.098; 0.306; 849 |
| ramp+XV | +7.4 / 19.3 / 32.5 / 48.6; 0.077; 0.284; 841 | +8.0 / 8.9 / 15.6 / 27.1; 0.076; 0.200; 843 | +6.8 / 4.2 / 8.6 / 14.8; 0.099; 0.312; 849 |
| shape | **+146.1 / 49.6 / 77.8 / 113.8; 0.501; 3.174; 734** | +7.3 / 7.1 / 12.9 / 22.5; 0.069; 0.198; 851 | +6.7 / 3.9 / 8.0 / 13.7; 0.092; 0.311; 858 |
| shape+XV | +8.4 / 14.0 / 23.7 / 41.1; 0.071; 0.253; 850 | +7.5 / 7.4 / 13.4 / 22.9; 0.072; 0.212; 852 | +6.7 / 3.9 / 8.0 / 13.7; 0.092; 0.310; 858 |

- 2 and 5 rad/s: XV changes nothing measurable in any case (all within run-to-run spread).
- 1 rad/s: noisy, one run per case; none (bias +37) and shape (bias +146, iq mean -0.04 A, velocity -4.2 ... +5.2
  rad/s, phase current <= 1.47 A, no abort) are outliers: the observer was off by a large constant angle for the
  whole run. Needs repeats before any conclusion on XV at 1 rad/s.
- trace_run.py false abort, 2 of 14 runs (ramp 1, ramp+XV 5): first read after ME1 showed ia, ib ~ -8 A with iq, id
  ~0, vbus nan, no board fault. Fix: the phase current abort needs 2 reads in a row (velocity / fault checks unchanged).
  Both runs repeated with the fix. Earlier, a run started with trace_run defaults (script error, ST0 dt 0) was
  stopped after a few seconds by the heartbeat; not kept.
- Board left flashed with `dt_f103_6427_cal`, motor disabled.

## 2026-12-14: #7 repeat at 1 rad/s on the board 6427 (26 V, owner at the bench)
**Corrected 2026-12-28 (night, 9): XV stayed on in the "without XV" runs that follow an XV run. Only the first run after each flash is without XV; the comparison below is void.**

Same build and settings as the entry above (cloud 49287683600 = 4ddf41d, `--pi 0.2/0.3/0.01 --imax 1.1 --speed 1
--duration 20`, `ST1;SV5;DO1`, XV `XV0.380,0.130`), plus trace_run.py `--vel-min=-3 --vel-max=5` (new options,
default +-20 as before). Planned 3 runs each of none, none+XV (cal) and shape, shape+XV (cal_shape). Data
`data/2026-12-14/xv1r_<case>_<n>{,_edges,_obs}.csv`, stats `xv1r_ripple_stats.txt`.

Observer angle error [deg el.] bias / sd / p95 |e-bias| / locked pk-pk; iq mean / sd [A]; velocity sd [rad/s]:

| run | none | none+XV |
|---|---|---|
| 1 | **+35.5** / 12.2 / 22.2 / 36.9; 0.379 / 0.065; 0.205 | +6.7 / 11.4 / 20.7 / 33.8; 0.380 / 0.067; 0.211 |
| 2 | +7.8 / 14.7 / 23.0 / 44.7; 0.386 / 0.084; 0.294 | +6.5 / 12.5 / 22.1 / 36.3; 0.382 / 0.068; 0.219 |
| 3 | +6.8 / 22.0 / 23.9 / 51.3; 0.385 / 0.078; 0.286 | +7.3 / 13.3 / 22.6 / 39.4; 0.382 / 0.066; 0.216 |

- none+XV: 3 runs alike (sd 11-13, pk-pk 34-39, velocity sd 0.21-0.22); none spreads more (sd 12-22, pk-pk 37-51,
  velocity sd 0.21-0.29). XV looks a bit steadier at 1 rad/s, 3 runs only.
- The +35 deg bias of none run 1 repeats the +37 of the first campaign: both are the first run after a flash.
- **shape run 1 aborted** at t = 1.27 s by the new limit: velocity -3.31 rad/s. Before that, from standstill the
  observer error stayed at -43 deg for 1.2 s while iq rose 0 -> 0.50 A (velocity 0.06-0.8 rad/s, phase current
  <= 0.68 A), then at break-away the velocity went +0.27 -> -3.31 and the error flipped to +13 deg. iq mean 0.288 A,
  velocity -3.31 ... +4.16 rad/s. No board fault. Campaign stopped there (shape+XV and runs 2-3 of shape not done).
- ME0 after each run; board reflashed with `dt_f103_6427_cal`, motor disabled (Vbus 26.1 V, last fault 0).
## 2026-12-14: #68 running ripple, model vs board with the same protocol (no board)
Model simfw_f103_6427 (this branch cc46837 + BENCH_BOARD_6427; SimpleFOC candas-agent d0f4aa3, drivers 1f67e02),
noise 0.085, offsets -0.05. trace_run.py `--dt 0.409 --pi 0.2/0.3/0.01 --imax 1.5 --speed 2 --duration 20`, new
tools/ripple_stats.py (stats after 2 s). Board: data/2026-12-13/trace_6427_2.csv (ST0).
| | iq sd | velocity sd (locked to el. angle pk-pk / rest) | velocity spectrum peak | edge interval per sector [ms] |
|---|---|---|---|---|
| board ST0 | 0.075 | 0.162 (0.43 / 0.061) | 4.78 Hz (82 % in 2-5 Hz) | 32.7 37.7 38.4 37.0 33.6 30.8 |
| model ST0 | 0.072 | 0.160 (0.45 / 0.041) | 4.78 Hz (92 %) | 32.4 37.3 39.2 36.9 33.3 31.0 |
| model ST1 | 0.072 | 0.160 | 4.78 Hz | same |
| model ST1 SV5 | 0.076 | 0.114 | 9.55 Hz (87 % in 5-30 Hz) | 33.1 36.6 36.8 36.5 34.3 32.2 |
| model ST1 SV5 noise 0.18 | 0.145 | 0.135 | 14.3 Hz | |
| model ST1 SV5 loop 577 us | 0.078 | 0.116 | 9.55 Hz | |
- **With ST0 the model matches the board** (iq, velocity, edge pattern): the velocity ripple is the fixed per
  electrical turn pattern of the offsets, which the model has. The "board 0.15-0.17 A iq sd" reference is the old motor.
- xa_learn.py `--zero` on the model (ST1 SV5 XA20,1, D0.38): iq sd 0.074-0.075, velocity sd 0.10-0.11 (board 6427
  13/12: 0.088-0.090 / 0.23-0.24). **The gap is only with SV5**: SV5 lowers the velocity ripple on the model
  (0.16 -> 0.11), the board goes up (0.16 -> 0.23). No board trace with SV5 yet: next, trace_run `--sensor ST1,SV5`
  on the board, then compare the spectrum.

## 2026-12-14: #68 board 6427 trace with SV5 (26 V, owner at the bench)
Env dt_f103_6427 (cloud 49161368766, flash read back identical), trace_run.py of b708a7c, same settings as above,
Vbus read 23.6 V, no fault. Data data/2026-12-14/ on the Vaio (not committed yet).
| | iq sd | velocity sd (locked pk-pk / rest) | spectrum | edges per sector [ms] (cv within) | loop |
|---|---|---|---|---|---|
| board ST0 (control) | 0.073 | 0.142 (0.37 / 0.057) | 80 % 2-5 Hz, peak 4.78 | 36.9 34.0 31.4 32.8 37.3 37.9 (2-4 %) | 577 us |
| board ST1 SV5 | 0.093 | **0.261 (0.43 / 0.231)** | 33 % 5-10, 39 % 10-30 Hz, peak 14.1 | 32.0 33.0 35.9 35.4 36.4 34.9 (3-5 %) | 621 us |
| model ST1 SV5 | 0.076 | 0.114 (0.38 / 0.045) | 42 % 5-10, 45 % 10-30, peak 9.55 | 33.1 36.6 36.8 36.5 34.3 32.2 (1-2 %) | 527 us |
- ST0 control repeats 13/12. With SV5 the board's locked part stays (0.43), the unlocked part grows 4x (0.06 -> 0.23):
  a lightly damped 5-30 Hz motion of the estimate + velocity loop, not a fixed per-turn pattern. iq sd follows (0.093).
- Model ST1 SV5 variants, none reaches it: noise 0.18 (vel 0.135, peak 14.3), loop 577 (0.116), loop 621 + jitter
  10 % (0.115), observer SJ 0.0028 / 0.006 (true J 0.0052: 0.107 / 0.119). Not simulated and left: interrupt latency
  of the hall edges (board loopFOC 354 us running, cause unknown), hall edge timing noise.

## 2026-12-14: #68 board 6427, SV5 with the observer edge gains halved (26 V, owner at the bench)
Env dt_f103_6427 (cloud 49161368766, flash identical), trace_run.py 7d85135 `--sensor "ST1;SV5;SG0,0.5,0.3"`, other
settings as above. **The observer diverged**: trace_run aborted at the first read above 20 rad/s (velocity 194.6 rad/s,
target 2), no firmware fault, iq 0.10 A, ia -0.18, ib 0.11 A; after ME0, `SG` printed w_el -5997 rad/s (edges 550,
clamps 0). Gains restored SG0,1,0.6; X no fault, Vbus 23.65 V. No CSV (trace_run writes nothing on abort).
Same command on the model: stable, velocity sd 0.055 (default gains 0.110), peak 9.55 Hz. The board's open-loop
prediction of SV5 (b = pp kt / J on the current setpoint) seems further from the real wheel than on the model.

## 2026-12-14: #68 SV5 on the model: what does not reproduce the board (no board)
Model as above (simfw_f103_6427 + new `us_call`), trace_run 2 rad/s soft PI, ST1 SV5.
- Halved gains SG0,0.5,0.3 stay stable on the model with: SJ 0.002 / 0.0028 / 0.006, noise 0.18, loop 621 us + 10 %
  jitter, and even SG0,0.25,0.15 (velocity sd 0.045-0.073). The board diverged at once.
- New model option `us_call=<us>`: each micros() call inside loop() advances the model (12 calls per loop), so hall
  interrupts can land between two clock reads of one loop as on the MCU. us_call 20 / 40 (240 / 490 us of the
  527 us loop): default gains 0.123 / 0.107, halved 0.057 / 0.059, ST0 0.164. No effect (peak at 14.3 Hz with 20).
- Board SV5 trace (data/2026-12-14/trace_6427_2_st1sv5.csv): 9 dips in 18 s (~2 % of the edges), each starting at a
  hall edge: the estimate falls smoothly from ~2 to 0.55 rad/s over one sector (~27 ms, ~0.4 A of observer
  disturbance at b = pp kt / J) and recovers at the next edge. None on the model. Edges are clean (548 single steps,
  27-40 ms, no glitch); dips not linked to the 0.5 s heartbeat; loop_us max 646. Without the dips (+0.3 s after each),
  velocity sd 0.20 (all 0.26), iq 0.086 (0.093): the dips are part of the gap, not all.
- Next: log the observer's edge update (T, measured / predicted mean, dd) next to the hall edge times, on the board and
  the model, to see which input differs at a dip.
- New debug log of the SV5 edge update: `obs_log` ring (128 x ObsEdge: time, sector duration T, measured / predicted
  mean velocity, integration time, d, w after, current setpoint, states), board_mem.read_obs_edges, trace_run writes
  `<out>_obs.csv`. Checked on the model (541 updates in 20 s, one per edge).

## 2026-12-14: #68 cause of the SV5 dips found with the observer edge log (board 6427, 26 V, owner at the bench)
Env dt_f103_6427 + obs_log (cloud 49248766748, 929e2ff), trace_run `--sensor "ST1;SV5"` default gains, 20 s, no
fault. Data data/2026-12-14/trace_6427_2_st1sv5_obs*.csv (3dfe2ca). Velocity sd 0.236 (rest 0.191), iq 0.086.
- 544 edge updates; 4 have **T = 0 with the previous transition time** (observe time - edge time 32-37 ms instead of
  0.1-0.7 ms): the observer restarts (obs_w = 0), and the next edge sees two sectors (T 63-70 ms, measured mean
  14-16 rad/s el. vs predicted 6-7). Each matches a velocity dip of the trace.
- Cause: HallTableSensor::update() read `hall_state` (written by the hall interrupt) AFTER HallSensor::update() had
  copied the transition time: an edge in between gives the new state with the old time. Bench code, not the library.
  The model cannot show it (its interrupts never fire inside loop()).
- Fix (hall_table.cpp): read the state before update(); if the copied time shows an unprocessed transition, read it
  again. Model unchanged: ST1 SV5 velocity sd 0.117, halved gains 0.056, SP1 0.102.

## 2026-12-14: #68 race fix on the board; SV5 standstill runaway (board 6427, 26 V, owner at the bench)
Env dt_f103_6427 e2ad30e (cloud 49252070771). Data 06f0dc3.
- Trace A (ST1 SV5, default gains): **no dip any more** (min velocity 1.40 rad/s, was 0.55; T == 0 only at the first
  edge, was 5). Velocity sd 0.236 -> 0.202 (rest 0.191 -> 0.158), peak 14.4 -> 9.56 Hz, iq sd 0.086 -> 0.084.
  Model: 0.117 (rest 0.046). Gap left: ~0.16 rad/s of unlocked 5-30 Hz motion.
- Trace B (SG0,0.5,0.3) aborted at the first read (171.9 rad/s, w_el -6057 after ME0) before the wheel moved.
  **Reproduced on the model**: a second SV5 run in the same session aborts at once (178.6 rad/s), with the default
  gains too. Cause: while the motor is off the observer kept integrating b (current_sp - d) with the current_sp left
  from the last run (d reset to 0 by the table reload ST1), and the velocity bound is off until the first edge.
  So the "halved gains diverge on the board" of this morning was this, not the gains (it ran after other runs).
- Fix (hall_table.cpp observe()): motor off -> observer held at 0. Model, one session: default 0.119, then halved 0.060,
  then again 0.055 (gains still halved): no abort.

## 2026-12-14: #68 both SV5 fixes on the board (26 V, owner at the bench)
Env dt_f103_6427 a950826 (cloud 49253621939). Data ab2fb35. Same trace_run settings, A2 then B2 in one session.
| | iq sd | velocity sd (locked pk-pk / rest) | min-max | model |
|---|---|---|---|---|
| A2 default gains | 0.083 | 0.201 (0.49 / 0.150), peak 9.56 Hz | 1.47-2.55 | 0.117 |
| B2 SG0,0.5,0.3 (right after A2) | 0.076 | **0.084** (0.20 / 0.062), 52 % in 5-10 Hz | 1.73-2.30 | 0.056-0.060 |
- No runaway, estimate 0 before ME1, w_el 0 after ME0. No dip in either run.
- Gap left: board/model 1.7x with the default edge gains, 1.4x halved. Board sector times scatter more within a
  sector (cv 3-5 % vs 1-2 % on the model): the edge gains pass it to the estimate. The model has exact edge times.
- Earlier board results with SV5 (#67: floors, xa_learn, PI 0.4/1 abort) ran with both bugs (dips at ~1 % of the
  edges, runaway at a second run in a session): to redo with a950826 before relying on them.

## 2026-12-14: #68 MXLEMMING (passive, DO1) on the F103 6427 model: linear ramp vs physical shape (no board)
simfw_f103_6427 (a950826) and simfw_f103_6427shape (same + test_native/benchfw/patches/dt-physical-shape.patch on
d0f4aa3). trace_run (new `--dt-th`) D0.409, ST1 SV5 DO1, soft PI, 20 s. Knee from charac_run 13/12 (firmware amps):
DT-0.247. Observer angle error vs the sensor angle, after removing its bias [deg el.]: sd / p95 (locked to el. angle pk-pk).
| speed [rad/s] | ramp DT0.2 | physical DT-0.247 |
|---|---|---|
| 1 | 93.8 / 164.9 (329) | **30.3 / 56.6** (103) |
| 2 | 33.2 / 51.1 (92) | **8.8 / 14.2** (27) |
| 3 | | 5.4 / 9.2 (16) |
| 5 | 6.8 / 11.3 (20) | **3.1 / 5.9** (12) |
- The patched build with the ramp gives the same as the plain one (2 rad/s 33.2 / 51.1). iq sd unchanged (0.07-0.09).
- Optimistic: the model's loss has exactly the shape the compensation assumes (tsw / coss physics). Board: needs a
  library branch with the patch and an env (not done).

## 2026-12-14: #7 XV (observer voltage with the dead-time loss) on the board firmware, model check (no board)
f04976f: `XV<Ud>,<i0>` no longer BENCH_SIMULATOR only, and it follows the library compensation in both shapes (ramp,
DT < 0 physical shape of env dt_f103_6427_shape). Models simfw_f103_6427 (d0f4aa3) / _shape (65de444), drivers
1f67e02, BENCH_BOARD_6427. trace_run D0.409 (or D0), ST1 SV5 DO1, PI 0.2/0.3/0.01, MLC1.5, 20 s; XV0.409,0.247.
Observer angle error [deg el.]: bias / p95 after removing the bias.
| speed [rad/s] | no comp | no comp + XV | ramp DT0.2 | ramp + XV | physical | physical + XV |
|---|---|---|---|---|---|---|
| 1 | +36 / 19 | +11 / 57 | -83 / 166 | +11 / 58 | +11 / 57 | +11 / 56 |
| 2 | +24 / 11 | +8 / 14 | +12 / 52 | +8 / 15 | +8 / 14 | +8 / 14 |
| 5 | +13 / 7 | +5 / 6 | +5 / 12 | +5 / 5 | +5 / 6 | +5 / 6 |
- With XV the observer gives the same result whatever the compensation: on the model, the observer only sees the
  error between its input voltage and the applied one, and XV with the model's true Ud / i0 removes it. Physical
  shape alone = XV (the compensation makes the commanded voltage equal to the applied one).
- No compensation: smallest spread but a large bias (+36 deg at 1 rad/s), which XV removes. Spread at 1 rad/s with
  the right voltage (~57 deg) is the floor of something else (noise, hall angle reference, R).
- Board next (owner present, env dt_f103_6427 / _shape of f04976f): same 6 rows at 1/2/5 rad/s; Ud / i0 of the board
  from charac_run (13/12: 0.409 / 0.247 firmware amps). If XV on the board does not reach the physical shape, the
  loss model (Ud, i0, shape) is wrong on the board. Loop cost of XV on F103: perf_run (not measured).
## 2026-12-14: #68 / #69 virtual bench F103 profile refitted on the calibrated 6427 (no board)
Target: charac_run all on the board, env dt_f103_6427_cal (6c1e834). Model run with the residual sense gain errors of
the cal env (gaina -0.029, gainb -0.056), same tool. Profile simfw F103 and web preset wheel6427 updated to pass 2.

| | R | Ud | knee | KV | zero | tc | B | J | breakaway |
|---|---|---|---|---|---|---|---|---|---|
| board | 0.180 | 0.380 | 0.130 | 17.86 | -1.1 | 0.168 | 0.00317 | 0.00525 | 0.194 |
| pass 1 (R .183 kv 17.86 J .00525 tc .168 B .00317) | 0.194 | 0.373 | 0.114 | 17.88 | -1.0 | 0.160 | 0.00311 | 0.00501 | 0.176 |
| pass 2 (R .169 kv 17.84 J .00551 tc .1764 B .00323, tsw .25 us, coss 4.9 nF, hoff -1.1) | 0.179 | 0.380 | 0.130 | 17.91 | -1.1 | 0.168 | 0.00312 | 0.00526 | 0.180 |

- Pass 2 within 1 % of the board except breakaway -7 % (the model has no stiction above tc).
- The web page is not republished.

## 2026-12-14: #69 ESC1 without sensor: open loop KV, L, friction on the virtual bench (no board)

Env `esc1` model (`simfw_esc1`, libraries d0f4aa3 + 624b912 of virtual-bench.yml), motor set to the 6427 values of the
calibrated F103 (R 0.180 + rds 0.005, KV 17.86, L 0.369 mH, tc 0.168, B 0.00317, J 0.00525), 12 V.
New step `charac_run.py openloop` (`all` on esc1 = deadtime + openloop): current vector 0.7 / 1.0 / 1.3 A (MC3 MT2,
compensation off) at imposed speeds +-2, 4, 6, 8 rad/s, 1.5 s settle + 2 s mean per point, 24 points, ~6 min.
Per read, E = V e^(-j we D) - Ud Clarke(g(i)) - (R + j we L) i in the open loop frame (R, Ud, knee from deadtime);
|E| = psi |we| -> KV, L; D (read delay) chosen so that the torque of a speed does not depend on the current;
Kt i_along_E = tc + B w.

| | 6427 values (true) | measured | | variant (true) | measured | |
|---|---|---|---|---|---|---|
| R + rds | 0.185 | 0.1857 | +0.4 % | 0.155 | 0.1554 | +0.3 % |
| KV | 17.86 | 17.83 | -0.2 % | 16.5 | 16.48 | -0.1 % |
| L [mH] | 0.369 | 0.358 | -2.9 % | 0.50 | 0.492 | -1.6 % |
| tc [Nm] | 0.168 | 0.1688 | +0.5 % | 0.100 | 0.1004 | +0.4 % |
| B [Nm s/rad] | 0.00317 | 0.00312 | -1.5 % | 0.0050 | 0.00502 | +0.4 % |
| read delay | | 80 us (loop 60) | | | 90 us (loop_us 100) | |

Variant: R 0.15, KV 16.5, L 0.5 mH, J 0.006, tc 0.10, B 0.005, loop_us 100, seed 7 (`all`, deadtime + openloop).
- Without the delay term B read -18 % (tilt of the torque current at the high currents), KV / tc unchanged.
- Open loop in voltage mode does not work on this motor: R 0.18 Ohm, the current is set by the difference between
  U and the back-EMF (0.1 V = 0.5 A); the model lost step or hit the overcurrent cut (4 A) at 2.5 rad/s.
- Not measurable without a sensor: J, breakaway. ESC1 J8 solder pads (UM2516): H1/A+ PB6, H2/B+ PB7, H3/Z+ PB8,
  +5 V, GND: the motor halls (5 V supply) can go there; pull-ups and the input filter to check on the schematic.
- Real board: commands on the ST-Link COM port (`--port COM<n>`), dbg read over SWD at the same time (as ol_run.py);
  the firmware assumes SUPPLY_VOLTAGE 12 V: measure the supply (V is the commanded voltage).

## 2026-12-14: #69 ESC1 without sensor, charac_run all on the board (12 V, owner at the bench)
Env `esc1_charac` (cloud 49318766527, foc-testbench a3e0a74; Arduino-FOC d0f4aa3, drivers 624b912), B-G431B-ESC1
(probe 0669FF485671664867233960, COM8), hoverboard motor 6427 without halls, wheel free. Supply 12 V limited to 1 A,
12.04 V on the meter (the ESC1 firmware does 8.1 / 0.026 Vbus, SUPPLY_VOLTAGE 12 V).
`BENCH_PROBE=0669FF485671664867233960 python tools/charac_run.py --env esc1_charac --port COM8 all`
(deadtime up to 2 A, then openloop 0.7 / 1.0 / 1.3 A at +-2, 4, 6, 8 rad/s): no fault, ME0 at the end.
Log and results (Vaio, data/ not in git): C:/Dev/foc-testbench-69/data/2026-12-14/esc1_charac.log, .json.

| | ESC1 (this run) | F103 6427 `_cal` | |
|---|---|---|---|
| R [Ohm] (with MOSFET + shunt) | 0.1521 | 0.180 | -16 % |
| D (Ud) [V] / DT [A] | 0.254 / 0.672 (i0 0.305) | | |
| KV | 16.97 | 17.86 | -5 % |
| Kt [Nm/A] | 0.4873 | 0.463 | +5 % |
| L [mH] | 0.369 | | |
| tc [Nm] | 0.1947 | 0.168 | +16 % |
| B [Nm s/rad] | 0.00287 | 0.00317 | -9 % |
| read delay | 340 us | | (virtual bench: 80-90 us) |

- Fit residual of |E| / psi we: sd 0.48 % over 24 points; the per-point |E| is the same in both directions
  (+8: 2.631-2.672 V, -8: 2.631-2.666 V). Noisiest points at 2 rad/s, 1.0 A (sd 0.31-0.40 V).
- Offsets after XO: a -0.013, b -0.046 A. Rotor pulled in at 0.43 V of the static vector.
- The ESC1 amps are not checked against a meter yet (shunt 3 mOhm, op-amp gain 64/7): tc, B, R follow that gain,
  KV does not.
- Read delay 340 us, much larger than the model's: the serial-commanded loop of the ESC1 is slower than the
  model's loop_us; to check with the loop time.
- LCR meter DER EE DE-5000 on the motor alone (phases unplugged from the ESC1, supply off): DCR line to line 0.32 then
  0.31 Ohm on all three pairs -> 0.155 Ohm per phase (resolution 0.01 Ohm, +-1.6 %); Ls line to line 740 uH at
  100 Hz -> 0.370 mH per phase. ESC1 open loop L 0.369 mH: same. ESC1 R 0.152 includes MOSFET + shunt (~5 mOhm):
  expected ~0.160, read -5 %, close to the meter resolution (the current sense gain may read a few % high).
- ESC1 loop time (#69 step 2, motor disabled, observer on as in the run, dbg.loop_us = motor.loopfoc_time_us, the
  filtered period between loopFOC calls, read over SWD): 31 us steady. Motor disabled, loopFOC skips the current
  sense and FOC, so this is a lower bound; the enabled loop time was not recorded by charac_run (loop_us is only
  read by the inductance step). Even 2-3x longer (60-100 us) it does not reach the fitted read delay of 340 us:
  the delay is not explained by the loop time. To do with the motor enabled (owner present): read dbg.loop_us
  during openloop, and check what else the delay term absorbs (current LPF CURRENT_LPF_TF, PWM update timing).

## 2026-12-14: #69 F103 model with the reference motor (DE-5000 R, ESC1 KV) against the F103 board (no board)

`simfw_f103_combo` (virtual-bench.yml commits), motor R 0.155 (DE-5000 DCR, 0.31 Ohm line-line on the three pairs),
KV 16.97 (ESC1 openloop), gaina -0.029 gainb -0.056 (calibrated env residuals, as for the 14/12 fit), rest of the
F103 profile. `charac_run.py --rds 0.008 deadtime`, then `fluxzero`:

| | true (model) | tool on the model | F103 board, dt_f103_6427_cal (14/12) |
|---|---|---|---|
| R fit (motor + MOSFET) | 0.163 | 0.1738 (+6.6 %: the gains, 3-6 % low reads) | 0.191 |
| KV | 16.97 | 16.92 | 17.86 |

- The F103 tool finds the KV it is given: the board's +5 % is a voltage scale error on one of the two boards (F103
  _cal run time Vbus, or the ESC1 constant 12 V; supply measured 12.04 V). Independent check: back-EMF on a scope,
  phases unplugged, wheel turned by hand: KV = 4 f / V_peak line-line (15 pole pairs, tool convention).
- R: the board reads 10 % above this model: board side (MOSFET / wiring / dead-time shape), not the method.

## 2026-12-14: #69 ESC1 dbg reads through the probe span ~22 loops (12 V off, ST-Link USB only, motor never enabled)

esc1_charac with dbg v7 (seq_tail written when an update starts, seq_head when it ends; cloud 49340910262, 2773ad9),
flashed with OpenOCD (probe 0669FF485671664867233960), `tools/dbg_tear.py`, 5 s per case, motor disabled:

| | read time | torn reads | loop period | loops per read (head -> tail) |
|---|---|---|---|---|
| observer on (DO1), SWD 4 MHz | 2.6-2.9 ms | 100 % | 32.2 us | 81-90 between reads, 22 inside one read (708 us) |
| observer off (DO0), 4 MHz | | 100 % | 16.8 us | 165 between reads |
| DO1, SWD 1 MHz | 3.5 ms | 100 % | | 37 inside one read |

- ~32 us per word at 4 MHz (54 at 1 MHz): the currents (words 2-4) are read ~8 words (~260 us) before ud, uq and the
  angle (words 10-12). With the 80 us of loop + PWM this is the 340 us read delay that charac_run.py openloop fitted on
  the board: the delay term is needed on the board and it absorbs this; KV and L stand. Prediction: ~510 us at 1 MHz.
- No read is ever consistent, so charac_run.py does not retry torn reads. Options if needed: a snapshot copied by
  the firmware on request, or the openloop words side by side.
- Loop period 32 us with the motor disabled (loopFOC skips the current read and FOC): running not measured yet.

## 2026-12-14: #69 consistent dbg snapshot (dbg_snap) on the ESC1 (12 V off, ST-Link USB only, motor never enabled)

esc1_charac 3e4ebd2 (cloud 49344078132): the probe sets dbg_snap_req, the next updateDebug copies dbg into dbg_snap
and clears it, the probe reads the copy. `tools/dbg_tear.py`, 5 s each:

| | snapshots | time each | torn / no answer | direct reads: time, torn, loops between reads, loop |
|---|---|---|---|---|
| observer on (DO1) | 1290 | 3.88 ms | 0 / 0 | 2.56 ms, 100 %, 78.7, 32.7 us |
| observer off (DO0) | 977 | 5.11 ms | 0 / 0 | 2.57 ms, 100 %, 150.8, 17.1 us |

- charac_run.py uses the snapshot on firmwares that have it (~250 consistent samples/s): the openloop read delay
  should then fall to ~80 us (loop + PWM). To check with the motor (owner at the bench), with the F103 too.
- F103 6427 (3.3 V only, bus unplugged; the first try used the ELF of the notes, not the flashed one: dbg.magic 0):
  firmware found flashed = cloud 49287683600 (#7); Vbus read 3.03 V before / 3.01 V after the flash (the known
  no-bus reading, 2-6 V), no fault. Flashed dt_f103_6427_cal 3e4ebd2 (cloud 49344078132, pyocd). Direct reads 2.75 ms,
  100 % torn, 25.1 loops between reads, loop 110 us (motor disabled; 505 us running); snapshots 1088 in 5 s,
  4.61 ms each, 0 torn, 0 no answer.

## 2026-12-14: #69 ESC1 start-up Vbus read (env esc1_vbus, 12 V off, ST-Link USB only, motor never enabled)
- Env esc1_vbus (esc1_charac + BENCH_ESC1_VBUS), foc-testbench d2597c3, cloud build 49346527516, flashed with OpenOCD
  (probe 0669FF485671664867233960, COM8). Arduino-FOC d0f4aa38, drivers 624b9125.
- Vbus read once at start-up only (A_VBUS, gain 187/18): no regular ADC read for the G4 in this library commit, so no
  runtime read. 3.47 V read with USB only (pin floating/back-fed: artifact, below the 8 V flash threshold).
- Dead-time comp D 0 (as built). Currents at rest ia -0.027, ib -0.022, ic -0.046 A (sd 0.04): start-up analogRead did
  not disturb the current-sense calibration at rest. Loop 32.3 us. dbg_snap 993 snapshots, 0 torn.
- To do with the 12 V on: check the read is ~12 V and currents/loop are unchanged.
- Same day, 12 V on (Candas powered it; read-only, no flash, motor disabled, ME0 before/after): reset via OpenOCD,
  start-up Vbus 12.10 V (dbg.vbus 12.098) vs 12.04 V multimeter (+0.5 %, gain 187/18 OK). Rest currents (225
  dbg_snap, 1 s) ia -0.041, ib -0.045, ic -0.039 A, sd 0.039: same as USB only within one sd. Loop 32.2 us.
  dbg_snap 551 reads, 0 torn; raw dbg reads all torn as before.

## 2026-12-14 evening: #69 ESC1 charac_run all with dbg snapshots (12 V, owner at the bench, go typed)
- Env esc1_vbus (d2597c3, cloud 49346527516, not reflashed), charac_run.py from branch claude/project-thread-qutg9d,
  `--env esc1_vbus --port COM8 all`, same arguments as the afternoon run. 0 torn reads (dbg_snap). ME0 at the end, no
  fault. Raw files on the Vaio: data/2026-12-14/esc1_vbus_snap.log / .json (not committed).

| | snapshots | afternoon (torn reads) | DE-5000 |
|---|---|---|---|
| R [Ohm] (incl. MOSFET + shunt) | 0.1475 | 0.1521 | 0.155 (motor only) |
| Ud [V] / DT knee [A] | 0.262 / 0.698 (i0 0.317) | 0.254 / 0.672 (0.305) | |
| KV / Kt [Nm/A] | 16.91 / 0.4889 | 16.97 / 0.4873 | |
| L [mH] | 0.344 | 0.369 | 0.370 |
| tc [Nm] / B [Nm s/rad] | 0.1949 / 0.00324 | 0.1947 / 0.00287 | |
| fitted read delay | 50 us | 340 us | |
| |E| residual | 0.23 % | 0.48 % | |

- Read delay 340 -> 50 us: the afternoon delay was the torn reads, as expected; fit residual halved. KV, Kt, tc
  unchanged. L now -7 % vs DE-5000 (L and delay are fitted together; afternoon match was partly luck). R below the
  motor-only DE-5000 value although MOSFET + shunt should add: points to an ESC1 current gain ~5 % high (unchecked
  against a multimeter). B +13 %: to repeat.

## 2026-12-14 night: #69 F103 6427 charac_run with dbg snapshots (26 V, owner at the bench, go typed per test)
- dt_f103_6427_cal from 3e4ebd2 (cloud 49344078132, not reflashed), Vbus 26.08 V, 0 torn reads, no fault. Raw files on
  the Vaio: data/2026-12-14/charac_cal_6427_snap.* and openloop_f103_6427.*.
- `all` (--imax 1.1 --dt-imax 1.5 --coast-id 0.74, as on 14/12): R 0.1813 (14/12 0.1801), Ud 0.381 V, DT 0.276 A,
  KV 17.58 (17.86), Kt 0.4703, tc 0.1704 (0.1683), B 0.00345 (0.00317), J 0.00528 (0.00525), breakaway 0.1825 Nm,
  zero -0.1 deg el. Snapshots change nothing beyond 2 % (B +9 %): the F103 vs ESC1 / DE-5000 gaps (R +17 %, KV +4 %,
  tc -13 %) are not the torn reads.
- `openloop --dt-json` (current mode, as on the ESC1): not usable, KV 15.75, L 0, B < 0, delay 0, residual 5.3 %;
  current in the open-loop frame 0.68 x the setpoint. Cause: the F103 has two shunts and reports ic 0; ol_point took it
  as a measured 0 (2/3 of the current). Fixed in 267b703 (ic = -ia - ib when ic is all 0). F103 model
  (simfw_f103_combo, gaina -0.029 gainb -0.056, KV 16.97, tc .186, B .00273, Ld/Lq .358/.430): KV 16.84, tc 0.177,
  B 0.00270, L 0.290 mH, delay 290 us (old sim binary, no dbg_snap). To redo on the board.
- Board openloop redone with 267b703 (go typed, same arguments): current in the open-loop frame 0.70 / 1.00 / 1.30 A
  (id <= 0.03 A). KV 16.87, Kt 0.4901, L 0.401 mH, tc 0.1849, B 0.00303, read delay 280 us (F103 loop ~500 us
  running), residual 0.44 %. Raw: data/2026-12-14/openloop_f103_6427_ic.* on the Vaio.
- Same method on both boards: KV F103 16.87 / ESC1 16.91 (-0.2 %), Kt equal, tc -5 %, B -6 %. The F103 KV 17.58-17.86
  and tc 0.170 come from the hall based steps (fluxzero / friction), not from the board voltage scale: KV 16.9 is the
  motor value; the hall step method is the open question (KV +4 %, tc -8 %). L 0.401 vs DE-5000 0.370 (+8 %).

## 2026-12-15: #69 why the F103 hall steps read KV +4 % (virtual bench, no board)
simfw_f103_combo (Arduino-FOC d0f4aa3 + b691018, drivers 624b912; model = reference motor KV 16.97, R .155,
Ld/Lq .358/.430), `gaina=-0.029 gainb=-0.056` (= env _cal), charac_run.py with the board arguments (--imax 1.1
--dt-imax 1.5 --coast-id 0.74), fluxzero with D0.381 DT0.276 (the board's deadtime fit). Board: fluxzero KV 17.58 /
17.86, openloop 16.87 (ESC1 16.91).
| model change | fluxzero KV | openloop KV (3 currents, --imax 1.5) |
|---|---|---|
| none | 17.00, 16.88 (run to run +-0.7 %) | 16.80 |
| h5 +0.05 (5th back-EMF harmonic) | 17.37, 17.41 | 16.74 |
| h5 -0.05 | 16.72 | 16.88 |
| h5 +0.08 / +0.10 / +0.08 with h7 +0.03 | 17.40 / 17.31 / 17.43 | |
| h7 +0.05 | 16.89 | |
| no dead time (tsw -0.625 us, coss 0, D0): h5 0 / h5 +0.05 | 16.97 / 16.99 | |
| D0 (dead time uncompensated): h5 0 / +0.05 | 16.82 / 17.31 | |
| tsw 0.6 us (D0.51) / coss 1.5e-8 / D0.30 (under-compensated), h5 0 | 16.90 / 16.93 / 16.91 | |
- **A 5th back-EMF harmonic biases fluxzero through the dead time** (+2.2 % at h5 +5 %, saturating near +2.5-3 %;
  none without dead time). The dead time alone, its size or a wrong D do not. Subtracting the deadtime-fit loss per
  read (as openloop does) does not remove it (17.31 -> 17.26). The 6th harmonic of uq in the coasts cannot measure h5
  (the 6th ripple of the angle estimate dominates).
- openloop with the 3 default currents is insensitive (16.74-16.88). With 2 currents (`all`-like --imax 1.1, 0.7 /
  1.0 A) it reads low: 16.75 (h5 0), 16.56 (h5 0.08, L 0): not a drop-in replacement for fluxzero in `all`.
- `all` (h5 0 / 0.08): fluxzero KV 16.95 / 17.48, tc 0.180 / 0.182 (true 0.186: the -3 to -5 % residual current gain
  of the _cal env), B 0.00273 / 0.00428 (+57 % with h5).
- Board reading: h5 explains up to ~+3 % of the +4 %; the rest is within the board's fluxzero spread (17.58 / 17.86).
  Decisive check without power: line-line back-EMF on a scope with the wheel turned by hand (KV and h5 at once).
- charac_run.py now saves the fluxzero coasts (`<out>_coasts.npz`: t, velocity, iq, id, uq, ud, hall count,
  electrical angle, ia, ib) for a later look at the fit.

## 2026-12-15 morning: #69 6427 back-EMF on the scope (no power, phases unplugged from the board)
Rigol DS1104Z (fw 00.04.05.SP2) over LAN SCPI from the Vaio (169.254.58.172:5555, link-local on the USB-Ethernet
adapter), new script tools/bemf_capture.py on the Vaio (not committed yet). Probe grounds on phase C, CH1 A, CH2 B
(x10), 2 V/div, 1 MSa/s, 0.6 s; wheel turned by hand. Raw: C:\Dev\data\2026-12-15\bemf_1.csv on the Vaio.
- 6 clean cycles at 6.7-10.3 Hz electrical (0.45-0.7 turn/s), ~2.5 V peak line-line.
- Line-line peak 0.250-0.258 V/Hz, the same on AC, BC, AB and cycle to cycle -> KV = 4 f / V_peak_ll = **~15.7**
  (openloop F103 16.87, ESC1 16.91; fluxzero 17.58). Not trusted yet: 2 V/div for 2.5 V peak (8 bit, ~3 % per LSB
  step of the peak), scope gain and x10 probes unchecked.
- **h5 0.3-1.6 %** (nearly sinusoidal; h2/h3 = the speed changing within a cycle). With the model's sensitivity
  (+2.2 % KV at h5 5 %) this is at most +0.8 % on fluxzero: the 5th harmonic does NOT explain the +4 %.
- Next: same capture at 500 mV/div, faster turn, and the scale checked on a known voltage (scope vs multimeter).
- Same morning, second capture bemf_2.csv at 1 V/div (one clean cycle, 8.98 Hz): line-line peak AC 2.33, BC 2.32,
  AB 2.29 V = 0.259 / 0.259 / 0.255 V/Hz; h5 -0.7 / -0.9 / -1.5 %, h7 -0.5 / -0.9 / -0.7 % (flattened tops); raw KV
  15.44 / 15.46 / 15.68.
- Scale check on the scope's probe compensation output (3 V nominal, x10 probes): CH1 3.262 V, CH2 3.287 V (+8.7 /
  +9.6 %). **Corrected KV 16.8 (AC), 16.9 (BC), ~17.1 (AB)** = openloop F103 16.87 / ESC1 16.91. To confirm with a
  multimeter (the compensation output is not a calibrated reference). KV 16.9 is the motor; fluxzero's 17.58 (+4 %) is
  not explained by h5 / h7 (about -1 %): cause still open.

## 2026-12-16: #90 AMC1301 module at no load on the scope; scope found out of calibration, fixed by Self-Cal
Scope only, nothing sent to the board, no motor, no current. Rigol DS1104Z (fw 00.04.05.SP2, *IDN? OK over LAN
169.254.58.172:5555), CH1-CH3 on OUT1-OUT3 of the 3-channel AMC1301 module (vendor picture: VIN 2.3-12 V, 5 V here;
isolated supply and shunt per channel; AMC1301 x8.2 then AD8605 x1 around a 1.65 V reference; typical output offset
+/-1.92 mV), input terminals open (= zero current). Probe ratio x1 on the scope, BW limit off, auto sweep, stopped, RAW read.
- **Before Self-Cal the scope read wrong and scale-dependent**: 2.40 / 2.68 / 2.61 V at 0.5 V/div, 2.77 / 3.08 / 2.95 V
  at 1 V/div, while the owner's multimeter read **1.64 V**. Owner ran Utility > Self-Cal (scope unused for 2-3 years).
- **After Self-Cal**, DC, 50 mV/div offset -1.65 V (5 MSa/s, 12 kpts): mean **1.644 / 1.646 / 1.644 V** (multimeter 1.64;
  1.620-1.658 V at 0.2-1 V/div, within the 8-bit step). Offset vs 1.65 V: -6 / -4 / -6 mV.
- Noise, AC coupling 10 mV/div: sd **1.9 / 2.1 / 1.8 mV**, pp **9 / 14 / 9 mV** (DC 50 mV/div: sd 2.9 / 2.0 / 3.6 mV).
- Conclusion: module OK at no load. Every scope voltage before 2026-12-16 is suspect, including the 2026-12-15 back-EMF
  KV check (#81: its +9 % scale correction holds only at the scale where it was measured): redo it. The open-loop
  KV 16.9 (two boards) does not use the scope and stands.

## 2026-12-16: #81 KV from a free coast back-EMF, script on the virtual bench (no board)

New tool `tools/bemf_coast.py` (board + Rigol) and a virtual Rigol in simfw (`scpi=<port>`, `test_native/benchfw/vscope.h`).
Sequence per run: velocity mode to 10 rad/s (MLC 1.5 A, XH1), scope armed (single, trigger on unused CH4, trigger at
the right edge, 12 x 50 ms), ME0, `:TFOR` 0.45 s later: the capture holds 0.15 s of PWM then the whole coast. Analysis:
last PWM edge + 5 ms, zero crossings of AC / BC / AB (one per 60 deg el.) -> angle and speed, per electrical cycle
least squares v = we (fundamental + h5 + h7) + c -> KV = 60 / (2 pi pp K). Library: combo (d0f4aa3 + b691018),
drivers 624b912, `simfw_f103_combo` (F103 profile, reference motor KV 16.97), 2 runs per direction.
- A free coast from 10 rad/s lasts ~0.22 s: **~3.5 electrical cycles** (23 -> 5.5 Hz, 18-19 crossings, 2-3 windows);
  from 8 rad/s ~2 cycles (dry friction tc/J ~32 rad/s^2; the turns grow with the square of the speed).
- Model KV 16.97, scope noise 0.01 V: KV **16.970 / 16.973 / 16.970** (AC / BC / AB, sd 0.002-0.005 over 4 coasts).
- h5 +5 %, h7 -2 %, noise 0.05 V: KV **16.973 / 16.970 / 16.972**, h5 read 5.0 %, h7 2.0 %: the harmonics do not bias it.
- Hall cross-check (board-time edges vs scope speed, best offset): ratio 1.0036 (sd 0.0007) and 1.0055 (sd 0.0020),
  rms 0.1-0.2 %: within the hall edge errors of the F103 model.
- Bench wiring (owner, 16/12): probes on the phases to the board ground (a probe ground on a phase would earth it
  while the board drives): CH1 yellow = A, CH2 blue = B, CH3 green = C, one ground clip. Script and virtual scope
  changed to phases to ground (lines by difference, ranging coast first for the unknown star point). Sim, star point
  11.3 V, h5 3 %, noise 0.03 V: ranging coast found 11.30 V -> 2 V/div; KV **16.969 / 16.973 / 16.978**, hall ratio
  1.0006 (sd 0.004). AB only (two channels): 16.99 on one coast.
- Not checked by the sim (board only): the real Rigol's `:TIM:MAIN:OFFS` sign (-6 div = trigger at the right edge),
  trigger on a hidden CH4, `:TFOR` in single mode; the scope voltage scale (bemf_capture.py --auto at the same V/div
  vs the multimeter).


## 2026-12-16: #81 KV from the free coast back-EMF on the board (F103 6427, Rigol)

Board F103 6427, env dt_f103_6427_cal (cloud build 49344078132, flashed 14/12), 26 V (Vbus read 25.9-26.1), wheel free,
owner at the bench. `tools/bemf_coast.py` at 94e9332 (CH4 displayed: the DS1104Z ignores a trigger source on a hidden
channel; first try, bemf_coast_2, triggered on the CH1 PWM before the cut), `--ip 169.254.58.173` (the scope took a new
link-local address after a power cycle), `--repeat 3`, 300 kpts. Probes x10, CH1 yellow = A, CH2 blue = B, CH3 green =
C, one ground on the supply minus. Spin-up: +-9.94 to +-10.04 rad/s, |iq| 0.37-0.45 A, |uq| 3.67-3.70 V (MLC 1.48 A,
PI 0.2/0.3). Each coast ~17 crossings, 2 windows, 22.5 -> 6 Hz el. Ranging coast: star point 1.30 V -> 2 V/div, offset -1.3 V.
CSVs on the Vaio: C:\Dev\data\2026-12-16\bemf_coast_3 (ranging) to _9 (+ _edges.csv).

| coast | KV AC | KV BC | KV AB | h5 / h7 % | star V | scope / hall speed |
|---|---|---|---|---|---|---|
| ranging (not counted) | 17.271 | 17.205 | 17.254 | 0.5 / 0.4 | 1.30 | 1.028 |
| +10 #1 | 17.318 | 17.247 | 17.281 | 0.6 / 0.2 | 1.26 | 0.977 |
| -10 #1 | 17.386 | 17.368 | 17.395 | 0.6 / 0.3 | 1.32 | 1.044 |
| +10 #2 | 17.272 | 17.242 | 17.300 | 0.6 / 0.3 | 1.23 | 0.968 |
| -10 #2 | 17.360 | 17.320 | 17.347 | 0.7 / 0.3 | 1.37 | 1.002 |
| +10 #3 | 17.340 | 17.297 | 17.317 | 0.7 / 0.3 | 1.30 | 1.009 |
| -10 #3 | 17.358 | 17.309 | 17.362 | 0.6 / 0.3 | 1.30 | 1.009 |

- **KV 17.32 rpm/V** (AC 17.339 sd 0.036, BC 17.297 sd 0.043, AB 17.334 sd 0.039, 6 coasts). Backward +0.4 % vs forward
  (17.37 / 17.30). Scope / hall speed 1.001 (sd 0.025): the frequency side is right.
- vs open loop KV 16.87 / 16.91 (F103 / ESC1, 14/12): **+2.5 %**; vs F103 fluxzero 17.58-17.86: -1.5 to -3 %.
  h5 0.6-0.7 %, h7 0.3 %: the harmonics do not explain either gap.
- The scope's vertical scale at 2 V/div offset -1.3 V is not checked against the multimeter yet (Self-Cal 15/12 put it
  within the 8-bit step at 0.05-1 V/div, x1): next step before concluding.

## 2026-12-16: #81 scope gain check for the back-EMF KV (Rigol DS1104Z, scope only)

Probes x10 on the lab supply set to 8 V (owner's multimeter **8.05 V**), then on the probe-compensation output (1 kHz
square, multimeter DC 1.47 V = mean, duty 0.500). Means of 3 captures (identical within 0.5 mV), 300 kpts.
- At the coast setting (2 V/div, offset -1.3 V): CH1 7.949 V (0.987), CH2 7.960 V (0.989), CH3 7.857 V (0.976).
  With the 0 V level of the compensation square: gain **0.987 / 0.989 / 0.988**, offset 0 / 0 / -0.10 V (one step).
- 5 V/div offset 0: 0.978 (CH1, noisier) / 0.995 / 0.998. 1 V/div on the 1.47 V mean: 0.996 / 0.997 / 0.985.
- The scope reads the coast voltages 1.2 % low, so the back-EMF KV reads 1.2 % high (offsets cancel: the fit has a
  constant and the lines are differences): **corrected KV 17.32 x 0.988 = 17.11 rpm/V**, +1.3 % over the open loop
  16.87 / 16.91 (multimeter ~0.5 %, scope gain known to ~0.3 %).

## 2026-12-16: #81 fast free coasts on the virtual bench (20 rad/s)

New env dt_f103_6427_cal_fast (FOC_VOLTAGE_LIMIT 7.5 V, VELOCITY_LIMIT 20, OVERSPEED_RAD_S 25; current limit and cuts
unchanged); bemf_coast.py `--vlimit`, timebase from the speed (0.1 s/div at 20 rad/s). Sim: simfw_f103 built with the
same three defines (combo d0f4aa3 + b691018, drivers 624b912), star point 1.3 V, h5 0.6 %. Spin-up 20.1 rad/s with
iq 0.70 A, uq 6.97 V (limit 7.5). Coast 47 -> 7.6 Hz el., 72 crossings, 11 windows (vs 2-3 at 10 rad/s): KV
16.971 / 16.972 / 16.970 (model 16.97), slope vs frequency -0.000 to +0.001 %/Hz, hall ratio 1.0013.

## 2026-12-16: #81 fast free coasts on the board (F103 6427, 20 rad/s, Rigol)

dt_f103_6427_cal_fast (cloud 49770471050 = 8b956d7), flashed under 26 V with the motor disabled (owner's rule change,
0124fd4). Probes x10 on A/B/C, grounds on the supply minus. Watching CH1/2/3 (5 V rising edge) through three resets:
the bench setup switches all three phases together for 2.0 s (0 <-> 26.8 V, 60 us period, ~49 %, identical within the
edges: current-sense offsets with the driver on), then 0 V; nothing before the firmware starts.
`bemf_coast.py --speed 20 --vlimit 20 --repeat 3` (owner at the bench, 26 V): before ME0 +-20.0-20.1 rad/s, iq 0.44 A,
uq 6.8 V (limit 7.5). Each coast 46 -> 7 Hz el., 68-69 crossings, 11 windows (vs 2-3 cycles at 10 rad/s). The scope
ranged to 5 V/div offset -2.3 V, not calibrated then: raw KV 17.30 (AC 17.285, BC 17.332, AB 17.282).
- 5 V/div calibration (tools/rigol_cal.json): lab supply 26.1 V (owner's multimeter) at offsets -15 / -10 V, zero with
  the tips on their ground clips: gain **0.989 / 0.998 / 0.992** (+-0.3 %, 8-bit step 0.2 V), zero -0.05 / -0.08 / 0 V.
- Re-analysed with the calibration (`--csv bemf_coast_10..16.csv --cal-vdiv 5`, 7 coasts incl. the ranging one):
  **KV 17.17 rpm/V** (AC 17.137 sd 0.043, BC 17.207 sd 0.066, AB 17.174 sd 0.014). Slope vs frequency -0.035 to
  +0.016 %/Hz (no speed dependence over 7-46 Hz); h5 0.5-0.7 %, h7 0.2 %; star point 2.3 V; scope / hall speed 0.9986
  (forward ~1.004, backward ~0.995: hall offset, not the KV).
- vs 10 rad/s at 2 V/div corrected 17.11: +0.4 %, within the two calibrations. vs open loop 16.87 / 16.91: +1.6 %.
  Captures C:/Dev/data/2026-12-16/bemf_coast_10..16.csv (+ _edges), Vaio.

## 2026-12-16: #84 step 1+3, current sense offset drift from a true cold start (F103 6427, 26 V)
Board 6427 off since the day before (cold), MCU unpowered too (no 3.3 V from the ST-Link), so the firmware's start-up
offset calibration ran with the bus present (no SWD reset). dt_f103_6427_cal 3e4ebd2 (cloud 49344078132), flash compared
with the ELF (13.6 kB identical). Owner at the bench, go typed for this test. Power-on 09:56:46 (UTC+1), board seen 0.3 s
later, first point 6-12 s. `offset_drift.py --mode both --minutes 15 --period 15` (zero = motor enabled at 0 V open loop,
real current 0; off = driver disabled). Vbus not in dbg in this firmware (NaN). Raw on the Vaio (not committed):
`C:\Dev\foc-testbench\data\2026-12-16\offset_drift_cold_both.csv`.

| t | ia zero | ib zero | ia off | ib off [mA] |
|---|---|---|---|---|
| 6-12 s | -29.2 | -29.0 | -8556 | -8080 |
| 1 min | -27.4 | -27.5 | -8630 | -8148 |
| 2 min | -28.4 | -31.2 | -8631 | -8144 |
| 5 min | -36.0 | -35.8 | -8618 | -8148 |
| 10 min | -39.4 | -37.7 | -8625 | -8149 |
| 15 min | -42.4 | -37.9 | -8598 | -8130 |

- Zero: the offset error is already -29 mA on both phases right after the start-up calibration (calibration residual,
  same sign and size as 12/08 "-0.021 / -0.025 after a reflash"). Thermal drift then -13 mA (ia) / -9 mA (ib) over
  15 min, mostly between 2 and 8 min, flat within +-3 mA after ~8 min. Per-point scatter +-1.8 mA.
- Off: ~-8.6 A (R_ds_on, MOSFETs off), one spike to -8.92 A at 19 s, flat within +-20 mA from 30 s, no trend.
- Supply current read by the owner after the run, driver disabled: 61 mA (13/12: 65 mA disabled).
- Conclusion: at cold start the drift is small (~10 mA, < 1/4 LSB step of ~40 mA); the calibration residual (-29 mA)
  matters more. Consistent with 13/12 (-0.05 to -0.06 A after 5 min, which started warm).

## 2026-12-16 afternoon: #84 origin of the start-up offset error (XZ replay of the calibration, F103 6427, 26 V)
New bench command `XZ` (replays LowsideCurrentSense::calibrateOffsets with the motor disabled: driver enabled, 3 phases
at 50 %, 2000 reads 1 ms apart) and `tools/recal_test.py` (0 V reading before / after XZ, 5 passes, 4 s each), checked
on the virtual bench (simfw f103, d0f4aa3 + drivers 1f67e02). Board: dt_f103_6427_cal 7bca4f2 (cloud 49796161653),
flashed 13:30:09 under 26 V (bus switched on ~13:29, board warm from the morning), test 13:31:52 (~100 s after the
flash, so ~1.5 min after the start-up calibration). Owner at the bench, go typed. Raw on the Vaio:
`C:\Dev\foc-testbench\data\2026-12-16\recal_test.csv`.

| pass | before ia / ib [mA] | XZ shift a / b [mA] | after ia / ib [mA] |
|---|---|---|---|
| 0 | -33.2 / -30.9 | +34.4 / +34.6 | +2.6 / +5.5 |
| 1 | +1.1 / +2.3 | -2.0 / -2.5 | -0.6 / +3.1 |
| 2 | -2.7 / -0.7 | +0.3 / -0.7 | -3.9 / -1.9 |
| 3 | -3.6 / -3.5 | -0.5 / +0.1 | -9.5 / -3.5 |
| 4 | -11.7 / -6.1 | +15.7 / +1.4 | +7.3 / -4.5 |

(+-1.7 mA per reading.)
- **The start-up error (-33 / -31 mA, as this morning's -29) is not the method**: the same calibration replayed later
  removes it (+34 mA on both phases, first XZ) and leaves the 0 V reading within +-10 mA; later XZ move 0-2 mA
  (pass 4 ia 16 mA).
- So something differs 1-3 s after the MCU reset, not after the board power-on: here the bus and board had been on
  ~40 s before the flash reset, and this morning's cold start gave the same error. Not found yet (ADC right after its
  self-calibration, first seconds of PWM / gate drivers, ...).
- The "before" readings slide towards negative over the passes (0 -> -12 mA on ia in 60 s): warming by the enabled
  readings (~5 s each), not separated.

## 2026-12-16 afternoon: #84 start-up offset error after an MCU reset only, ADC self-calibration replay (F103 6427, 26 V)
dt_f103_6427_cal e171fa4 (cloud 49798762122): new `XZ1` (HAL_ADCEx_Calibration_Start with timers paused, injected
restarted, then the XZ offsets) and `XZR` (NVIC_SystemReset, motor disabled); `recal_test.py --reset`. 26 V on
throughout (no power cycle), owner at the bench, go typed. Firmware answers ~3.1 s after XZR. Raw on the Vaio:
`C:\Dev\foc-testbench\data\2026-12-16\recal_test_reset.csv`. Times from the reset; XZ runs right before the reading,
2 s long; each reading = 1 s + 4 s at 0 V enabled; +-1.7 mA per reading.

| step | XZ shift a / b [mA] | reading ia / ib [mA] (t from reset) |
|---|---|---|
| A0: reset, XZ at ~3.5 s | +26.7 / +27.8 | -1.0 / +1.6 (13.6 s) |
| A1: reset, XZ at ~3.5 s | +29.6 / +27.7 | -5.5 / -3.2 (13.8 s) |
| B: reset, start-up reading | - | -31.7 / -24.1 (10.6 s) |
| B: XZ | +23.4 / +24.4 | -10.1 / -3.6 (18.9 s) |
| C: XZ1 (ADC cal + offsets) | +16.4 / +12.6 (HAL 0) | +6.5 / +6.5 (27.3 s) |
| C: XZ | -3.8 / -2.2 | +2.1 / +4.0 (35.7 s) |
| C: XZ1 | -4.2 / -5.6 (HAL 0) | -3.1 / -1.3 (44.0 s) |

- **A reset alone brings the error back** (-32 / -24 mA at 10.6 s, XZ at ~3.5 s shifts +27 / +28 mA): it is tied to
  the MCU reset, not to powering the board.
- **Most of it is gone by ~4-6 s after the reset**: a calibration there leaves ~0 / -5 mA. The start-up calibration
  (1-3 s after reset) sees a zero ~30 mA higher (raw ADC) than a few seconds later.
- A smaller part (~10-15 mA) keeps moving for ~20-25 s (B, first XZ1), then the offsets stay within +-5 mA. Possibly
  driven by the 0 V readings themselves (switching), not separated.
- **The ADC self-calibration plays no visible role**: XZ1 (HAL status 0) moves the offsets like XZ at the same time.
- Next: start-up calibration delayed (e.g. 5 s after reset) to see whether the error goes away without XZ.

## 2026-12-16 afternoon: #84 start-up offset error, builds with a changed start-up (F103 6427, 26 V)
Owner at the bench, one go line per build. `recal_test.py --startup 3` (each: XZR reset, 0 V reading = start-up error,
XZ, 0 V reading; +-1.7 mA per reading). Raw on the Vaio: `C:\Dev\foc-testbench\data\2026-12-16\recal_startup_*.csv`.

| build (commit, cloud run) | start-up change | start-up ia / ib [mA] (3 resets) | XZ shift a / b [mA] |
|---|---|---|---|
| _predelay (67d70ee, 49800586556) | MCU idle 5 s before driver / ADC init | -27..-39 / -28..-31 | +33..+44 / +34..+42 |
| _swdelay (67d70ee, 49800586556) | driver switching 50 % for 5 s before ADC init | -35..-43 / -27..-35 | +33..+45 / +29..+32 |
| _novbus (144a14a, 49802411534) | no run time Vbus regular conversion on ADC1 | -32..-41 / -30..-32 | +33..+44 / +30..+41 |
| **_recalend** (261b45c, 49803317112) | offsets calibrated again (as XZ) at the end of the setup | **-4..+1 / -3..+3** | **0..+2 / -3..+2** |

- Not the time since reset, not the gate drivers / PWM start, not the run time regular conversion.
- **A second calibration at the end of the setup removes the error.** So something between the library calibration
  (in `currentSense.init()`) and the end of the setup changes the zero by ~30 mA on both phases: `motor.init()` (driver
  enabled ~1 s at 0 %), `initFOC()`, sensor init... Not found in the code yet; next: bisect by moving the replay.
- `recal_test.py` fixed (cbbd541): after a reset it waits for a command reply (the first _recalend try stopped before
  any motor command because dbg.magic is set before the end of the setup).

## 2026-12-16 afternoon: #84 cause found: the library calibration's first read is 0 V (F103 6427, 26 V)
Owner at the bench, campaign go for recal_test / reflashes, separate go for zero_trace and libfix. Raw on the Vaio:
`C:\Dev\foc-testbench\data\2026-12-16\recal_points*.csv`, `zero_trace_*.csv`, `recal_startup_libfix.csv`.
- **Bisection** (`dt_f103_6427_cal_recalpt`, cbf972a / 3fc8d34, `XZP<n>` in BKP DR1 + XZR, `recal_test.py --points`),
  start-up error ia / ib [mA] with the calibration replayed at point n: none -30 / -29, -28 / -25; 1 (right after the
  library calibration) +35 / +36, +35 / +33, +32 / +32; 5 (after observer.init) +12 / +12; 6 (after hall.init) -2 / +1;
  7 (after hall interrupts) -5 / -1; 2 (before motor.init) +2 / +2, +11 / +13; 3 (after motor.init) +2 / +2; 4 (end)
  -7 / -5. Not one code step: a replay within a few ms of the driver disable / enable (points 1, 5, 2) comes out high
  (not explained, a few off-state reads after the enable?), later ones ~0.
- **Zero trace** (`dt_f103_6427_cal_zerotrace`, 9cd05e1, `tools/zero_trace.py` 490e7ac): reading with the library
  offsets, 100 ms chunks over 12 s right after the library calibration, driver at 50 %, motor disabled: **-30 mA flat
  from the first 0.5 s** (4 runs, -27 to -36 mA; with or without SWD activity during the trace). The zero does not move:
  the library calibration itself is wrong.
- **Cause**: `LowsideCurrentSense::calibrateOffsets()` reads before waiting; right after `_driverSyncLowSide` the first
  injected conversion is not done, `_readADCVoltageLowSide` returns `adc_val[]` (initialised to 0, all STM32 families)
  or JDR (0): one 0 V read among 2000 = 1.65 V / 2000 = 0.8 mV, ~1 LSB, ~30 mA with the 6427 gain, same on both phases.
- **Fix** (Arduino-FOC fork candas-agent claude/project-thread-i7z6kj, d0f4aa3 + 8ff17e1: `_delay(1)` before each read
  instead of after), env `dt_f103_6427_cal_libfix` (92e5370, cloud 49810135126), `recal_test.py --startup 3`: start-up
  error **-2 / +3, +8 / +3, 0 / +2 mA** (was -27..-43), XZ shift <= 10 mA (was 23-44). Left: +-10 mA scatter from one
  calibration to the next (also seen after XZ).

## 2026-12-16 afternoon: #94 calibrateOffsets first read, A/B on the ESC1 (USB only, 12 V off)
Owner go for recal_test #94 (ESC1 on the ST-Link USB, 12 V off, motor never enabled). Cloud build 49814111321
(foc-testbench d0ff019): `esc1_cal94_base` (= esc1_vbus, Arduino-FOC d0f4aa3) and `esc1_cal94_fix` (d0f4aa3 + 920f5d0,
one `_delay(10)` before the calibration loop, candas-agent claude/project-thread-6ukxhe). `recal_test.py --port COM8
--startup 10 --xz-only`: XZR reset, then XZ (same calibration with the board settled); start-up error = minus the XZ
shift. Raw on the Vaio: `data/2026-12-16/cal94_esc1_base.csv`, `cal94_esc1_fix.csv`.
- **base**: ia **-42.3 mA** (-58.2..-26.0, sd 11.4), ib **-42.8 mA** (-53.8..-33.7, sd 6.3)
- **fix**: ia **-3.4 mA** (-14.1..+8.4, sd 8.5), ib **-5.2 mA** (-19.5..+6.3, sd 6.5)
- The bias goes away on the G431 at 170 MHz too (F103 at 64 MHz: -30 mA -> ~0): MCU speed does not protect, the first
  read comes a few us after the timers restart, before the first PWM-triggered conversion. Left: reset-to-reset
  scatter, sd ~7-9 mA (F103 +-10 mA). esc1_cal94_fix left flashed.

## 2026-12-16 afternoon: #94 calibrateOffsets first read, ESC1 A/B under 12 V (motor connected, wheel still)
Same builds and tool as the USB run above (cloud 49814111321, `recal_test.py --port COM8 --startup 10 --xz-only`),
owner at the bench, one go per build, 12 V / 1 A limit, Vbus read 12.10-12.14 V, another motor than the 6427 (wheel
still, motor never enabled). Raw on the Vaio: `data/2026-12-16/cal94_esc1_{base,fix}_12V.csv`.
- **base**: ia **-47.1 mA** (-65.3..-28.9, sd 10.1), ib **-42.0 mA** (-47.4..-37.9, sd 3.3)
- **fix**: ia **-8.3 mA** (-16.9..+8.2, sd 8.5), ib **-8.6 mA** (-17.1..+0.3, sd 6.5)
- Fix effect (base - fix): 39 / 33 mA under 12 V, 39 / 38 mA on USB: the same one-LSB bias with and without switching.
  Left under 12 V: about -8 mA start-up vs settled (USB -3 / -5), not explained (switching, warm-up, or the driver
  re-enable effect of #84); goes with the reset-to-reset scatter topic, not with this fix. esc1_cal94_fix left flashed.

## 2026-12-16: #92 fluxzero on the model with the reference KV 17.17 (virtual bench, no board)
Same build and arguments as 2026-12-15 (simfw_f103_combo, --imax 1.1 --coast-id 0.74, D0.381 DT0.276), `kv=17.17`:
- reference: fluxzero KV **17.19** (exact); R 0.19 in the model (firmware unchanged): 17.17 (no effect).
- model bus 25.0 V with the firmware at SUPPLY_VOLTAGE 26: 16.43 (-4.3 %, the voltage ratio): a bus scale error moves
  fluxzero and openloop alike, so it cannot explain the board's gap between them (fluxzero +2.4 to +4 %, openloop
  -1.6 %). Earlier on the model: dead time size, a wrong D and h5 at the measured -1 % give at most ~1 %.
- The gap is specific to the board's hall coasts: next, fluxzero alone on the board with the raw coasts saved.

## 2026-12-16: #92 cause of the fluxzero KV gap found: Windows time stamps (board 6427, 26 V, owner at the bench)
- Board: dt_f103_6427_cal 3e4ebd2 reflashed (cloud 49344078132, magic 0xf0cdb007, Vbus 26.16 V), `fluxzero --imax 1.1
  --coast-id 0.74 --setup D0.381,DT0.276`, tools/charac_run.py of 9ae6039: **KV 17.94**, Kt 0.4610, zero -1.4 deg el.,
  L 1.83 mH, 182 edges; ME0, no fault. Data data/2026-12-16/fluxzero_6427{.json,_coasts.npz} (69838e2).
- The read times of the coasts move in 15.6 ms steps (78 of 105 intervals are 0, the rest 15.6 ms): `time.time()` on
  Windows. The fit integrates uq over these times and places the hall edges with them.
- Same 15.6 ms rounding applied to model coasts (kv 17.17, reads every 1, 1.5 or 3 ms): KV 17.1-17.2 -> **17.6-19.2**
  depending on the phase of the clock; spreading the reads of each tick evenly brings them back to 16.7-17.6.
- Board coasts with the reads spread evenly over each tick: **KV 17.13** (reference 17.17, #81). The fluxzero gap
  (+2.4 to +4.5 %, run to run 17.58 / 17.86 / 17.94) is this clock, not the method nor the board.
- Not tested and not needed: read rate (model with 1.5 / 3 ms reads: 17.11-17.23).
- Fix: charac_run.py uses time.perf_counter() everywhere (docs/pitfalls.md). Earlier F103 board results that took
  Kt from fluxzero (tc, B, J of 13-14/12) carry the Kt error: e.g. tc 0.170 x 17.58 / 17.17 = 0.174 Nm. openloop
  (means, no time stamps) is not affected; its -1.6 % is #93.
- Same afternoon, `charac_run all` with the fixed tool (f476312, perf_counter; same firmware, --imax 1.1 --dt-imax 1.5
  --coast-id 0.74), owner at the bench, go typed: R 0.1855 (fit 0.1966 - 0.0111), Ud 0.367 V, DT 0.277 A;
  **KV 17.51**, Kt 0.4722, zero -1.5 deg el., L 1.06 mH (177 edges); tc 0.1736 Nm (0.368 A), B 0.00283; J 0.00559;
  breakaway 0.2116 Nm (1.22 tc). ME0, no fault, Vbus 25.9 V. Read times 2.7-6.2 ms (median ~4), no 15.6 ms steps.
  Data data/2026-12-16/charac_6427_perf* (8bfc457).
- KV +2.0 % on the reference 17.17 (was +2.4 to +4.5 %). Spread of the method itself: model runs 17.11-17.23 for 17.17
  (16.88-17.00 for 16.97 on 15/12); dropping the first 20-80 ms of each coast moves the board result 17.24-17.49 and
  the model's 17.11-17.65 (few edges per coast, ~20). The rest of the gap is about twice the method's run-to-run
  spread: not resolved, more coasts per run (--coasts 4) would tell.
- With the reference Kt (17.17: 0.4816) the friction becomes tc 0.177 Nm, B 0.00289.
- Same afternoon, `fluxzero --coasts 4` (16 coasts, D0.367 DT0.277, same firmware and limits), go typed: **KV 17.28**
  (+0.6 % on 17.17), Kt 0.4785, zero -0.5 deg el., L 1.43 mH, 363 edges; ME0, no fault, Vbus 26.13 V. Data
  data/2026-12-16/fluxzero4_6427* (0cb9c26). With twice the coasts the gap falls within the method's spread: the
  fluxzero +2.4 to +4.5 % was the PC clock; one run of 8 coasts scatters by ~+-1.5 % (17.51 in `all` above).

## 2026-12-16: #92 fluxzero edge times from the board's edge log (virtual bench, no board)
charac_run.py fluxzero now reads the board's hall edge log during each coast (interrupt time stamps) and puts the
edges on the PC time axis of the reads (offset bounded by the reads before / after each counter change); --no-edge-log
for the old way. Model F103 KV 17.17, reads throttled to 4 ms like the board, 3 runs of 8 coasts, same coasts fitted
both ways: edge log 17.21 / 17.07 / 17.04, reads only 17.33 / 16.99 / 17.03. Spread about halved (+-0.5 %), mean
17.11 (-0.4 %). Read rate alone (1 / 1.5 / 3 ms on 15-16/12) did not change the spread: what is left comes from uq
itself over short coasts (~20 edges), probably not from the PC; a firmware-side integral of uq at each edge (idea of 16/12)
would likely gain little. Board check of the edge log path: next bench session.
- Board check of the edge log (same afternoon, `fluxzero --coasts 4`, go typed, data fluxzero_log_6427* 0a50401):
  tool printed KV 17.44, but the strict offset bound failed on several coasts (read latency jitter ~0.5 ms, one stray
  edge ~100 ms off on 3 coasts) and fell back to the reads. edge_offset now takes the median of the bounds' middles.
  Same coasts refitted: **edge log 17.59 (+2.4 %)**, reads only 17.49. Model with the median offset: 17.13 / 17.12 /
  17.09 (edge log) against 17.33 / 16.99 / 17.03 (reads), true 17.17: the edge log removes nearly all the spread.
- So the board keeps a real fluxzero bias of about +2 % (17.28 of the earlier 16-coast run was the reads' scatter).
  Hall sectors from the board edge log (cubic fit per coast): within +-1.4 deg el., as on the model: not the cause.
  Open: fluxzero +2.4 % and openloop -1.6 % on the board straddle the scope reference, on the model they agree within
  0.7 %. Next: openloop and fluxzero in one session, and the bus voltage at the inverter under load.
- **Correction (same evening, no board)**: the "stray edge ~100 ms off" came from the tool. Near standstill at the end
  of a coast the hall counter steps back and forth, so one counter value appears several times in the log; edges()
  kept the last time stamp of each value. It now keeps the first (`setdefault`). Same coasts refitted: board
  **edge log 17.14 (-0.2 % on 17.17)**, reads only 17.49; model 1 ms reads 17.06-17.10, 4 ms reads 17.09-17.13.
  So there is **no board-side fluxzero bias**: the +2.4 % above was this bug. fluxzero with the edge log measures the
  motor KV within the reference's +-0.7 %. #92's cause: PC clock (time.time 15.6 ms steps) and read time scatter,
  both removed by the edge log. The openloop -1.6 % stays open (#93).
- charac_run also reads the firmware's run-time bus voltage (`vbus_rt`, PC2 every 20 ms, calibrated) over SWD during
  fluxzero coasts and openloop points (printed, saved in the npz). The duty cycle still uses the fixed
  SUPPLY_VOLTAGE 26 V, so a sagging bus would scale the voltage seen by the motor: now visible in the logs.

## 2026-12-16 late afternoon: #94 final calibrateOffsets fix on the F103 6427 (26 V)
Owner at the bench, go for recal_test #94 F103. `dt_f103_6427_cal` from cloud 49834752814 (foc-testbench e1cee90,
Arduino-FOC bench/deadtime-compensation-dev 5cfdabf = d0f4aa3 + `_delay(10)` before the calibration loop), Vbus read
26.11 V, `recal_test.py --startup 5 --xz-only` (XZR reset, then XZ; motor never enabled). Raw on the Vaio:
`data/2026-12-16/cal94_f103_fix.csv`.
- start-up error ia / ib [mA]: +4.2 / +1.6, +2.2 / +0.5, +1.4 / +2.0, -5.6 / -5.1, -0.4 / -0.9
- ia mean **+0.4** (sd 3.7), ib mean **-0.4** (sd 2.9); without the fix -27 to -43 mA. Final form confirmed on the F103.

## 2026-12-16 late afternoon: #67 hall table and running hall edges of the F103 6427 with the calibrateOffsets fix (26 V)
Owner at the bench, one go per test. `dt_f103_6427_cal` from cloud 49834752814 (foc-testbench e1cee90, Arduino-FOC
bench/deadtime-compensation-dev 5cfdabf with the #94 fix), already flashed (magic checked), tools of 832b36b. Same
real current as the 13/12 table (1.5 A on the uncalibrated dt_f103 = ~1.1 A real). Raw on the Vaio:
`data/2026-12-16/hall_calib_6427_fix.csv`, `trace_6427fix_p2` / `_m2` (+ `_edges.csv`).
- **hall_calib.py** `--current 1.1` (Vbus 25.91 V, 24 transitions each way, halls A B C toggle, no fault):
  lower edge `{0, 206.9f, 331.5f, 268.0f, 89.4f, 148.8f, 28.4f, 0}`, width `{0, 61.1f, 56.9f, 63.4f, 59.4f, 58.2f,
  61.0f, 0}` (13/12: 204.9 / 333.1 / 271.0 / 87.6 / 143.0 / 30.5, widths 66.1 / 57.4 / 62.1 / 55.3 / 61.9 / 57.1).
  Grid offset 28.8 deg (28.4), **max edge error vs grid 2.7 deg el. (was 5.4)**, edge 1-3 spread 2.8 / 3.6 deg fwd /
  bwd (was 14). Forward - backward +42..+45 deg on every edge (rotor lag + hysteresis).
- **trace_run.py** `--dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20` (ST0, as 13/12) +
  `edge_spacing.py`: edge errors 0..5 [deg el.] +2 rad/s **+0.0 -0.4 +1.6 +0.7 -1.5 -0.6** (514 edges, sd 1.5-2.1),
  -2 rad/s **-0.3 -0.0 +2.1 +0.4 -1.6 -0.7** (512 edges, sd 1.5-2.0); 13/12: -2.8 +2.6 +6.8 +3.0 -3.7 -5.9. Max 6.8 ->
  2.1 deg, same shape both ways (remaining ~+-2 deg = hall placement, consistent with the edge-log +-1.4 deg).
  Speed per mechanical position pk-pk 2.9 % (+2) / 5.0 % (-2), one bump per wheel turn: mechanical.
- Conclusion: the once-per-electrical-turn ripple of 13/12 (and the irregular hall_calib table) came from the
  start-up current offset error; with the #94 fix both the drag table and the running edges are within ~2-3 deg of
  the 60 deg grid. The firmware table BENCH_HALL_TABLE (6427) still holds the 13/12 values.

## 2026-12-16 evening: #67 hall angle source at +-2 rad/s: ideal grid vs measured tables (F103 6427, 26 V)
Owner at the bench, one go per step. `dt_f103_6427_cal` (cloud 49834752814) for ST2 (table code, ideal 60 deg grid
offset 28) and ST1 (13/12 table); then `dt_f103_6427_cal_t16` (cloud 49844857169, 16/12 table above) for ST1 and a
repeat of ST2. Both with the #94 fix. `trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20`,
`ripple_stats.py` (after 2 s), `edge_spacing.py`. Vbus 26.1 V, no fault. Raw on the Vaio:
`data/2026-12-16/cmp_{grid,t13,t16}_{p2,m2}`, `cmp_grid2_p2` (+ `_edges.csv`); ST0 = runs of the entry above.

| run | iq mean [A] | iq sd | velocity sd [rad/s] | max edge error [deg el.] |
|---|---|---|---|---|
| ST0 (smoothing) +2 / -2 | +0.379 / -0.375 | 0.052 / 0.055 | 0.063 / 0.072 | 1.6 / 2.1 |
| ST2 grid +2 / -2 | +0.377 / -0.376 | 0.053 / 0.056 | 0.061 / 0.067 | 1.5 / 1.6 |
| ST1 table 13/12 +2 / -2 | +0.378 / -0.378 | 0.052 / 0.055 | 0.061 / 0.070 | 1.5 / 1.8 |
| ST1 table 16/12 +2 / -2 | +0.379 / -0.375 | 0.052 / 0.056 | 0.060 / 0.066 | 1.4 / 1.4 |
| ST2 grid again +2 | +0.379 | 0.053 | 0.064 | 1.5 |

- **No measurable difference** between the ideal grid and either measured table: the spread between sources is below
  the repeatability of one source (grid +2 twice: velocity sd 0.061 / 0.064). With the #94 fix the hall table brings
  nothing on this motor at 2 rad/s; the remaining ripple is current noise / regulation, not the hall angle.
- Velocity sd 0.06-0.07 rad/s (13/12 trace, same settings, ST0: 0.16) and iq sd 0.052-0.056 A real (13/12: 0.075 read
  = ~0.056 real): the #94 fix mostly removed the speed ripple, not the iq noise.
- Board left on dt_f103_6427_cal_t16.

## 2026-12-16 evening: #67 / #86 low speed redone with the calibrateOffsets fix (F103 6427, 26 V)
Owner at the bench, one go per test. `dt_f103_6427_cal` (cloud 49834752814: #94 fix, 13/12 hall table, SV5 fixes
eb35fdc / a950826) reflashed over `_t16` to compare with the 13/12 SV5 results. Vbus 26.1 V, no fault. Hall order
of `lowspeed_campaign.py` (FWD_SEQ 2,6,4,5,1,3) checked against today's table: matches the 6427. Raw on the Vaio:
`data/2026-12-16/xa_learn_test1.csv`, `ls_noxa_T2.csv`, `ls_noxa_T5.csv` (+ `_edges.csv`).

**XA learning** (`xa_learn.py --zero`, 2 rad/s, PI 0.2/0.3/0.01, D 0.38, ST1 SV5, XA20,1, 3 x 22 s):
- 0 V noise sd: a 66 / b 57 mA (13/12: 91 / 76). iq sd turning: 0.065 / 0.066 / 0.068 A (13/12: 0.09), barely above
  the 0 V noise. Estimated velocity sd 0.21 / 0.20 / 0.22 rad/s (13/12: 0.27-0.34).
- Shift after each run [A]: a +0.002 / -0.022 / -0.041, b -0.040 / -0.043 / -0.025: magnitude ~0.045 A, direction
  turning ~30 deg per run → **no convergence**, the correlation finds no stable offset (nothing left above the noise).
  13/12 did not converge either (a +0.037, b +0.100, at the 0.1 A limit; the +0.009 / -0.002 quoted in #86 is not
  that run).

**+-1 rad/s, no XA** (software reset first; `lowspeed_campaign.py --configs T2|T5 --dt 0.38 --pi 0.2/0.3/0.01
--targets 1:15,-1:15`, 3 passes, one launch per config: the tool then only ran the first --configs entry, fixed in
2a73b06):

| config | target | stalls (3 passes) | edge cv | true v [rad/s] | iq sd [A] |
|---|---|---|---|---|---|
| T2 (SV2) | +1 | 1 (0.39 s hole 1 s after the first enable) | 14-15 % | 0.97 | 0.05-0.08 |
| T2 (SV2) | -1 | 0 | 13-21 % | 1.02 | 0.05-0.08 |
| T5 (SV5) | +1 | 0 | 16-20 % | 1.00 | 0.05-0.08 |
| T5 (SV5) | -1 | 0 | 16-20 % | 1.00 | 0.05-0.08 |

- `stall_map.py`: no repeating slow position; slowest edges 1.3-1.5x nominal, no stall.
- **1 rad/s is clean with the #94 fix**, SV2 = SV5 (old motor / old table, 18-20/11: ~12 stalls per pass with the
  same soft PI; not a strict comparison). XA and SV5 were working around the start-up offset error; nothing left to
  correct at 1 rad/s on this board.

**+-0.5 rad/s, no XA** (same settings, `--targets 0.5:20,-0.5:20`, 3 passes, one launch per config; raw
`ls05_noxa_T2.csv`, `ls05_noxa_T5.csv` + `_edges.csv`):
- T2 (SV2): 4-9 stalls per pass (~6), true v 0.43, longest stop 1.5-3.3 s.
- T5 (SV5): 6-9 stalls per pass, true v 0.36. First pass at -0.5: the wheel never advanced, oscillating in place for
  20 s (744 reversals, iq sd 0.55 A), no safety cut; passes 2-3 ran normally.
- `stall_map.py`: 61-87 % of the stalls on the slowest 10 % of positions; SV2 backward, same positions in both halves
  (correlation 0.89) → position-bound (mechanical friction / cogging suspected, not measured).
- **Floor with the soft PI: between 0.5 and 1 rad/s.** SV5 no better than SV2 at 0.5 (one oscillation case). Board
  left on dt_f103_6427_cal, motor off.

## 2026-12-16 evening: #77 F103 6427 model refitted on the 16/12 board runs (virtual bench, no board)
Model simfw_f103_cal (BENCH_BOARD_6427 + BENCH_6427_CS_CAL; Arduino-FOC bench/deadtime-compensation-dev 5cfdabf, drivers
1f67e02), board runs of the same day with the #94 fix (raw on the Vaio: trace_6427fix_p2 / _m2, ls_noxa_T2, ls05_noxa_T2).
Same protocol on both: `trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20` (ST0),
`ripple_stats.py`, `edge_spacing.py`; harmonics of id / iq / velocity over the electrical angle (2 s skipped).

| +2 / -2 rad/s | iq mean | iq sd | velocity sd | vel. locked to el. angle pk-pk / rest sd | vel. h1 | speed per wheel position pk-pk | edge errors 2 / 4 [deg], sd |
|---|---|---|---|---|---|---|---|
| board | 0.379 / 0.375 | 0.052 / 0.055 | 0.063 / 0.072 | 0.135 / 0.051, 0.149 / 0.058 | 0.033 / 0.045 | 2.9 / 5.0 % | +1.6 / -1.5, 1.5-2.1 |
| old profile (offs -0.05, tc .186 B .00273 J .0058) | 0.398 | 0.053 | 0.164 / 0.159 | 0.469 / 0.032 | 0.222 | 1.5 % | +7.2 / -3.7, 1.2-1.6 |
| offs 0, tc .177 B .00289 J .0057 | 0.380 | 0.050 | 0.035 / 0.037 | 0.064 / 0.029 | 0.004 | 1.3 % | +0.6 / -0.7, 1.2-1.6 |
| **new profile** (+ offs -0.01, cog 0.004 ncog 1, hjit 1) | 0.380 | 0.051 | **0.070 / 0.067** | 0.141 / 0.056, 0.135 / 0.055 | 0.048 | 4.0 / 3.8 % | +1.9 / -1.4, 1.6-2.1 |

- Friction: tc 0.177, B 0.00289, J 0.0057 = charac_run all of 16/12 (fixed PC clock) with the reference Kt (KV 17.17).
  iq at 2 rad/s 0.380 (board 0.378; old profile 0.398).
- Offsets: with the #94 fix the start-up error is +-4 mA; -0.01 (read amps) reproduces the once per electrical turn
  velocity ripple and the edge pattern of the board. The 13/12 ripple (velocity sd 0.16) was this offset.
- Once per wheel turn torque 0.004 Nm (cog, ncog 1): speed per position pk-pk 1.3 -> 3.0-4.0 % (board 2.9 / 5.0).
- New model parameter `hjit` (plant.cpp): random offset of each hall edge, sd [deg el.], the edge just crossed keeps
  its offset (no bounce). 0.7 / 1.0 / 1.3 deg: velocity sd 0.061 / 0.068 / 0.076, edge sd 1.6-1.9 at 1.0. Kept 1.0:
  the 1.4-1.7x velocity ripple gap of 14/12 is closed.
- Current noise: SIM_NOISE 0.085 is in read amps of the uncalibrated sense (0.008 Ohm) = 0.063 / 0.060 A in the _cal
  env's real amps; board 16/12 at 0 V (xa_learn --zero, _cal): 0.066 / 0.057. Unchanged by the #94 fix (13/12 0.091 /
  0.076 were read on the uncalibrated env): not refitted. iq sd running 0.051 (board 0.052-0.055).
- Low speed (`sim_lowspeed.py --pi 0.2/0.3/0.01 --setup D0.38`, 3 passes): +-1 rad/s 0 stalls, cv 18-21 %, true v 0.98
  (board 0 stalls (one at first start), cv 13-21 %, 0.97-1.02); +-0.5 rad/s 3.7 stalls per pass, true v 0.45 (board
  4-9, 0.43). Already 4-5 stalls without the once per turn torque: the soft PI + dry friction give the 0.5 rad/s
  stalls; the fixed positions of the board's stalls (stall_map correlation 0.89) are not modelled (no position
  dependent friction measured).
- Not matched: 6th harmonic of id while turning, board 0.044 A, model 0.005 (iq h6 board 0.001, model 0.017); also id
  h3 board 0.025, model 0.005. Moves with the node capacitance: coss 2.2 nF gives the board's id h6, but the static
  dead-time knee then falls to 0.068 A (board 0.126-0.130, 4.9 nF gives 0.150): the dead-time shape model cannot
  fit both; left as is.
- Back-EMF h5 0.6 % / h7 0.3 % (scope, #81): id h6 changes by < 0.003 A, not added.
- Current gains not changed: 16/12 multimeter gives 0.398 / 0.437 against 0.351 / 0.429 (A within the meter's +-2 % +
  intercept).

## 2026-12-16 late evening: #94 / #77 speed before / after the calibrateOffsets fix, sources of the remaining ripple (no board)
Board traces (raw on the Vaio, same protocol both days: `trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 (real)
--speed +-2 --duration 20`, ST0, stats after 2 s): before `data/2026-12-13/trace_6427_{2,-2}.csv` (dt_f103_6427),
after `data/2026-12-16/trace_6427fix_{p2,m2}` (dt_f103_6427_cal, #94 fix). Plot for Candas: velocity vs time and mean
velocity per electrical angle (project files `issue-94/vitesse_avant_apres.png`, English `speed_before_after_en.png`).
- Velocity sd 0.162 / 0.161 -> 0.063 / 0.072 rad/s; locked to the electrical angle pk-pk 0.43 / 0.43 -> 0.13 / 0.15.
- Measured iq (13/12 scaled x0.72 to real amps): sd 0.054 / 0.055 -> 0.052 / 0.055, locked pk-pk 0.088 / 0.076 ->
  0.056 / 0.071. The PI regulates the measured current, so the offset error shows in the speed, not in the measured iq.
- Remaining board ripple (16/12): spectrum share 1x electrical (4.8 Hz) 14 / 20 %, 2x (9.6 Hz) 16 / 6 %, once per
  wheel turn (0.32 Hz) 8 / 23 %, the rest broadband.

Sources on the model (simfw_f103_cal: BENCH_BOARD_6427 + BENCH_6427_CS_CAL, Arduino-FOC 5cfdabf, drivers 1f67e02,
script mode with the same commands, trace 2.7 ms, 3 seeds x 2 directions, means; `true` = true wheel speed sd):

| case | sd +2 / -2 [rad/s] | true sd | el. locked pk-pk | rest sd |
|---|---|---|---|---|
| board | 0.063 / 0.072 | - | 0.135 / 0.149 | 0.051 / 0.058 |
| model profile (noise .085, hjit 1, cog .004, offs -.01, hall errors) | 0.066 / 0.066 | 0.055 | 0.122 / 0.144 | 0.055 |
| noise 0 | 0.063 / 0.063 | 0.051 | 0.134 / 0.147 | 0.048 |
| hjit 0 | 0.053 / 0.052 | 0.054 | 0.128 / 0.132 | 0.038 |
| cog 0 | 0.065 / 0.062 | 0.052 | 0.133 / 0.138 | 0.050 |
| offsets 0 | 0.060 / 0.059 | 0.043 | 0.075 / 0.083 | 0.055 |
| static hall edge errors 0 | 0.065 / 0.063 | 0.056 | 0.105 / 0.112 | 0.055 |
| gains 0.398 / 0.437 (16/12 meter: A/B mismatch 2.6 %) | 0.069 / 0.066 | 0.055 | 0.135 / 0.132 | 0.056 |
| all of the above 0 | 0.010 / 0.010 | 0.012 | 0.016 | 0.009 |
| current noise only | 0.029 | 0.032 | 0.018 | 0.029 |
| gain mismatch only | 0.010 / 0.011 | 0.012 | 0.016 / 0.020 | 0.010 |

- Hall edge jitter is the largest term of the *measured* velocity (removing it: 0.066 -> 0.053) but does not move the
  wheel (true sd unchanged 0.054): it is estimate noise. The true wheel ripple (~0.055) comes from the remaining
  offset (-10 mA read, i.e. the drift after start-up: true sd 0.055 -> 0.043, takes the electrical pk-pk from 0.12 to
  0.08), the current noise (~0.03 alone) and the once per wheel turn torque (small in sd, the 0.32 Hz line).
- The 2.6 % A/B gain mismatch of the multimeter check changes nothing (2x share 0.06-0.10 with or without). The
  board's 2x electrical line at +2 rad/s (16 %, model 6 %) is not explained by the gain mismatch; not found.
- Model contributions are those of the fitted profile (the -10 mA offset and the jitter were fitted to the board's
  ripple, not measured independently). Scripts: project files `issue-94/scripts/` (run.sh, cases.sh, ana.py, agg.py).

## 2026-12-16 23:40: #84 raw readings of the offset calibrations, ESC1 on USB only (12 V off, motor never enabled)
New: `BENCH_CALIB_SAMPLES` (cal_buf: the 2000 raw readings of each calibration, start-up through the library hook
`SIMPLEFOC_CALIBRATION_HOOK` of candas-agent/Arduino-FOC 45b0d4d = 5cfdabf + hook, and XZ), `recal_test.py --samples`,
`tools/calib_samples.py`. XZ now waits 10 ms before its first reading like the library since #94 (virtual bench: its
first reading was the last conversion with the MOSFETs off, +7 A, +3.7 mA on the mean). Env `esc1_cs` (cloud
49922362970; recorder 400 samples for RAM), flashed on the ESC1 (Vaio, OpenOCD, magic ok). Candas confirmed USB only.
`recal_test.py --env esc1_cs --port COM8 --startup 10 --xz-only --samples`. Raw on the Vaio:
`data/2026-12-16/calsamp_esc1_usb.csv`, `_samples.csv`, `.png`.
- Start-up error (minus the XZ shift): ia -15.6 .. +13.7 mA, ib -9.7 .. +10.0 (10 resets).
- Single readings: sd 34-37 mA (a) / 32-33 (b), lag-1 (1 ms) autocorrelation 0.00-0.10, **no outlier** (1 reading
  beyond 5 sd in 20000; no 0 V first reading).
- **Means of the captures: sd 5.8 / 5.2 mA at start-up, 7.2 / 8.7 mA for XZ (settled board), against 0.8 / 0.7 mA
  for independent readings.** Start-up and XZ scatter alike: nothing specific to the start-up moment on USB.
- Within a capture, first vs last 200 readings mostly within the +-5 mA of their noise; a few captures drift during
  the 2 s (start-up S7 a 0 -> +26 mA, slope +17 mA/s; S9 a +16; S1 a +16).
- Conclusion: the calibration-to-calibration scatter is not outliers but a slow (seconds) wander of all the
  readings, a low-frequency noise of the measuring chain itself (gate driver unpowered: op-amp / ADC / reference).
  Averaging 2000 readings over 2 s cannot go below it (~+-6-8 mA on the ESC1). Next if wanted: same capture under 12 V
  and on the F103 (env dt_f103_6427_cal_cs, built), and a long zero trace (Allan deviation) to see the noise vs time.

## 2026-12-16 23:55: #84 same capture with VREFINT read at each reading, ESC1 on USB only (12 V off, motor never enabled)
`esc1_cs` with `BENCH_CALIB_VREF` (cloud 49924438459, foc-testbench 2a40bd2): VREFINT on ADC1 injected group, software
start, 47.5 cycles, once per calibration reading (the library converts the currents in the regular group, TIM1 TRGO +
DMA). Same tool and protocol as the entry above; raw on the Vaio `data/2026-12-16/calsamp_esc1_usb_vref*`.
- The VREFINT reads do not disturb the currents: means 2527.5-2528.4 / 2539.0-2539.7 counts and reading sd 34-36 / 32-33
  mA, as without (2527.5-2528.6 / 2538.8-2540.0, 34-37 / 32-33). Start-up calibration now takes 6.9-7.5 s instead of
  2.0 s (each start-up VREFINT read waits ~2.5 ms, not understood; XZ stays 2.00 s).
- Offsets: capture means sd 6.9 / 6.4 mA (start-up), 10.0 / 6.5 (XZ), noise alone 0.8 / 0.7: same scatter as before.
- **VDDA 3282.4-3282.8 mV, sd of the capture means 0.04-0.05 mV** (single reads sd 1.2 mV). A non-ratiometric offset
  of ~2530 counts would move by 2530 x 0.05 / 3283 = 0.04 count (~1 mA at ~29 mA per count): VDDA cannot explain 6-10 mA. Offset vs VDDA
  correlations weak and of both signs (capture means r -0.42..+0.43 on 10 points, 50-reading blocks |r| <= 0.41).
- The ADC converts VREFINT stable to 0.05 mV between captures while the current channels wander by ~0.4 count
  (6-10 mA / ~29 mA per count = 0.2-0.35 count): the slow wander comes before the ADC, i.e. the current sense amplifiers (G431 internal
  OPAMPs in PGA mode) or their mid-point bias, not the ADC or its reference.

## 2026-12-17 00:05: #84 ADC sample time of the current channels, ESC1 on USB only (no reflash, motor never enabled)
`tools/adc_smp_test.py` (a7b5661) on esc1_cs (cloud 49924438459, VREF reads): SMPR of ADC1 / ADC2 written through the
probe (as found: ADC1 SMPR1 0x20020 SMPR2 0x4000020, ADC2 0 / 0, i.e. current channels 2.5 cycles), A-B-A: 10 XZ as
found, 10 XZ with all channels at 47.5 cycles, 10 XZ restored. Vbus read 4.28 V (USB only). Raw on the Vaio:
`data/2026-12-17/adc_smp_esc1.csv`, `.png`.

| capture means [mA] | as found | 47.5 cycles | as found again |
|---|---|---|---|
| a: sd / range | 11.0 / -62..-33 | 6.3 / +83..+104 | 5.9 / -58..-36 |
| b: sd / range | 5.1 / -37..-21 | 3.4 / +56..+65 | 4.4 / -37..-24 |

- 47.5 cycles moves the zero by -5 counts (a, ~+145 mA) and -3 counts (b, ~+90 mA), back when restored: at 2.5 cycles
  the sampled value is not settled (calibration and running use the same setting, so this cancels).
- Scatter of the means: slightly lower at 47.5 cycles but within the run-to-run spread of the as-found setting
  (a 11.0 then 5.9): no clear gain; the sample time is not the main cause. Reading sd unchanged (32-35 mA), no outliers.
- Phase a "as found" shows a step rather than a drift: -55..-62 mA for XZ 0-6, then -33..-38 for 7-9 (and ~-42 in
  the third series): level jumps of ~20 mA (~0.7 count), as burst / random telegraph noise of an amplifier input would
  give. To check with a long zero trace (Allan deviation / level histogram).
- VDDA 3282.4-3282.7 mV, no consistent correlation (r -0.67..+0.55, both signs).

## 2026-12-17 01:00: upstream PRs simplefoc#583 (`_atan2`) and #524 (`_sin` / `_cos`) on the virtual bench (no board)
Arduino-FOC dev ae7b3ad, drivers dev 1f67e02, each PR diff applied on dev. Tools: `test_native/nan56` (#56 cases) and the
new `test_native/pr_check` (x86, ARM hard float and ARM soft float in qemu, g++ 13 -O2).

**#583** (`_atan2`: comparison chain, returns 0 for (0, 0), `a = 1` when |x| = |y|):
- #56 cases fixed, same output as our variant A: LinearHall at rest (velocity and angle mode, no NaN kept by
  LPF_angle / PID), MXLEMMING with I = 0 at the first update.
- Bit-identical to dev on 2 M random normal floats (|x| = |y| and |x| = -|y| included), on x86 and both ARM builds.
- Side effect: a NaN input no longer gives NaN (`_atan2(NaN, 1)` = 0.785, dev NaN). With LinearHall `init(motor)` and a
  rotor that does not move (amplitude_ratio NaN, second bug of #56) the angle becomes finite but stays wrong
  (velocity 0 with the field turning): the bug is hidden, not fixed.
- Cost on the F103 not measured (needs a board build).

**#524** (`_sin`: `(int)(int32_t)` instead of `(unsigned int)`):
- dev on ARM (both builds): `_sin(a)` = 0 for every a < 0, `_cos(a)` = 0 for a < -pi/2; angle_openloop (15 pole
  pairs, 2 V, 2 rad/s) to -0.05 / -0.2 / -1 / -10 rad: wrong vector in 100 % of the loops (|U| down to 0 V, angle
  error up to 180 deg). On x86 dev works (the conversion wraps): this bug is ARM only.
- #524 on ARM: max error 1.5e-4 on [-400, 0] like on [0, 400]; angle_openloop correct to all negative targets
  (|U| = 2.000 V, angle error <= 1.7 deg, same as positive targets). Bit-identical to dev for every angle >= 0 up to
  2000 rad, and bit-identical between x86 and ARM.
- Limit moved: the positive range shrinks from ~411 775 rad (dev) to ~205 887 rad (`_sin` ~0 above, ARM), symmetric
  in negative. In angle_openloop the electrical angle is not normalised (`_electricalAngle` = shaft_angle x pp): with
  15 pole pairs the vector vanishes after ~13 700 rad of shaft (~2 180 turns, ~1 h 50 at 2 rad/s). dev had the same
  wall at twice that. Normalising the angle in `setPhaseVoltage` / `angleOpenloop` would remove both.

## 2026-12-17 07:30: cost on the F103 of upstream PRs simplefoc#583 (`_atan2`) and #524 (`_sin` / `_cos`) (prperf_f103, motor never enabled)
Board 6427 (STM32F103RC, 64 MHz, soft float), bus on. Env `prperf_f103` (f1ab76c, cloud 49990760902), SimpleFOC dev
ae7b3ad, PR code copied in `src/prperf/variants.cpp`; no peripheral. `tools/prperf_read.py`, 2 passes (flash, then
reset without flash): identical to the cycle. Before / after: dt_f103_6427_cal (cloud 49834752814, magic 0xf0cdb007),
reflashed and checked (flash = .bin), motor disabled, no fault.

| cycles per call (DWT, IRQ off) | min | mean | (0, 0) |
|---|---|---|---|
| `_atan2` dev | 872 | 1421 | 975 (NaN) |
| `_atan2` #583 | 869 | 1371 (-50, -3.5 %) | 285 |
| `_atan2` our fix A (early return) | 946 | 1491 (+70) | 198 |

| cycles per call | [0, 2pi) min / mean | [-2pi, 0) mean |
|---|---|---|
| `_sin` dev | 197 / 290 | 220 (result 0: wrong) |
| `_sin` #524 | 192 / 290 | 291 |
| `_cos` dev | 421 / 513 | 437 (wrong below -pi/2) |
| `_cos` #524 | 415 / 507 | 489 |

- #583: 200 000 random finite inputs (|x| = |y| included), 0 differ from dev, no NaN. Faster than dev on average and
  much faster on (0, 0); faster than our fix A, which is dropped.
- #524: same cost as dev on the angles the library passes today ([0, 2pi)); 0 differ from dev on 200 000 angles in
  [0, 2000) rad. Negative angles cost what positive ones do (dev was cheaper there only because it went to the wrong
  table entry). Max error on [-100, 0): dev 1 (wrong), #524 1.5e-4 (same as positive angles).
## 2026-12-17 07:00: #61 upstream #602 (stm32 findtimer) vs 6PWM, host check (no board)

`test_native/pr602/run.sh`: the 6PWM timer search of dev ae7b3ad, of simplefoc/Arduino-FOC#602 (head d1258c6) and of
#602 + `fix602.patch`, built on the host with the PinMap entries of STM32 core 2.7.1 (F103RC generic, B-G431B-ESC1).
Outcome = what `_configure6PWM` does with the best score (<10 hardware, then the pair sanity check; >=10 software).

| pins | dev | #602 | #602 + fix |
|---|---|---|---|
| F103 gen 1 right motor TIM1 (bench) | HW, score 1 | same | same |
| F103 gen 1 left motor TIM8 | HW, 1 | same | same |
| ESC1 TIM1 | HW, 1 | same | same |
| F103 software 6PWM PA8,PA9,PC6,PC7,PB8,PB9 (#61 pins) | SW, 13 | **init failed** (score 3, hardware path) | SW, 13 |
| F103 H/L swapped (PB13,PA8,...) | rejected | **accepted as HW, H on CHxN** | rejected |
| F103 HW split TIM1/TIM8 (PA8,PB13,PC7,PB0,PA10,PB15) | HW, 2 | **init failed** (TIM3_CH2 ties at 2) | HW, 2 |

- Cause: the 6PWM block now runs only for `numPins > 6`, so with 6 pins no combination gets the software +10 nor any
  -5/-6/-7/-8 rejection. Second bug in the same block: `if (!lowside_inverted) return -6` rejects software 6PWM
  whose low sides are plain channels (the normal case); before #602, -6 was for any inverted low side.
- Our boards (hardware 6PWM on TIM1/TIM8, F103 and ESC1) are not affected. GD32 uses its own driver.
- Fix (2 changes, `fix602.patch`): `numPins >= 6`, and -6 when any low side is inverted: all dev results back.

## 2026-12-17 07:10: #84 10 min trace of the current sense zero, ESC1 on USB only (12 V off, motor never enabled)
`tools/zero_long.py` (new): XZ back to back for 10 min on `esc1_cs` (cloud 49924438459, flashed 16/12; magic ok,
enabled 0, Vbus read 3.75 V after an XZR reset: 12 V off), 272 captures of 2000 raw readings 1 ms apart, 544000
readings over 602 s (gap ~0.1 s between captures). `tools/zero_long_plot.py`. Raw on the Vaio:
`data/2026-12-17/zero_long_esc1_usb.csv`; figure docs/figures/zero_long_esc1_usb.png.

| phase | reading sd | 100 ms means sd (white) | 1 s means sd (white), range | 2 s capture means sd (white) | Allan dev 0.1 / 1 / 10 / 60 s |
|---|---|---|---|---|---|
| a | 35.2 mA | 9.2 (3.5) | 7.5 (1.1), -19..+23 | 7.1 (0.8) | 4.7 / 3.6 / 3.0 / 3.4 mA |
| b | 32.8 mA | 8.2 (3.3) | 6.8 (1.0), -18..+22 | 6.3 (0.7) | 4.2 / 3.5 / 2.9 / 3.5 mA |

- **No discrete levels**: the histogram of the 1 s means is one wide peak (sd ~7 mA) on both phases; the trace wanders
  continuously, with slow swings of ~20 mA over 50-100 s (a: -10 mA around 100 s, +10 around 400 s and 530 s) on
  top of faster wiggles. The step of phase a seen at 00:05 was a piece of this wander, not a two-level burst noise.
- **Allan deviation flat at ~3-4 mA from 0.1 s to 100 s** (white noise alone: 3.5 mA at 0.1 s, 0.1 mA at 100 s):
  flicker (1/f) noise floor. Averaging longer than ~0.1-0.2 s does not improve the offset: the 2 s calibration (2000
  reads) reaches the same +-7 mA as 0.2 s would.
- Phases a and b almost uncorrelated (r -0.13 for 100 ms means, -0.21 for 1 s): the noise is per amplifier channel
  (G431 OPAMP input / its own bias), not a shared reference or mid-point.

## 2026-12-17 07:30: #84 10 min trace of the current sense zero, F103 6427 under 26 V (motor never enabled)
`dt_f103_6427_cal_cs` (cloud 49998486222, foc-testbench 8469fb3) flashed by pyocd under 26 V, motor disabled, magic
ok; Vbus run time 26.06 V. Candas agreed to run it under 26 V (XZ: the three phases at 50 %, no current).
`tools/zero_long.py --port rtt` (RTT added), 277 captures of 2000 raw readings, 554000 readings over 602 s, started
~3 min after the flash. Raw on the Vaio `data/2026-12-17/zero_long_f103_26v.csv`; figure docs/figures/zero_long_f103_26v.png.

| phase | reading sd | 1 s means sd (white), range | 2 s capture means sd (white) | Allan dev 0.1 / 1 / 10 / 60 s |
|---|---|---|---|---|
| a | 65.3 mA | 6.3 (2.1), -14..+17 | 5.9 (1.5) | 9.7 / 3.3 / 1.3 / 2.1 mA |
| b | 47.0 mA | 3.3 (1.5), -9..+9 | 3.0 (1.0) | 6.3 / 2.1 / 0.9 / 1.1 mA |

- **Unlike the ESC1**: the Allan deviation falls almost as white noise down to ~1 mA at ~10 s, then rises again: no
  1/f floor at the 2 s scale. The scatter of the 2 s means comes from a **slow common drift**: both phases fall
  together by ~15 / ~8 mA over the first ~250 s, then stay flat (a ~0, b ~-1 mA).
- **Phases strongly correlated** (r +0.80 for 100 ms means, +0.91 for 1 s), against ~-0.2 on the ESC1: a shared
  cause (warm-up after the reset / flash, shared reference or VDDA, temperature), not per-amplifier noise.
- No discrete levels (one peak; the histogram is wide only because of the drift).
- Conclusion: on the F103 a 2 s calibration is close to the noise limit once the board is settled; the +-10 mA scatter
  seen between calibrations is a drift of a few minutes after start-up, common to both phases.

## 2026-12-16 evening: #68 current sense of the F103 6427 against the multimeter, with the #94 fix (26 V)
Owner at the bench, one go per phase, ME0 after each, no fault. `dt_f103_6427_cal` from cloud 49834752814 (foc-testbench
e1cee90, Arduino-FOC bench/deadtime-compensation-dev 5cfdabf, i.e. with the calibrateOffsets `_delay(10)` fix), board not
restarted since the #94 check, Vbus 26.08-26.16 V. `static_vector.py --targets 0.25 0.5 1.0 1.25 --hold 8 --imax 1.85`
(umax 0.8 V), multimeter Velleman DVM850BL on its 10 A input (10 mA steps; reads 0.00 with the motor off) in series,
red on the board side. Readings by eye (the last digit moves). A first phase A run gave 0 A: leads in 10 A and V/mA
(open circuit), nothing harmed. Raw logs on the Vaio: data/2026-12-16/static_vector_6427_cal94_a.log (and _b).

| target [A] | phase A: U [V] / ia / meter (yellow) | phase B: U [V] / ib / meter (blue) |
|---|---|---|
| 0.25 | 0.37 / 0.244 / 0.26 | 0.40 / 0.278 / 0.31 |
| 0.5 | 0.49 / 0.535 / 0.54 | 0.51 / 0.519 / 0.55 |
| 1.0 | 0.66 / 1.033 / 1.02 | 0.68 / 1.026 / 1.05 |
| 1.25 | 0.73 / 1.289 / 1.27 | 0.75 / 1.274 / 1.30 |

- Fits (residuals <= 2.3 mA): **A: meter = 0.966 x ia + 0.024 A; B: meter = 0.992 x ib + 0.034 A.**
- Gains: B right, A reads ~3 % high; both within the meter's typical 10 A accuracy (~2 % + digits, manual not checked):
  `_cal` shunts (0.0108 / 0.0114) kept.
- #94 fix seen at 1 A (same calibrated env, meter - firmware): A +30 mA on 14/12 -> -13 mA now, B +62 -> +24 mA: a
  ~40 mA shift on both, the size of the start-up bias the fix removed (-27 to -43 mA).
- Intercepts did not fall to ~0 (13/12 +0.03 / +0.06 A in true amps): +24 / +34 mA, i.e. the meter reads ~25-30 mA
  more than the board at low current on both phases. This meter cannot tell whether it is the meter or the board;
  next reference: the AMC1301 module (#90) once calibrated against this meter (these points can serve).

## 2026-12-17 08:30: #77 the 2x electrical line in the F103 6427 velocity at +-2 rad/s (no board)
Question from the 16/12 late evening entry: board velocity spectrum share at 2x electrical 16 % at +2 rad/s, 6 % at
-2, model 6 %. Board files (Vaio, read only): `data/2026-12-16/trace_6427fix_{p2,m2}`, `cmp_{grid,t16}_{p2,m2}`,
`cmp_grid2_p2`, `cmp_t13_*` (+ `_edges.csv`); `data/2026-12-13/trace_6427_{2,-2,5,-5}`, `data/2026-12-14/xv_none_{1,2,5}`,
`data/2026-12-16/ls_noxa_T{2,5}_edges.csv`. Model: simfw_f103_cal (BENCH_BOARD_6427 + BENCH_6427_CS_CAL, Arduino-FOC
5cfdabf, drivers 1f67e02), same script protocol as 16/12 (PI 0.2/0.3/0.01, D 0.409, MLC 1.1), 3 seeds x 2 directions.
Scripts: project files `issue-77/scripts/`.
- **The +2 / -2 asymmetry is the metric, not the board.** Mean velocity per electrical angle (no time base),
  2nd harmonic: board +2 0.0385-0.0388 rad/s (3 runs), -2 0.0373-0.0375 (2 runs); model 0.024-0.028 / 0.028-0.032.
  Order spectrum (velocity resampled on the electrical angle) 2x share: board +2 0.18-0.20, -2 0.13-0.14; model
  0.06-0.08 / 0.09-0.11. The time spectrum (+-0.15 Hz window) loses the -2 line because the once per wheel turn speed
  swing is larger at -2 (5.0 % vs 2.9 % pk-pk): the 9.6 Hz line is frequency modulated out of the window (+-0.5 Hz:
  0.22 / 0.18). The PC clock steps (15.6 ms) do not matter (time rebuilt from the board edge log: same shares).
- All 5 board runs at +2 agree (ST0, ST2 grid, ST1 13/12 and 16/12 tables): the hall table does not move the line.
- **Model source** (cut one at a time): the line comes from the hall edge placement errors (`hea..hdc` 0: velocity h2
  0.026 -> 0.002); the true wheel speed h2 is only 0.006. It is mostly estimate ripple, part of it fed back by the
  velocity PI into iq (measured iq h2 model 0.005, board 0.009-0.012).
- Hall edge spacing per hall state (board edge times), 2nd harmonic [deg el.]: board 5 rad/s 1.21 / 1.24 (13/12),
  1.46 (14/12), 2 rad/s 1.63-1.68 both ways, 1 rad/s (ls_noxa T2 / T5, PC time) 3-6; model 5 rad/s 1.38 / 1.16, 2 rad/s
  1.17 / 1.33, 1 rad/s 3.3 / 1.8. Static placement matches at 5 rad/s; the board has ~0.4 deg more at 2 rad/s
  (speed dependent part).
- **A/B current gain mismatch (Candas' 2023 spreadsheet idea) is not the cause**: on the model it adds to one
  direction and removes from the other (A reads +10 %: velocity h2 0.039 at +2, 0.018 at -2; -10 %: 0.018 / 0.038;
  +-5 %: half of that). The board line is the same both ways. Same for a 2x electrical position torque (`cog` 0.004
  Nm, `ncog` 30, two phases, linear fit of amplitude and phase on both directions): no fit (residual ~60 % of the gap).
- Board minus model, velocity h2 vector: +2 0.0145 @ 85 deg, -2 0.0168 @ 115 deg: about the same vector in the
  electrical angle frame for both directions, i.e. an angle-locked error of the estimate (or of something read by
  angle), not a torque (a torque flips with the direction). Re-fitting the hall edges to the board's 5 rad/s
  pattern does not give it (h2 1.3 at 2 rad/s, 1x spacing worse): not found.
- Gap left: velocity 2x line 0.038 rad/s on the board against 0.027 on the model (1.4x), both directions.

## 2026-12-17 10:30: #77 true hall edge positions from the 16/12 free coasts (no board, captures re-read)
New `tools/hall_bemf.py`: in a free coast the line voltages are the back-EMF, whose zero crossings give the true
electrical angle; bemf_coast.py saved the board-time hall edges of the same coast. The board / scope clock offset is
fitted (a time offset gives an angle error that falls with the speed, a placement error does not), the line DC offsets
are fitted and removed (0.1 V moves a crossing by ~3 deg at 7 Hz el.), angle between crossings cubic (decelerating).
Captures: Vaio `C:/Dev/data/2026-12-16/bemf_coast_11..16` (dt_f103_6427_cal_fast, 20 rad/s, 46 -> 7 Hz el., 67-69
edges each, 5 V/div calibration), see the 16/12 #81 entry.
- Virtual bench check (simfw f103 cal_fast, virtual scope, bemf_coast.py then hall_bemf.py, 2 coasts per direction):
  ideal halls read spacing h2 0.25-0.30 deg, h1 0.8 (method floor); the model hall errors (static h2 1.13) read
  1.03 / 1.12 (hjit 0). Per edge +-1 deg.
- Board: edges fwd 30.5 90.1 150.7 210.5 270.2 330.9, bwd 27.3 87.7 148.2 207.7 266.9 327.7 (deg, back-EMF frame;
  bwd 3 deg earlier: hall hysteresis / delay); run-to-run sd 0.1-0.6; jitter 0.8-1.1 deg (model hjit 1.0 confirmed).
  Spacing fwd 59.6 60.6 59.8 59.7 60.7 59.6, bwd 60.4 60.5 59.5 59.2 60.8 59.7: **2x of the spacing 0.4-0.9 deg per
  coast (mean 0.67 / 0.66)**, within ~0.3 deg of the method floor.
- While driven (trace_run edge logs, same method as the sim): 1.21-1.46 deg at 5 rad/s, 1.63-1.68 at 2 rad/s.
  The halls themselves are well placed; the extra ~1 deg at 2x appears only with current, at 5 as at 2 rad/s (a
  wheel speed ripple from a fixed torque would fall ~6x from 2 to 5 rad/s). Leads: the stator field moving the hall
  switching points, or PWM coupling into the hall lines; a real 2x speed ripple is not excluded.
- Proposed bench test (motor moves): `trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20
  --after "XJ0.5"` and `"XJ-0.5"` (d axis current, no torque; new `--after` option: XJ is cleared while disabled).
  On the model (halls not affected by the current) id +-0.5 A moves the running spacing h2 by only -0.2 / +0.1 deg
  (1.16 / 1.33 -> 0.95 / 1.31): a larger change on the board points at the current moving the hall edges.

## 2026-12-17 10:20: #77 hall edges at +-2 rad/s with a d axis current (F103 6427, 26 V)
Owner at the bench, one go for the 6 runs. dt_f103_6427_cal_cs as flashed (cloud 49998486222, magic ok, hall edge
log present), Vbus 26.11 V. `trace_run.py` of this branch (`--after`, copied as an untracked tools/trace_run_after.py
on the Vaio) `--dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20 --after "XJ<id>"`, id 0 / +0.5 /
-0.5 A (XJ: d axis current target, no torque, changes the stator field), ST0. Analysis `edge_spacing.py --skip 6`,
`ripple_stats.py --skip 6`. Raw on the Vaio: `data/2026-12-17/xj_{p2,m2}_{0,p05,m05}` (+ `_edges.csv`, `.log`).
No fault; measured id = target within 1 mA.

| run | edge error per sector s0..s5 [deg el.] | edge sd | iq [A] | velocity sd |
|---|---|---|---|---|
| +2, id 0 | +0.2 -0.2 +1.6 +0.5 -1.6 -0.6 | 1.5-2.1 | +0.377 | 0.063 |
| +2, id +0.5 | +0.6 -0.6 +1.0 +0.4 -1.4 +0.2 | 1.2-1.7 | +0.378 | 0.061 |
| +2, id -0.5 | +0.3 0.0 +1.4 +0.1 -1.6 -0.5 | 2.3-3.0 | +0.390 | 0.077 |
| -2, id 0 | -0.4 +0.4 +2.4 +0.6 -1.8 -1.1 | 1.7-1.9 | -0.377 | 0.073 |
| -2, id +0.5 | +0.2 -0.2 +1.7 +0.1 -1.7 +0.1 | 1.3-1.6 | -0.396 | 0.068 |
| -2, id -0.5 | -0.4 +0.1 +2.0 +0.7 -1.3 -1.0 | 2.6-3.0 | -0.370 | 0.083 |

(~65 edges per sector: +-0.2-0.4 deg on a mean.)
- **The main pattern (s2 +1.4..+2.4, s4 -1.3..-1.8) does not move with +-0.5 A of id, in both directions**: the stator
  field does not move the hall switching points measurably. The extra ~1 deg at 2x while driven (vs 0.67 in the free
  coasts) is not a stator field effect on the halls.
- id +0.5: s5 moves +0.8..+1.2 deg (both directions, ~3 sigma); the 1x electrical share of the velocity spectrum
  drops from 28-39 % to 11-15 %, the 2x stays 34-44 %. id -0.5: noisier edges (sd 2.3-3.0) and velocity (0.077-0.083),
  same mean edges.
- Run -2 / id +0.5 stuck at start ~3.3 s (iq at the -1.1 A limit), then overshoot to -4.9 rad/s, steady by 6 s (no
  fault): hence --skip 6 for all.
- Left: the driven pattern is a real wheel speed ripple locked to the angle (same both ways, as a torque ripple
  proportional to iq would give) or an effect of the closed loop on the hall estimate; only a speed measure without
  the halls while driven (encoder: Phoque2 bench) can tell.

## 2026-12-17 10:50: #77 motor phase wires A / B swapped at the board (F103 6427, 26 V)
Owner at the bench, one go (3 s check then 4 runs). Candas swapped the phase wires A (yellow) and B (blue) at the board,
hall wires unchanged; new env dt_f103_6427_cal_swapab (BENCH_SWAP_HALL_AB: hall A / B inputs swapped in the firmware,
cloud 50022487424). Virtual bench first (simfw `SIM_SWAP_PHASE_AB`, board pins of the hall wires kept): runs as
dt_f103_6427_cal, wheel turning the other way; the old firmware on swapped wires locks the rotor at the current limit.
`trace_run.py --dt 0.409 --pi 0.2/0.3/0.01 --imax 1.1 --speed +-2 --duration 20` x2 each way, `edge_spacing.py --skip 6`.
Raw on the Vaio: `data/2026-12-17/swab_{check,p2_a,m2_a,p2_b,m2_b}` (+ `_edges.csv`). No fault. Wires and firmware
(dt_f103_6427_cal_cs) put back after.

| run | edge error per firmware sector s0..s5 [deg el.] | speed per wheel position pk-pk | iq [A] | velocity sd |
|---|---|---|---|---|
| +2 a | -0.7 +1.1 +2.8 +2.3 -1.8 -3.8 | 5.3 % | +0.377 | 0.108 |
| -2 a | -1.0 +2.1 +3.5 +2.0 -2.3 -4.3 | 2.8 % | -0.379 | 0.115 |
| +2 b | -1.0 +1.4 +3.4 +2.6 -2.0 -4.3 | 5.4 % | +0.378 | 0.119 |
| -2 b | -1.3 +2.2 +4.0 +2.3 -2.4 -4.8 | 1.7 % | -0.381 | 0.122 |
| this morning, wires as built, +2 / -2 (xj_*_0) | +0.2 -0.2 +1.6 +0.5 -1.6 -0.6 / -0.4 +0.4 +2.4 +0.6 -1.8 -1.1 | 3.0 / 4.6 % | +-0.377 | 0.063 / 0.073 |

(firmware sectors are not the same hall states as this morning's after the swap: compare sizes, not sector by sector.)
- **The pattern about doubles (~8 deg pk-pk vs ~4) with the motor phases A / B on the other board channels**, same in
  both directions and run to run; velocity sd 0.06-0.08 -> 0.11-0.12. The motor (halls, magnets) did not change: the
  running edge pattern depends on the board channel each motor phase is on (board-side asymmetry, or its combination
  with a motor-side one).
- Model, current-sense side (simfw keys `cs_sgna` / `cs_sgnb` new: a reading error that follows the sign of the
  current on board channel A / B, zero at the offset calibration; 3 seeds x 2 directions, spacing 2x [deg]): reference
  1.16 / 1.33 (+2 / -2); 0.024 / 0.034 A 1.20 / 1.15; A 0.03 A 1.61 / 0.68; B 0.03 A 0.96 / 1.36; A +0.03 B -0.03 1.73 /
  0.88; both 0.06 A 1.70 / 1.01. Like the gain mismatch, sense errors raise one direction and lower the other: the
  board's same-both-ways pattern fits them badly. Voltage-side differences between the legs (dead time / switching per
  leg) are the next lead: #99.

## 2026-12-17: #93 openloop KV -1.6 %: virtual bench and board points (no board run)
Model runs: simfw_f103_combo / simfw_esc1 built locally from the virtual-bench.yml pins (combo d0f4aa3 + b691018,
drivers 624b912), kv 17.17, `charac_run.py deadtime --imax 1.5 --dt-imax 1.5` then `openloop --dt-json` (3 currents
0.7 / 1.0 / 1.3 A, +-2..8 rad/s). Board runs re-read (Vaio, 14/12, not re-run): esc1_vbus_snap.log (ESC1 16.91),
openloop_f103_6427_ic.log (F103 16.87). Offline refits with the new tools/ol_refit.py (raw reads now saved).

| model | Ud fitted [V] | KV openloop | L fitted [mH] | KV with L 0.358 fixed |
|---|---|---|---|---|
| ESC1, tc 0.05 (profile) | 0.126 | 17.17 (0.0 %) | 0.372 | 17.16 |
| ESC1, board load (tc 0.19, B 0.003, Ld/Lq .358/.430) | 0.126 | 17.15 (-0.1 %) | 0.356 | 17.15 |
| same + noise 0.1 A | 0.126 | 17.13 (-0.2 %) | 0.347 | 17.14 |
| same + larger dead time (tsw 0.2 us, coss 1.5e-8) | 0.337 | 17.10 (-0.4 %) | 0.307 | 17.13 |
| F103 6427 profile (_cal gains) | 0.385 | 17.02 (-0.9 %) | 0.243 | 17.10 |
| F103, noise 0 | 0.371 | 17.05 (-0.7 %) | 0.264 | 17.11 |
| F103, loop 60 us (board 505) | 0.385 | 17.06 (-0.6 %) | 0.287 | 17.11 |
- Method bias on the model: none with a small dead time; -0.4 to -0.9 % with the F103-size dead loss (Ud 0.34-0.39 V),
  mostly through L fitted too low (0.24-0.31 vs 0.358 mH); with L fixed to the LCR Ld it is -0.2 to -0.4 %. Not the
  loop time, nor the noise (-0.1 %).
- Board ESC1 vs the ESC1 model with the board load, point by point (same speeds and currents): the board's |E| at
  L 0 (V - dead loss - R i) is **+1.1 to +1.4 % at 4-8 rad/s at every current** (+1.2 to +2.3 % at 2 rad/s), i.e.
  proportional to the speed: a voltage gain, not R, L or the dead-time model (those depend on the current, not the
  speed). Mean-value refit of the board points: 16.95 as fitted, 16.97 with L 0.358 fixed.
- Bus voltage does not explain it: the duty uses SUPPLY_VOLTAGE (12 / 26 V fixed, bench.cpp), the ESC1 bus was 12.04 V
  (meter) so the motor got +0.3 % more than commanded: the true gap is slightly larger (~-1.3 %).
- So: F103 -1.7 % = ~-0.7 % method (large dead time) + ~-1 % on the board side; ESC1 -1.5 % = ~-0.2 % method +
  ~-1.3 % board side. The F103 fluxzero (same voltage chain, id +-1 A, iq 0) gives 17.14 = scope: the remaining ~1 %
  appears only with the steady open-loop current (id ~0.55-1.25 A magnetising, iq ~0.4 A).
- d-axis saturation would need the incremental Ld to fall to ~0 by 1 A to bias the 3-current intercept by 1 %: not
  plausible on this motor. Board means (3 decimals) too noisy to see a curvature.
- Next (bench, owner present): scope the three phases (5 V/div, calibrated) during one openloop point (8 rad/s, 1 A,
  F103 26 V) and compare the fundamental of the line voltages with the commanded sqrt(3)|u|: applied < commanded
  -> inverter side; equal -> motor side. Also re-run openloop with the new tool to keep the raw reads (`_ol.npz`).

## 2026-12-17 09:15: #93 applied voltage on the scope in open loop (F103 6427, 26 V, owner at the bench)
`dt_f103_6427_cal_cs` (cloud 49998486222, flashed 07:15 by #84, not reflashed), Rigol DS1104Z 169.254.58.172, probes
x10 CH1 yellow = A, CH2 blue = B, CH3 green = C, grounds on the supply minus. `tools/ol_scope.py` at 283d8ee
(`--dt-json data/2026-12-16/charac_6427_perf.json`: R 0.1966, Ud 0.367, i0 0.126), 5 V/div offset -15 V (rigol_cal
applied), 0.02 s/div, 3 M points; open loop current vector 1.0 A (MC3 MT2, D0), go typed per run. Raw on the Vaio:
`C:/Dev/data/2026-12-17/ol_scope_1..3.csv/.json`, `ol_scope_f103_2.{json,log}`.
- First run (283d8ee~1): no capture, the DS1104Z ignored a :TFOR sent 0.2 s after :SING (window 0.24 s, not yet
  filled); the wait loop did not check the board and the board showed fault 2 (overcurrent) afterwards, moment unknown.
  Fixed in 283d8ee (:TFOR after 12 div + 0.5 s, repeated until STOP, Bench checks while waiting). Second run: no fault.

| point | applied (scope, phase peak) | commanded abs(u) | abs(u - dead loss) | applied / abs(u) | applied / abs(u - loss) | deficit |
|---|---|---|---|---|---|---|
| +8 rad/s | 2.698 V (AB 2.682 BC 2.708 CA 2.705) | 2.949 | 2.742 | 0.915 | **0.984** | 0.044 V |
| -8 rad/s | 2.688 V | 2.962 | 2.754 | 0.907 | **0.976** | 0.066 V |
| +4 rad/s | 1.390 V | 1.669 | 1.439 | 0.833 | **0.966** | 0.049 V |
- Virtual bench, same tool (`--no-cal`, the virtual scope has no dead time): applied / abs(u) 1.000-1.002.
- **The inverter applies ~0.05 V (phase peak) less than the openloop model assumes** (commanded minus the static
  dead-time loss), about the same at 4 and 8 rad/s: an extra loss, not a gain. The static deadtime fit underestimates the
  loss while the motor turns (by ~0.1 V along the current if the deficit is along it: Ud 0.37 -> ~0.45 V; not measured).
- Effect on KV (mean-value refit of the 14/12 board points, F103): an extra loss of 0.03 / 0.05 V along the current moves
  openloop KV by +1.3 / +2.1 % (L fixed: +0.8 / +1.3 %), i.e. the order of the -1.6 % gap. fluxzero does not see it (id
  +-1 A, the losses cancel). The fit residual grows with that simple model (1.1 -> 1.5-1.8 %): the shape of the extra
  loss (current, speed) is not known yet.
- Measured frequency vs imposed 19.10 Hz: 18.98 (+8) / 19.20 (-8) from 4.6 cycles: fit spread, to watch.

## 2026-12-17 09:45: #93 applied voltage vs current, second scope run (F103 6427, 26 V, owner at the bench)
Same setup and tool as 09:15 (283d8ee), go typed, `--points 8:0.7,8:1.3,4:0.7,4:1.3,8:1.0`; no fault (fault 0 after),
ME0. Raw on the Vaio: `C:/Dev/data/2026-12-17/ol_scope_4..8.csv/.json`, `ol_scope_f103_3.{json,log}`.

| point | applied (phase peak) | applied / abs(u) | applied / abs(u - loss) | deficit abs(u - loss) - applied |
|---|---|---|---|---|
| +8 rad/s 0.7 A | 2.679 V | 0.892 | 0.974 | 0.072 V |
| +8 rad/s 1.3 A | 2.702 V | 0.916 | 0.976 | 0.066 V |
| +4 rad/s 0.7 A | 1.361 V | 0.807 | 0.961 | 0.055 V |
| +4 rad/s 1.3 A | 1.410 V | 0.846 | 0.975 | 0.036 V |
| +8 rad/s 1.0 A (repeat) | 2.663 V | 0.904 | 0.975 | 0.068 V (09:15: 0.044) |
- Static dead-time loss of the model 0.39 V at 0.7 A, 0.42 V at 1.3 A. Deficit over both runs: 0.04-0.07 V, mean
  0.063 V at 8 rad/s (5 points), 0.047 V at 4 rad/s (3 points); no clear dependence on the current (0.7 vs 1.3 A).
  Repeat spread at +8 rad/s 1 A: 0.044 / 0.068 V. Part constant, part growing with the speed (~1 % of the voltage at
  8 rad/s): not separable with this spread.
- Conclusion for #93: the inverter applies 2.5-4 % less than the openloop model (commanded minus the static dead-time
  loss) while the motor turns: this is the source of the openloop KV -1.6 %, not the motor. The motor KV reference stays
  the scope coast / fluxzero edge-log value (17.1-17.2).

## 2026-12-17 12:00: #67 disturbances per wheel position, polar map (F103 6427, recorded data only, no board run)
- New `tools/wheel_polar.py` (wheel turn, electrical turn, order spectrum). Position = hall_count mod 90 (15 pole pairs x 6 sectors, 4° of wheel per sector), origin =
  wheel position at power-up, so only one power-up per group. The interval / sample with hall_count c is in sector
  (-c mod 90) in both directions (checked with the hall state on trace_6427fix_p2/m2).
- Data (Vaio data/): ±0.5 = 2026-12-16/ls05_noxa_T2+T5 (16/12 evening, dt_f103_6427_cal, PI 0.2/0.3, no XA, 3 passes
  each); ±1 = ls_noxa_T2+T5; ±2 16/12 = trace_6427fix_p2/m2 + cmp_grid_p2/m2 + cmp_t13_p2/m2 (one power-up, board time
  continuous); ±2 17/12 = xj_p2/m2_0/_p05/_m05 (dt_f103_6427_cal_cs, id 0 / ±0.5). Whether ±0.5 and ±1 share the origin
  is not known (hall_count near-continuous between the files, but the slow profiles don't match at the same angle).
- ±0.5: 39 stalls forward, 33 backward (sector > 3x nominal time) spread over the whole turn, not one spot. They
  repeat at the same hall sector of the electrical period: forward S1/S5/S4 = 34 of 39, backward S0 = 15 of 33
  (mean time in S0 backward 2.60x nominal, S1 forward 1.97x; S3 0.57-0.59x both ways). S0 and S1 are neighbours: the
  wheel slows at about the same electrical angle in both directions. Sectors stalling in both recordings (T2 and T5):
  forward 13, 19, 43, 70, 86 (13 and 43 four times each), backward 0 (four times), 17.
- Slow part (wheel orders 1-4) of the speed per position, forward vs backward at the same angle: r +0.88 (±0.5),
  +0.53 (±1), +0.57 (±2 16/12), +0.26 (±2 17/12). Order 1 of the speed: 14-17 % at ±0.5, 2-5 % at ±1, 0.5-5 % at ±2.
  Median |iq| per sector at ±2: 0.35-0.41 A, order 1 1.2-3.3 % (5-12 mA). Matching the 16/12 and 17/12 ±2 profiles by
  shifting is not conclusive (the best shift is different for each pair).
- Reading: the stall positions are set first by the electrical angle (15 times per turn, same zone both ways) → a
  torque or control deficit at one electrical angle (dead time per leg #99, hall edge, current offset), not a tight
  spot of the wheel. A small once-per-turn mechanical part exists (same place both ways), it decides which of the 15
  weak spots stall most at ±0.5.
- Order spectrum (synchronous average; speed from 90 sectors up to order 45, iq on a 1/3° grid up to 540): at ±0.5 the
  largest speed order is 27 (29-33 %, the presumed slot count), then 30, 15, 1-3; order 27 holds in each recording
  and direction separately (4.7-34 %, noise median 1-7 %, phase -107..-169 / +172°), also at ±1 (5-6 %). It can also be
  the 30 - 3 sideband of the electrical pattern modulated 3 times per turn (order 3 is 12-24 % at ±0.5): count the
  stator slots to tell. At ±2 the speed orders are all ≤ 5 % (1: 0.5-5 %, 30: 2.7 %). iq at ±2: 30 (2.8 %), 45,
  135, 180 (2-4.6 %) = electrical harmonics 2, 3, 9, 12; 270 (cogging if 27 slots) 0.5-1.5 % but it is also the 18th
  electrical harmonic, not separable. iq folded on one electrical turn: ±7-11 % of the mean.
- Plots: project files wheel-polar/roue_polaire.png (FR), wheel_polar_en.png (EN), printed numbers sortie.txt.

## 2026-12-17 13:40: ideal plant, does the library itself disturb? (model only, test_native/benchfw/ideal_check.py)
simfw_f103-dev (plain SimpleFOC dev ae7b3add, drivers dev 1f67e02e, F103 6427 profile) built **32 bits** (new
`ARCH="-m32 -msse2 -mfpmath=sse"` in build.sh: `long` / `unsigned long` 32 bits as on the MCU, float32 arithmetic)
with every model error off: noise 0, offsets 0, gains exact, dead time 0 (tsw = -0.625 us), coss 0, halls ideal (no
placement error, no jitter), no cogging, no h5/h7, Ld = Lq, ADC 20 bits, exact loop time 505 us, `adc_off_shift` 0
(see below). Friction kept (tc 0.177, B 0.0029; tc 0 changes nothing). Velocity PI 0.4 / 1 / Tf 0.01, current limit
2 A; safety cuts off in the model (XT0 XI0 XS0). Metrics locked to the true electrical angle.

| mode (both directions, results symmetric) | result |
|---|---|
| velocity, foc_current, SmoothingSensor, 2 / 5 / 10 rad/s | speed sd 0.017 / 0.002 / 0.001 rad/s, est = true speed; angle error = one loop of delay (0.6 / 1.9 / 4.1 deg el.) |
| same at 0.5 and 1 rad/s | **limit cycle** sd 0.43 / 0.60 rad/s (stops to 0); PI 0.2 / 0.3: sd 0.07 at 1 rad/s. Hall speed + this PI, not a model error |
| velocity, raw HallSensor (ST5) 2 / 5 | speed sd 0.042 / 0.038, iq 6th harmonic 0.11 / 0.26 A (60 deg steps: expected) |
| velocity, voltage torque (XR1) 2 / 5 | sd 0.0004 / 0.001; id 0.05-0.34 A (no ud decoupling: physical) |
| velocity, dc_current (XR1) 2 / 5 | sd 0.008 / 0.002 |
| velocity open loop 2 (1 V) / 5 (2 V) | exact speed |
| torque foc_current +-0.45 A, voltage +-1 V | steady, symmetric |
| angle (foc_current, voltage) +30 -> -30 rad, MLV3 | travel 59.97 rad (60), holds within 0.15 rad (hall step 0.07 + friction) |
| angle open loop +5 -> -5 rad, MLV0.5, 0.4 V | travel 9.98 rad |
| `--wrap`: clock crossing 2^31 and 2^32 us (new key `us0`) | 32-bit build: nothing at either wrap (5 modes). The usual 64-bit simfw shows a **false** glitch at 2^32 us (speed 6.3 for 5, angle error 45-58 deg): a model artefact, the page (wasm32) is 32 bits |

Residual once-per-electrical-turn speed ripple (2 rad/s: 0.068 then 0.024 rad/s; 5 rad/s 0.009 then 0.003) traced to
the start-up offset calibration in the model, two causes:
- **model**: the first calibration read sees the phases still off (+0.2 V `adc_off_shift`, the enable takes effect at
  the next PWM period): +5 mA on ia and ib. Like #94 on the board, but in the model. Off in this run (`adc_off_shift=0`).
- **library**: `LowsideCurrentSense::calibrateOffsets()` sums 2000 reads of ~1.65 V in a float: the sum reaches 3300 V
  where a float step is 0.24 mV, each addition rounds the same way: offset 26 uV low = **1.3 mA** with the F103 gain
  (0.02 V/A). Checked with a double sum (offset error 0). Small vs the ±6-10 mA calibration spread of the boards.

Float precision, computed (same float32 operations as the library, not run in the model, needs hours of rotation):
`angle_openloop` adds velocity_limit x Ts to a float `shaft_angle` that is never wrapped: at 0.5 rad/s (505 us loop)
the applied speed is -3 % at 1000 rad (160 turns) and **0 (stops) from ~10000 rad**; at 3 rad/s +29 % at 10000 rad,
stop at 1e5. Closed-loop angle mode: `shaftAngle()` float, resolution 1e-4 rad at 1000 rad, 0.008 at 1e5 (only
resolution). Velocity modes use differences of full_rotations: no drift.

## 2026-12-17 14:45: #104 virtual bench, first calibrateOffsets read (no board)
Model simfw_f103 with BENCH_BOARD_6427 + BENCH_6427_CS_CAL, drivers 1f67e02; libraries Arduino-FOC
bench/deadtime-compensation-dev 5cfdabf (#94 fix) and dev ae7b3ad (f103-dev, no fix).
- Before: the first read of `LowsideCurrentSense::calibrateOffsets()` returned the last ADC sample, taken while the
  driver was still disabled (no PWM period since `driver.enable()`): dev 1.850 / 1.848 V (+adc_off_shift 0.2 V), i.e.
  +0.1 mV = +5 mA offset. With 5cfdabf the first read comes 10 ms later (`_delay(10)`), phases on: no artefact.
  The boards read 0 there (empty data register before the first injected conversion, #94: -29 mA F103, -45 mA ESC1).
- Fix: `adc_empty` (default 1): 0 V until the first conversion after `_configureADCLowSide` (plant counter `nconv`).
- Same protocol on old and new builds (script mode, ST0, D0.409, PI 0.2/0.3/0.01, MLC1.1, 20 s at +-2 rad/s, stats
  after 2 s; ia / ib error = read - true while running, real amps, includes SIM_OFFS -0.01):

| build | +2 / -2 vel sd | ia / ib error [mA] |
|---|---|---|
| 5cfdabf old model | 0.066 / 0.068 | -6.7 / -9.1 |
| 5cfdabf new model | bit-identical traces | same |
| dev old model | 0.063 / 0.061 | -4.1 / -6.1 |
| dev new model | 0.179 / 0.179 | -37.5 / -38.3 |

- The 16/12 refit (5cfdabf) is unaffected: SIM_OFFS -0.01 did not compensate this artefact; velocity sd stays at the
  board's 0.063 / 0.072. dev builds now carry the boards' pre-#94 offset error (-30 mA once SIM_OFFS is taken out;
  board 13/12 velocity sd 0.16, model 0.18).
- Ideal-plant runs (PR 23 ideal_check.py, dev library): add `adc_empty=0` with `adc_off_shift=0`, or use a library
  with the #94 fix, else the #94 bias (-0.8 mV) hides the #103 rounding bias (0.3-1.3 mA).
- Web page (simulated board `BOARD_SIM`, dev library): with adc_empty 1 the page test failed (start-up wheel not
  turning at 0.3 A, offset re-centre values): the #94 error of the dev library is large on that board. Default kept
  at 0 for `BOARD_SIM` (page unchanged) until Candas decides what the page should show.

## 2026-12-17 14:20: #103 calibrateOffsets float rounding, fixes on the virtual bench (model only)
simfw_f103-dev built 32 bits (float32 as on the MCU) with 4 libraries: dev ae7b3ad, `f94` = #94 fix ddd124a
(issue-94-calib-first-read), `fixA` = f94 + sum of differences to the first reading (candas-agent/Arduino-FOC
claude/project-thread-ok19c8 71c9801), `fixB` = f94 + `double` sums (local patch, not committed). Drivers dev 1f67e02.
Ideal plant, 12-bit ADC (1 LSB = 40 mA with the F103 gain 0.02 V/A), `adc_empty=1` (first read 0 V as on the boards),
motor disabled; offset error = mean measured current after the start-up calibration, 9 zero levels 1.45-1.85 V
(`test_native/benchfw/offset_round.py`). Same noise draws in all firmwares, so differences are exact.

| noise (A, LSB) | dev (no #94 fix) | f94 rounding error (f94 - fixB), max / mean abs | fixA - fixB |
|---|---|---|---|
| 0 | -36 to -47 mA | 1.7 / 1.0 mA | 0 |
| 0.03 (0.75 LSB) | -36 to -46 mA | 0.83 / 0.38 mA | 0 (identical) |
| 0.085 (2 LSB, board-like) | -36 to -48 mA | 0.25 / 0.10 mA | 0 (identical) |

- The rounding bias shrinks with ADC noise (dither), as computed off-model: < 0.3 mA at the boards' noise, small next to
  the random part of a 2000-read mean (0.085 / sqrt(2000) = 1.9 mA here) and the ±6-10 mA board spread (#84).
- Both fixes remove it fully; fixA (float only) gives the same offsets as the double sums. fixA needs a valid first
  read (#94 fix): with a 0 V first read it falls back to the current float sum (no worse).

## 2026-12-17 15:10: #103 calibrateOffsets float rounding on real raw readings (ESC1 16/12 captures, F103 6427 26 V)
Exact check, no statistics needed: the 2000 raw readings of each calibration (BENCH_CALIB_SAMPLES) recomputed three
ways in numpy: (a) library float32 sequential sum / 2000, (b) exact float64 mean, (c) fix A float32 (sum of
differences to the first reading). Script on the Vaio only (scratchpad round103.py, not committed).
- ESC1, USB only, data/2026-12-16/calsamp_esc1_usb{,_vref}_samples.csv (2 x 10 start-up + 10 XZ, level ~2528/2540
  counts = 2.04 V, sum ~4075 V, reading sd 1.1-1.2 counts, gain 36.46 A/V): |a-b| max 12.4 uV = 0.45 mA, mean 0.19 mA;
  phase A biased the same way on every capture (-0.20 to -0.45 mA), phase B -0.09 to +0.13 mA. |c-b| max 0.004 mA.
- F103 6427, dt_f103_6427_cal_cs (cloud 49998486222, flashed 07:25), 26 V, motor never enabled (Candas' go),
  `recal_test.py --startup 10 --xz-only --samples` -> data/2026-12-17/cal103_f103{,_samples}.csv (20 captures, level
  ~1997 counts = 1.61 V, reading sd A 2.0-2.2 / B 1.4-1.5 counts, gain 37.04 A/V): |a-b| max 4.3 uV = 0.15 mA, mean
  0.064 mA; phase B always positive (+0.03 to +0.15 mA). |c-b| max 0.0025 mA. Start-up error (XZ shift) +1 to +5 mA
  (ia), -1 to +3 mA (ib): rounding is a small part of it.
- As on the virtual bench: the bias depends on the zero level and shrinks with noise; fix A removes it (÷100).
  Seen before the run and unrelated: dbg ia/ib ~-8 A with the motor disabled and Vbus NaN on this firmware.

## 2026-12-17 15:20: #103 ideal plant in rotation with the fix (model only)
`ideal_check.py` velocity cases (foc_current, SmoothingSensor, ±2 / ±5 rad/s, ideal plant, 20-bit ADC, adc_empty 1),
same simfw_f103-dev 32-bit builds as 14:20: `f94` (#94 fix only) vs `fixA` (#94 + differences to the first reading).

| case | f94: true speed sd / h1 per el. rev [rad/s], iq h1 [A] | fixA |
|---|---|---|
| ±2 rad/s | 0.017 / 0.024, 0.0087 | 0.0001 / 0.0001, 0.0000 |
| ±5 rad/s | 0.0022 / 0.0031, 0.0027 | 0.0001 / 0.0000, 0.0000 |

The residual once-per-electrical-turn ripple of the 13:40 ideal run was the float rounding of the offset sum: with the fix
the ideal plant turns without ripple (angle error = one loop of delay, as before).

## 2026-12-17 15:10-16:05: #90 AMC1301 module in series in the phases, scope setup and board current check (F103 6427)
Owner at the bench, go typed for each static_vector run. Module in series in the 3 phases (terminal blocks), OUT1-3 by
SMA -> BNC (x1, 1 MOhm) on CH1-3; phase voltage probes removed. Module data (vendor listing, docs/img/amc1301_module_listing.webp):
OUT = 1.65 V + 8.2 x Rx x I, Rx = two R100 in parallel per channel (seen by the owner) = 50 mOhm -> **0.41 V/A nominal**.
Board `dt_f103_6427_cal_cs` (cloud 49998486222), motor disabled except during the runs, 26 V limit 1 A. Raw on the Vaio:
data/2026-12-17/amc_zero_*.json, amc_sv_{a,a2,b}.csv, static_vector_amc_{a,a2,b}.log. Tools: amc_scope.py, rigol_visa.py.
- **Scope freeze explained and reproduced**: `:ACQ:MDEP 12000` (invalid with 4 channels on) stops the SCPI interpreter;
  port 5555 stayed stuck (until a power cycle), VXI-11 answered again on a new connection. pitfalls.md.
- **Zeros at standstill** (20 mV/div, screen data x10): 1.6452 / 1.6465 / 1.6451 V (+3 / +6 / +3 mA), same on two USB power
  banks, a mains USB charger and with 26 V on (motor disabled). Noise: one line at ~625 kHz + 1.875 MHz from the module
  (not its supply, nothing at 16 kHz): sd at 20 us/div 5.6 / 5.2 / 7.0 mA (charger), 11-13 mA at 1 ms/div (aliased).
- **PB11 -> CH4** (sync for later): PB11 set as output through SWD (GPIOB CRH bits 12-15 only, restored after): 0.00 / 3.33 V.
  Free in the bench firmware (RTT only, board_stm32f103_split.h).
- **Static vector** (`static_vector.py --targets 0.25 0.5 1.0 1.25 --hold 10 --imax 1.85`, phase a then --phase b),
  module = k x board (zero read at the same scale with the motor off; C board = -(ia+ib)):

| channel | k | offset | max residual |
|---|---|---|---|
| A | 1.035 | +0.001 A | 23 mA |
| B | 1.041 | +0.020 A | 14 mA |
| C | 1.043 | -0.031 A | 3 mA |

- Sum of the 3 module channels <= 22 mA. Multimeter (DVM850BL 10 A, series on A, jumps +-0.03 A: PWM ripple, 10 mA steps):
  0.23-0.29 / 0.48-0.54 / 0.99-1.04 / 1.18-1.24 A for board ia 0.273 / 0.522 / 1.039 / 1.255.
- **4 % board vs module not settled**: module gain 0.427 V/A, or the board reads 4 % low (16/12 meter calibration).
  Same k on 3 channels points to the board, not proven: DE-5000 reads the shunt 0.05 Ohm (10 mOhm steps; 1 kHz gave 0.062,
  terminal contacts). Needs a reference better than 1 % (averaging meter or DC clamp).

## 2026-12-17 16:25-16:35: #64 #90 board current readings vs AMC1301 module at the same instants (F103 6427, 26 V)
- Env `dt_f103_6427_cal_sync` (foc-testbench 728d284 + guard commit, cloud 50099398400), `tools/adc_sync.py` (fac165b).
  PB11 pulse at each reading (CH4, x10 probe), module on CH1-3 at 0.5 A/div HRES, 300k points, mean over +-0.5 us at
  the ADC trigger instant (TIM1 top, from CNT; rank 2 +1.31 us). Edge spacing scope vs DWT within 0.5-0.8 us.
  Module gain 0.41 V/A nominal (not calibrated, #91). Owner present, go typed 16:25; ME0 after each run, no fault.
- Motor disabled (driver off, readings float): board sd 87 / 83 mA, module 4.5 / 5.4 mA.
- **ME1 at 0 V** (MC4 MT0 M0, 200 readings, loop 252 us): module sd 1.7 / 3.0 mA (no real current), **board 65 / 39 mA**
  (A / B): all of it is board noise.
- Closed loop MT2 MC1, 150 readings (loop 566 us): fit board = k x module + c, residual sd:
  M5 (5.1 rad/s): 54 / 38 mA, k 0.995 / 0.946; M15 (reached 10.9 rad/s): 64 / 43 mA, k 0.946 / 0.949.
  Fast real variation (module minus 7-reading moving mean): 14 / 10 mA at 5 rad/s, 39 / 35 mA at 10.9 rad/s; board
  same filter 52 / 38 and 74 / 54 mA.
- **Conclusion**: the ~0.04-0.065 A sd of the board currents is ADC-chain noise of the board (phase A noisier than B),
  not real ripple; real ripple at the sampling instant is a few mA at standstill and low speed, ~35-40 mA at 11 rad/s.
  Module again ~5 % above the board on B (k 0.95), as in #90.
- Data (local, data/ ignored): `data/2026-12-17/adc_sync_{off,0V,v5,v15}_*.{csv,json}`, `*_scope.npz`.

## 2026-12-17 15:40: #103 large angles (thousands of turns), float precision (model only)
Question: does SimpleFOC lose float precision after many turns? Upstream dev ae7b3ad: `FOCMotor::shaftAngle()` =
`sensor->getAngle()` = `(float)full_rotations * 2π + angle_prev` (float), used by the closed loop angle mode
(`P_angle(target - shaft_angle)`); the electrical angle uses `getMechanicalAngle()` (0..2π) and `Sensor::getVelocity()`
/ `HallSensor::getVelocity()` use rotation differences or pulse times, so the FOC and the velocity mode never see the
large number. `angleOpenloop()` integrates `shaft_angle += v·Ts` in float, never wrapped. `getPreciseAngle()` (double)
is not used by the motor loop. HallSensor and Encoder split the count into integer `full_rotations` + small angle: OK.

New simfw command `turns <n>` (motor disabled; BENCH_SIMULATOR hook in bench.cpp): adds n revolutions to the hall
counter (`HallSensor::electric_rotations`) and to `shaft_angle`, as if the wheel had already turned n times. Tool
`test_native/benchfw/big_angle.py`, simfw_f103-dev 32-bit (lib dev ae7b3ad, drivers master ed05aa1), ideal plant
(ideal_check IDEAL + adc_empty 0), PI 0.4/1, both signs of the start angle; trace gains columns shaft_angle, target.

| start angle | angle foc (smooth / raw hall): step +20 rad then back | angle_openloop 0.5 rad/s | angle_openloop 3 rad/s | velocity ±2 |
|---|---|---|---|---|
| 0 | travel 19.978 / 19.980, back −28 / −3 mrad, hold limit cycle sd 2.6 / 3.7 mrad | 0.500 | 3.000 | 1.9998 sd .017 |
| ±1e3 (159 turns) | identical to 0 | **−3.3 %** | +0.7 % | identical |
| ±1e4 (1.6k turns) | identical to 0 | **stopped** | **+29 %** | identical |
| ±1e5 (16k turns) | identical (cmd step 19.9999) | stopped | stopped | identical |
| ±1e6 (160k turns) | float step 0.0625 rad ≈ one hall step (0.07): back error up to 52 mrad, hold frozen (limit cycle gone) | stopped | stopped | identical |
| ±3e6 | step 0.25 rad: travel 19.90-20.01, back up to −59 mrad | stopped | stopped | identical |
| ±1e7 (1.6M turns) | step 1 rad: travel 19.51-20.25, back error **0.3-0.58 rad** | stopped | stopped | identical |

- Closed loop angle mode with halls: no visible effect below ~5e5 rad (80k turns, ~40 km of a 6.5" wheel): the float step
  (2^(e−23), 7.8 mrad at 1e5) stays well below the hall resolution (2π/90 = 70 mrad). From ~1e6 rad the position
  resolution becomes the float step (±ulp/2: 31 mrad at 1e6, 0.5 rad at 1e7). With a finer sensor (e.g. 4096-count
  encoder, 1.5 mrad) the loss would show ~20× earlier (~3e4 rad, 5k turns): computed, not simulated.
- angle_openloop: as computed in PR 23, now simulated: −3 % at 160 turns (0.5 rad/s, 505 µs loop), stops at 1.6k turns
  (step v·Ts below half a float step), faster at 3 rad/s (+29 % at 1e4 rad: rounding up), stops at 1e5.
- Velocity mode (and the FOC itself): unaffected up to 1e7 rad, both directions.

## 2026-12-17: #106 VREFINT read with the phase currents, F103 6427, motor disabled (PWM off), 26 V on
Env `dt_f103_6427_cal_vref` (foc-testbench 4ab9a98, cloud 50108579857), flashed by pyocd, motor disabled, magic OK.
JSQR 0x28B9E0 = 3 conversions: ch15 (A), ch13 (B), ch17 (VREFINT, 239.5 cycles). `adc_sync.py --tag vref_off1/2`
(200 readings each, scope with the AMC1301 module, no timeouts). Data: `data/2026-12-17/adc_sync_vref_off*`.

| run | A raw sd [LSB] | B raw sd [LSB] | A / B [mA] | VREFINT sd [LSB] | VREFINT range | corr A / B | ratio sd A / B [LSB] | module A sd [mA] |
|---|---|---|---|---|---|---|---|---|
| off1 | 3.12 | 3.28 | 93 / 93 | 0.91 | 1475-1479 | 0.20 / 0.21 | 3.16 / 3.29 | 4.4 |
| off2 | 2.85 | 3.13 | 85 / 89 | 0.87 | 1475-1479 | 0.11 / 0.14 | 3.01 / 3.23 | 3.7 |

- ADC floor (reference + converter) ~0.9 LSB; VDDA ~3.33 V with VREFINT at its typical 1.20 V.
- A and B ~3 LSB with PWM off: 3x the floor, almost uncorrelated with VREFINT, a ratiometric correction does not help.
  The noise is in the analog signal before the ADC, and it is there without switching.
- Higher than with the motor enabled at 0 V (65 / 39 mA, f6adb43) and than on 3.3 V only (1.0 / 1.7 LSB, #64):
  with all MOSFETs off the sense inputs see the floating phase (to check with the ⚡ runs).

## 2026-12-17 18:15: #106 ⚡ VREFINT with the phase currents, motor enabled at 0 V, sample time 71.5 / 28.5 / 1.5 cycles
Same env and flash as above (owner present, « go » in the thread). `adc_sync.py --cmds "MC4;MT0;M0;ME1"` (ME0 after
each), then `"XN6,<code>;MC4;MT0;M0;ME1"` with code 6 / 3 / 0 (ADC /6; XN reply 8.1 / 0.026 back). No timeouts, motor
disabled and no fault at the end. Data: `data/2026-12-17/adc_sync_vref_{on,smp}*`.

| run | A / B raw sd [LSB] | A / B [mA] | VREFINT sd [LSB] (range) | corr A / B | ratio sd A / B [LSB] | module sd A / B [mA] |
|---|---|---|---|---|---|---|
| on1 | 2.22 / 1.86 | 66 / 52 | 1.04 (1471-1477) | -0.21 / -0.21 | 2.87 / 2.55 | 5.6 / 6.2 |
| on2 | 2.11 / 1.80 | 63 / 50 | 1.02 (1470-1476) | -0.26 / -0.20 | 2.81 / 2.48 | 5.8 / 6.2 |
| 71.5 cy | 2.34 / 1.99 | 69 / 56 | 1.07 (1471-1476) | 0.18 / -0.21 | 2.52 / 2.69 | 6.1 / 6.2 |
| 28.5 cy | 2.30 / 1.82 | 68 / 51 | 1.02 (1471-1477) | -0.06 / -0.23 | 2.76 / 2.52 | 5.7 / 6.3 |
| 1.5 cy | 2.38 / 2.06 | 70 / 58 | 1.03 (1471-1476) | -0.22 / -0.27 | 3.02 / 2.79 | 6.1 / 5.7 |

- ADC floor with PWM on: VREFINT 1.0 LSB (0.9 off), mean 3 LSB lower (VDDA ~+7 mV with the motor enabled).
- A / B 2.1-2.4 / 1.8-2.1 LSB: about twice the floor; VREFINT correlation weak and negative, a ratiometric correction
  makes it worse. Sample time 1.5 to 71.5 cycles: no change (as on 13/12, 7abce04).
- Conclusion: the excess noise (~1.8 LSB A, ~1.5 LSB B above the floor) is in the analog signal at the ADC inputs. It is
  higher with all MOSFETs off (3 LSB) than with PWM on, and low on 3.3 V only (#64): it grows with the bus voltage
  on the phase. Next: probe on the ADC pins (needs soldering), or averaging several conversions.

## 2026-12-17 21:10: #106 amp output A on the scope vs board reading, F103 6427 after the R25L / R30L repair

- Env `dt_f103_6427_cal_vref` (cloud 50108579857), tools at 8663e65 + `--coup AC`. Motor disabled (PWM off), no
  command sent. Supply state during the scope capture not confirmed by the owner (26 V switched off then on again
  while the probes were placed).
- Probe pins soldered on R25L / R30L tore off (both resistors damaged), replaced with parts from a donor board.
  Board raw at rest (adc_sync.py --no-scope, 200 readings): before the damage (18:10, 26 V) A 2276 / B 2273;
  damaged: A 4094 / B 4095 (stuck at full scale); after repair: A 2614 -> 2648 -> 2615 (moving, contact or value),
  B 2482; sd A 1.8 / B 1.9 LSB. Offsets 340 / 210 LSB higher than before: donor resistor values or supply state,
  current gain not checked (DC 1 A against the AMC1301 modules needed before any motor test).
- Free-running capture of the A pin (CH1 x1, AC, 5 mV/div, BWL 20 MHz, 300k points, 40 ns, 12 ms): sd 0.50 mV =
  0.62 LSB (0.33 LSB after a 1 us moving average), peak-peak 15.9 mV, largest line ~512 kHz (source unknown).
  Includes the scope floor (not measured). Board reading of A at the same time: 1.8 LSB.
- Reading: with PWM off the A pin is 3-5x quieter than the board reading: most of the noise looks added inside the
  MCU (ADC input / sample capacitor / ground), not on the amp output. Not yet at the sampling instants: the
  synchronised capture (adc_pin_sync.py) failed (no trigger, then :ACQ:MDEP channel count, see pitfalls.md).
- Files (Vaio, foc-testbench-106): data/2026-12-17/adc_sync_offsets_*.{csv,json}, data/2026-12-17/quick_a_free_220754.npy (CH1 volts, 40 ns).

## 2026-12-17 21:21: #106 amp output B on the scope vs board reading, F103 6427, 26 V, motor disabled

- Same env, firmware and method as the entry above (free-running capture, CH1 x1 now on the B amp output, AC,
  5 mV/div, BWL 20 MHz, 600k points, 40 ns, 24 ms; CH2 off). 26 V on (confirmed), motor disabled (PWM outputs off:
  TIM1 CCER 0x888, no CCxE bit), no command sent.
- B pin: sd 0.64 mV = 0.80 LSB (0.48 LSB after a 1 us moving average), peak-peak 17.5 mV, lines ~472 / 512 / 551 kHz.
  Board reading of B just after: 2.1-2.2 LSB (two runs of 200).
- Board offsets at 26 V after the repair: A 2475-2479 / B 2482-2483 (A 2615 earlier was with the 26 V off).
  A sd 1.7-3.5 LSB between the two runs.
- Confirms A: with PWM off the amp output is ~3x quieter than the board reading; most of the noise is added inside
  the MCU (ADC input / sample capacitor / ground). Still to do: at the sampling instants with PWM on.

## 2026-12-17 21:25-21:45: #106 amp outputs at the sampling instants (adc_pin_sync.py), F103 6427, 26 V, motor connected

- Same env / firmware. CH1 = A, CH2 = B (x1, AC, 5 mV/div), CH4 = PB11; `--mdep 300000 --tdiv 0.001` (3M did not
  finish in 5 min over VXI-11), n 50 (disabled) / 30 (enabled: 50 readings do not fit in 12 ms).
- Motor connected, disabled (21:32, one ground clip, CH2 without its own): board sd A 3.9 / B 4.1 LSB (~2 with the
  motor unplugged), pin at the sample A 0.69 / B 3.6 LSB (B probe without ground: probe pickup likely), corr 0.42 /
  0.46, no transient around the sampling instant. Raw at rest 2347 / 2344 (2477 / 2482 with the motor unplugged).
- ⚡ owner's go, `--cmds "MC4;MT0;M0;ME1"`: run 1 failed (45 PB11 edges for 50 readings), ME0, disabled checked.
  Run 2 (new go, second ground clip on CH2): **overcurrent cut (fault 2) at enable**, before the capture: data not
  representative (motor already disabled). Board currents at rest, disabled, after it: A -0.5 / B +3.7 A; after a
  power cycle with 26 V and motor connected: A -1.3 / B +2.7 A. The disabled reading is not a valid offset check
  (DC level moves ~140-280 LSB with motor plugged / PWM on), so false trip (offsets / gain after the R25L / R30L
  repair) vs real current is not settled. Next: DC 1 A gain check against the AMC1301 modules before another try.
- Files (Vaio): data/2026-12-17/adc_pin_sync_{sync_off_motor_223243,pwm0V_motor_223915}*, adc_sync_after_{oc,reboot}_*.

## 2026-12-17 23:03: #106 ADC noise floor on the other motor's current amps (healthy, no current), F103 6427, 26 V

- Env `dt_f103_6427_cal_xadc`, foc-testbench 06221f5, cloud run 50167386877. 26 V on, left motor connected by the
  owner, motor disabled before the flash and during all runs (enabled 0, velocity 0, fault 0), no command sent.
  Firmware ran its usual 2 s offset calibration (PWM at 0 V) at boot. JSQR 0x3535CF.
- `adc_sync.py --no-scope --n 200 --tag xadc`, 3 runs. sd = np.std; robust sd = 1.4826 x MAD (from the CSV, x1 only:
  x2 is not in the CSV).

| run | A raw sd | B raw sd | x1 PC3 (ch13) mean / sd / min-max | x1 robust sd | x2 PC0 (ch10) mean / sd / min-max | corr x1 A/B | corr x2 A/B |
|---|---|---|---|---|---|---|---|
| 1 | 0.55 | 3.22 | 2268.3 / 2.34 / 2263-2274 | 2.97 | 1978.2 / 1.91 / 1973-1981 | -0.21 / -0.01 | 0.11 / 0.23 |
| 2 | 0.81 | 3.25 | 2267.7 / 7.00 / 2206-2293 | 2.97 | 1978.5 / 2.02 / 1973-1983 | 0.05 / -0.12 | -0.02 / 0.00 |
| 3 | 0.83 | 2.98 | 2268.3 / 5.46 / 2223-2313 | 2.97 | 1978.7 / 1.76 / 1973-1982 | -0.01 / -0.02 | 0.10 / 0.21 |

- **A is stuck at 4095** (median 4095, min 4089) in all runs: amp A output saturated, consistent with the resistor
  that came off tonight. Its sd is meaningless (clipped). B: median 2288, sd ~3 LSB.
- x1 (PC3): core noise ~2.3-3 LSB, plus rare spikes (7 and 4 samples > 10 LSB from the median in runs 2-3, up to
  -62 / +45 LSB) that inflate sd to 5-7 LSB. x2 (PC0): mid-scale (1978, not 0 / 4095), so PC0 does read an amp
  output (or another mid-rail source); sd 1.8-2.0 LSB, no spikes. Correlations with A / B all weak (|r| <= 0.23).
- Reading: on a healthy amp with no current and no switching on its bridge, the board reads ~2 LSB (PC0) to ~3 LSB
  (PC3 core). B on the repaired side (~3 LSB) is in the same range: no extra noise from the B repair visible here.
- Files (Vaio): data/2026-12-17/adc_sync_xadc_2303{39,42,48}.{csv,json}.

## 2026-12-17 23:10-23:12: #106 ADC noise: Vbus regular conversion and SWD activity ruled out, F103 6427, 26 V

- Envs `dt_f103_6427_cal_xadc` (cloud 50167386877) then `dt_f103_6427_cal_xadc_novbus` (foc-testbench ca2206c, cloud
  50169319458: no runtime Vbus regular conversion on PC2), flashed by pyOCD with the motor disabled and still. 26 V on,
  motor disabled in every run (enabled 0, velocity 0, fault 0 before and after), no command sent. JSQR 0x3535CF.
- `adc_sync.py --no-scope --n 200`, 3 runs each, with and without `--quiet-swd 1` (no SWD access for 1 s after
  arming; the 200 readings take 38 ms, loop 188 us, so the whole capture is SWD-quiet). sd = np.std, LSB, runs 1/2/3.
  A stuck at 4095 (ignored). x1 = PC3, x2 = PC0 (other motor's amps).

| firmware | SWD quiet | B sd | x1 sd | x1 robust sd | x1 spikes > 10 LSB | x2 sd |
|---|---|---|---|---|---|---|
| _xadc | no | 1.92 / 1.72 / 1.83 | 6.04 / 4.54 / 8.35 | 2.97 (all) | 3 / 2 / 7 | 1.68 / 1.52 / 1.49 |
| _xadc | 1 s | 1.83 / 1.75 / 1.73 | 8.56 / 4.74 / 8.47 | 2.97 (all) | 6 / 3 / 3 | 1.76 / 1.63 / 1.66 |
| _xadc_novbus | no | 3.50 / 3.07 / 2.80 | 3.44 / 6.50 / 3.60 | 2.97 (all) | 2 / 5 / 3 | 1.72 / 1.57 / 1.66 |
| _xadc_novbus | 1 s | 2.29 / 2.11 / 2.16 | 6.58 / 4.53 / 6.35 | 2.97 (all) | 3 / 1 / 5 | 1.66 / 1.66 / 1.74 |

- Neither the Vbus regular conversion nor SWD reads during the capture change the noise: x2 stays 1.5-1.8 LSB, x1 core
  stays 2.97 robust with its spikes (1-7 per 200, up to ~±80 LSB), in all four cases. B moved from ~1.8 to ~2.1-3.5
  LSB after the reflash (it was ~3 at 23:03 on _xadc too): varies from boot to boot, not with the firmware change.
- Board left on `_xadc_novbus`. Files (Vaio): data/2026-12-17/adc_sync_{xadc,novbus}_q{0,1}_23*.{csv,json}.

## 2026-12-17 23:25: #106 ADC averaging test (600 consecutive conversions), F103 6427, 26 V, motor disabled

- Env `dt_f103_6427_cal_burst` (foc-testbench 4367b60, cloud 50171965187), flashed by pyOCD with the motor disabled
  and still (enabled 0, velocity 0 before and after). No motor command. `adc_burst.py --runs 3`, two sessions 5 s apart
  (s1, s2). 600 injected conversions, one per PWM period. LSB, np.std; ratio = sd(mean of N) * sqrt(N) / sd1
  (1.0 = noise drops as 1/sqrt(N)). A stuck at 4095 (ignored). x1 = PC3, x2 = PC0 (other motor's amps).

| chan | session | sd1 (runs 1/2/3) | ratio N=2 | N=4 | N=10 | N=16 | sd of means of 10 | sd of means of 16 |
|---|---|---|---|---|---|---|---|---|
| B | s1 | 4.05 / 3.93 / 3.82 | 1.28-1.29 | 1.37-1.47 | 1.03-1.09 | 1.22-1.35 | 1.29-1.33 | 1.24-1.29 |
| B | s2 | 2.70 / 2.75 / 2.68 | 1.26-1.28 | 1.44-1.46 | 1.47-1.53 | 1.84-1.89 | 1.26-1.31 | 1.24-1.27 |
| x1 | s1 | 5.81 / 6.90 / 3.20 | 0.92-1.07 | 0.96-1.23 | 1.07-1.59 | 1.17-1.88 | 1.61-2.33 | 1.51-2.02 |
| x1 | s2 | 3.96 / 4.97 / 4.49 | 0.90-1.06 | 0.98-1.19 | 1.18-1.48 | 1.29-1.73 | 1.68-2.07 | 1.45-1.86 |
| x2 | s1 | 1.65 / 1.67 / 1.66 | 1.00-1.07 | 0.95-1.14 | 0.80-0.82 | 0.65-1.14 | 0.42-0.43 | 0.27-0.47 |
| x2 | s2 | 1.64 / 1.61 / 1.66 | 1.04-1.07 | 1.03-1.05 | 0.77-0.86 | 0.81-0.97 | 0.40-0.44 | 0.34-0.39 |

- x2 (PC0): white noise, averaging works fully (ratio ~1 or below; 1.65 -> 0.42 LSB at N=10, ~0.35 at 16).
- B: ratio > 1 from N=2: a slow / correlated part. The mean of 10 or 16 stops at ~1.25-1.3 LSB in both sessions,
  although sd1 went from ~3.9 to ~2.7 between them (same firmware, 5 s apart): the fast part changes, the slow floor
  does not.
- x1 (PC3): spikes (robust sd 1.5-3 vs sd 3.2-6.9) and a floor of ~1.5-2 LSB at N=10-16.
- Only 600 samples (37 means at N=16): ratios at 16 are rough (~±12 %).
- Board left on `_cal_burst`. Files (Vaio): data/2026-12-17/adc_burst_s{1_232519,2_232529}.{npy,json}.

## 2026-12-17 23:39-23:40: #106 ADC noise on a GD32F103 board (GD32 3946), same burst firmware, 26 V, motor disabled

- Board: GD32 3946 (gen 1 mainboard, GD32F103RC: Cortex-M3 r2p1, UID ...3946), on ST-Link 580053001000004E51544E4E
  (moved from the 6427), power button bridged, 26 V. Its previous firmware (EFeru `bench-58-usart` v20, probably)
  replaced: env `dt_f103_6427_cal_burst` (4367b60, cloud 50171965187) flashed by pyOCD (`flash58.py`) after the owner
  confirmed the wheel was still. dbg.magic ok, enabled 0 before and after every run. No motor command. The 6427 gains /
  offsets do not fit this board: results in LSB only.
- `adc_burst.py --runs 3` twice (b1, b2, 5 s apart), `adc_sync.py --no-scope --n 200` 3 times. Same ranks as the
  6427: A, B, x1 = PC3, x2 = PC0. Ratio = sd(mean of 10) * sqrt(10) / sd1.

| chan | sd1 (6 runs) | robust sd1 | sd of means of 10 | ratio N=10 | adc_sync sd (3 runs) | STM32F103 6427 (23:25) |
|---|---|---|---|---|---|---|
| A | 4.5-5.8 | 3.0-4.5 | 1.42-1.69 | 0.77-1.15 | 3.6-3.9 | stuck at 4095 |
| B | 3.1-3.8 | 3.0-4.5 | 1.16-1.29 | 1.01-1.29 | 2.5-2.6 | sd1 2.7-4.0, mean of 10 ~1.3 |
| x1 PC3 | 2.9-3.5 | 1.5-3.0 | 1.53-1.78 | 1.63-1.84 | 2.4-2.6 | sd1 3.2-6.9, mean of 10 1.6-2.3 |
| x2 PC0 | 4.4-4.8 | 1.48 | 1.16-1.71 | 0.79-1.22 | 4.4-4.9 | sd1 1.65, mean of 10 0.42 |

- Single readings: GD32 board 3-6 LSB, about 1.5-3x the STM32 board on the same channels (PC0 4.5 vs 1.65).
- Not gaussian: a narrow core plus a high tail ~+10-15 LSB above the median (A: 20 % of samples > median+6; PC0
  12 %, B 8 %, PC3 1 %). On PC0 the core is very narrow (robust sd 1.48: one value holds ~45 %), the tail makes sd1.
- Averaging: A, B and PC0 average like independent noise (ratio ~1), PC3 has a slow part (ratio ~1.7) as on the
  STM32. Means of 10: 1.2-1.7 LSB on all channels, vs 0.42 on the STM32's PC0 and ~1.3 on its B.
- Different board (amps, layout, supply): this does not separate MCU from board noise. Board left on `_cal_burst`,
  motor disabled. Files (Vaio): data/2026-12-17/adc_burst_gd32_3946_b{1_233950,2_233955}.{npy,json},
  adc_sync_sync_2340{08,11,17}.{csv,json}.

## 2026-12-17 23:05-00:30: #107 edge cases on the ideal plant, virtual bench only

SimpleFOC dev ae7b3add, drivers 624b9125, 32-bit native builds (f103-dev, sim-hall / sim-encoder / sim-sensorless
with BENCH_NO_DEADTIME), XR1, safety cuts off. Hub (F103 6427), gimbal and drone motor sets; halls, encoder,
MXLEMMING. Full table by severity: [edge-cases-2026-12-17.md](edge-cases-2026-12-17.md); scripts
`test_native/benchfw/edge_cases/`. Main numbers: sensorless voltage mode drone 0 -> 500 rad/s loses the rotor, 37-48 A
continuous; one lost hall interrupt stalls the raw HallSensor for good at 2 rad/s (fix "read the 3 pins in each
handler": no stall, 13 -> 4 A peak at 10 rad/s); voltage mode transients 10-77 A; enable() while turning 4.7-8.5 A
(hub, limit 2), 19-36 A (drone, limit 10); torque mode change at speed 11 A; encoder pp check blind to +-1 above 12 pp.

## 2026-12-18 00:45-01:40: #107 random edge case campaign, virtual bench only

`edge_cases/fuzz_campaign.py 0 2000` (same builds as the entry above): 102 / 2000 runs with an anomaly, 71 after a
hall fault; without fault: sensorless drone stalls with 12-56 A continuous in 28 / 203 runs; drone torque reversal at
full speed 25-62 A (limit 10). No NaN, no current while disabled. Details: docs/edge-cases-2026-12-17.md (random campaign).

## 2026-12-18 08:00: #107 current-limited supply (CC), virtual bench only

`edge_cases/supply_limit.py` (f103-dev dev32, ideal plant, cbus 1 mF, supply limit isrc, absorbs nothing): foc_current,
MLC5, 10 -> 30 rad/s with isrc 0.3 A: bus collapses to 3.8 V and stays there, uq latched at the 13 V limit, speed stuck
at 5.7 rad/s even after the target goes back to 10; only target 0 releases it. isrc 0.15 A, MLC2: bus 0.1 V, motor stopped,
uq 13 V. isrc >= 0.5 A: recovers, but deceleration pumps the bus to 64-67 V. Voltage mode: bus 2-4 V while above the
supply's power. No runaway above the target in these runs.
## 2026-12-18: virtual bench, duty of exactly 0 or 1 (no issue yet), plant.cpp fix

- Found by the Arduino-FOC-sim thread on its own copy of plant.cpp: with a duty of exactly 0 or 1 the timer has no
  compare edge, so no dead time, and that side stays on the whole period. The model still built the dead-time window
  from `D +- tdf`: with `tdf` = 0 (perfect stage) the only segment's middle is the carrier minimum, so a phase at 0
  floated (diodes) and D = (1, 0, 0) gave no current at all; with `tdf` > 0 a phase at 0 or 1 got a dead time
  `tdf * Ts` per period that the board does not have. Fix: D <= 0 -> low side on all period, D >= 1 -> high side on
  all period; the ADC model follows (low side never turned off at D = 0, settled when the previous duty was 0).
- Direct plant check (locked rotor, R 0.155, 26 V, 16 kHz, rds 5 mOhm, i_a after 50 ms):

| tdf | duties | before | after |
|---|---|---|---|
| 0 | 1, 0, 0 | 0.04 A | 108.3 A |
| 0 | 0.95, 0.47, 0 | 51.3 A | 77.5 A |
| 1.455 us | 1, 0, 0 | 103.2 A | 108.3 A |
| 1.455 us | 0.95, 0.47, 0 | 73.5 A | 75.1 A |

- Where the bench firmware reaches 0 / 1 (debug build printing every such period): f103 and esc1 profiles only at
  start-up (driver enabled, all duties 0, during the offset calibration, rotor still) and 1-4 periods at each `ME1`;
  never while running, also at the 15 rad/s target (voltage limited to 12.6 rad/s) or open loop `DB3 M20`: the SVPWM
  centre keeps every duty inside (0, 1). Saturation (`MLU24`, sim boards) does reach 0 (0.469, 0.95, 0).
- F103 6427 profile (bench/deadtime-compensation-dev 5cfdabf, drivers 1f67e02), trace_run protocol PI .2/.3, D .409,
  12 s: same until the first rounding difference (7.6 s sim time), then the same statistics:

| target | true w sd before / after | vel sd before / after | iq before / after | true id sd before / after |
|---|---|---|---|---|
| 2 | .0657 / .0646 | .0735 / .0727 | .526 / .526 | .0379 / .0378 |
| -2 | .0635 / .0641 | .0748 / .0752 | -.527 / -.526 | .0404 / .0391 |
| 0.5 | .3115 / .3075 | .3086 / .3125 | .547 / .545 | .1353 / .1312 |
| 5 | .0564 / .0564 | .0866 / .0866 | .556 / .556 | .0518 / .0518 |
| 15 (12.6 reached) | .0161 / .0162 | .0861 / .0854 | .621 / .620 | .1315 / .1300 |

- `examples/smoke.txt` on f103, esc1, f103-dev: identical up to the overcurrent cut of the static vector (angle after
  the cut 121.7 / 117.8 deg) and, esc1, the 3rd digit of the closed loop rows. Edge case `saturation.py` (PR 28,
  ideal plant, f103-dev 64-bit): identical except the 2nd decimal of one row: the ideal plant's `tsw = -td` leaves a
  tdf of ~-2e-10 (float dead_zone), not 0, so it never had the floating phase.
- Conclusion: no published result moves (F103 profile, web page presets, low speed, ripple, edge cases); the known
  sim / board gaps (id 6th harmonic while turning, 2x electrical speed line) are not this bug: duties stay away from
  0 and 1 when running.

## 2026-12-18: virtual bench on the Arduino-FOC-sim submodule (Candas1/simplefoc-work#108), before / after (no board)

- `test_native/benchsim/plant.cpp` / `plant.h` removed: the model now comes from the submodule
  `ext/arduino-foc-sim` (candas-agent/Arduino-FOC-sim, `sim/model`). Bench firmware, `simfw.cpp`, board profiles
  (F103 6427 fit, ESC1, GD32), stubs and tools stay here.
- Tag v0.1.0 alone is NOT identical: it had only the phase-state part of the duty 0 / 1 fix (PR 29). Smoke: the angle
  after the static vector's overcurrent cut goes back to the pre-fix value (f103 117.8 -> 121.7 deg el., gd32f130
  and esc1 closed loop rows move in the 3rd digit). Direct plant check (locked rotor, R .155, 26 V, tdf 1.455 us,
  duties .95/.47/0): 75.15 A here, 73.39 A with v0.1.0. The rest of the fix (no dead-time window at 0 / 1 in the
  integration step, settled ADC at 0) was pushed to Arduino-FOC-sim dev 884c1c1 (Candas OK, no release yet); the
  submodule is pinned there. Its own full series (459, dev ae7b3ad): v0.1.0 = stored reference exactly; with the
  fix same pass / fail (437 / 0 failed / 15 known / 7 fail on ref), only 10 `@dead_time` scenarios move in the
  3rd-4th digit; reference regenerated, self-tests pass.
- Before = main + PR 30 (c. josvbh), after = this branch; same compiler, libraries Arduino-FOC bench 5cfdabf / dev
  ae7b3ad, drivers 1f67e02. Bit-identical outputs (diff of the whole output / trace files):
  smoke.txt on gd32f130, esc1, f103, f103-dev, f103 6427 _cal; `benchsim compare`; F103 6427 ripple protocol of
  16/12 (+-2 rad/s, seeds 1007/2007/3007, 22 s, CSV traces identical; vel sd .063-.070, true w sd .049-.060);
  `offset_round.py 0.085`; `ideal_check.py` 32-bit, with and without `--wrap`; `big_angle.py`; `charac_check.py
  --profile gd32f130 --quick`; `lowspeed_floor.py --fw simfw_f103_cal` (floor +-0.85 rad/s, ST2 SV5); duty 0 / 1
  plant check. Edge cases (PR 28 branch merged into both sides, 32-bit sim-* builds): the 11 scripts, the three
  `battery.py` motors x 3 sensors, `fuzz_campaign.py 0 100`: identical. (Seed 29 differs from the 17/12 stored
  results file, before and after alike: that file predates the duty 0 / 1 fix.)
- `tools/charac_run.py` against `simfw_f103_cal serve` (real time, not deterministic), before / after: R 0.1622 /
  0.1620, KV fluxzero 17.19 / 17.24, tc 0.177 / 0.176, B 0.00296 / 0.00306, J 0.00583 / 0.00577 (inertia with
  --no-edge-log), openloop KV 16.99 / 17.01, tc .1806 / .1806: within the run-to-run scatter.
- Tool bug, before and after alike: `charac_run.py all` stops at the inertia step on the simulator with "hall_edges
  buffer overflow: ~6100 entries lost" (`free_coasts` drains the driven edges with `read_hall_edges()`, which raises
  on overflow instead of dropping them). Not fixed here.

## 2026-12-19: #99 dead time per inverter leg on the F103 6427 model (no board)
New model keys (Arduino-FOC-sim `sim/model`, branch claude/project-thread-u7kq47 9f41b2f, pinned here): per leg
`dta` / `dtb` / `dtc` extra dead time [s] (a loss that follows the sign of that leg's current) and `dsa` / `dsb` /
`dsc` edge shift [s per period, + = less high side time] (a voltage offset of the leg). simfw takes them by board
channel. Fix in simfw: with `SIM_SWAP_PHASE_AB` the current sense offset / gain errors (`offa` .. `gainb`) stayed on
the motor phase instead of the board channel; with the 6427 gains (0.351 / 0.429, cancelled per channel by the _cal
shunts) the swapped model read one phase 5.8 % high: its velocity 2x line went 0.040 / 0.014 (+2 / -2) and is now
0.026 / 0.029 like the normal wiring. Normal build bit-identical with all new keys 0. Arduino-FOC-sim quick series
19 / 19.
Tool `test_native/benchfw/leg_deadtime.py` (simfw_f103_cal and _swab, Arduino-FOC 5cfdabf, drivers 1f67e02): the
trace_run protocol of 16-17/12 (+-2 rad/s, PI 0.2/0.3/0.01, D 0.409, MLC 1.1, ST0, 22 s, trace 0.5 ms, 3 seeds x 2
directions), edge errors per firmware sector with the edge_spacing.py method, harmonics over the 6 sectors.

| +2 / -2 | edge errors h1 [deg el.] | h2 | velocity h2 [rad/s] |
|---|---|---|---|
| board, wires as built (xj_*_0) | 1.07@-103 / 1.73@-108 | 0.89@66 / 0.78@84 | 0.0385 / 0.0374 |
| model | 1.24@-122 / 1.27@-123 | 0.66@76 / 0.63@61 | 0.029@47 / 0.028@-175 |
| board, phases A / B swapped (swab_*, 2 runs) | 3.46@-121 / 4.08@-115 | 0.81@-6 / 0.53@-19 | - |
| model swapped | 1.35@-117 / 1.26@-119 | 0.60@2 / 0.67@-18 | 0.026 / 0.029 |

- The model already gives the board's edge pattern with the wires as built (sector by sector within ~0.7 deg) and
  the h2 of the swapped wiring. **The swap "doubling" is a 1x electrical edge error (h1 1.3 -> 3.5-4.1 deg) with the
  same phase in both directions** (-115..-121), i.e. it looks like an edge placement shift, not a speed ripple.
- Per leg, one at a time (both wirings, similar): 0.3 us extra dead time on one leg (0.12 V, a third of the whole
  dead-time loss) moves the edge h2 by 0.34-0.46 deg, h1 by 0.06-0.40, the velocity 2x line by 0.014-0.020 rad/s,
  id h6 0.005 -> 0.006-0.008. 0.1 us edge shift on one leg (0.04 V DC) moves the edge h1 by 1.0-1.35 deg (a strong
  1x term), h2 < 0.11. **Both rotate the vector between the two directions** (velocity h2: dta -162 / -19 deg,
  dtb -72 / +110; edge h1 for ds: -34 / +37): the board's extra 2x line (0.015 @ 85 / 115) and the swap's extra h1
  (2.1 @ -123 / 2.8 @ -113) keep their phase. Fit of the leg differences on both (10 complex values): dt
  -0.09 / +0.05 / +0.04 us, ds -0.03 / -0.02 / +0.05 us, residual 3.7 of 4.3: **per leg dead time or edge shift
  does not explain the board gaps**. Rough upper bounds (the effect a value would add against the board - model gaps): leg dead-time differences
  <~0.2 us (~25 % of the 0.89 us effective), edge shifts <~0.05 us.
- id h6 (board 0.044 A, model 0.005): per leg values change it by < 0.003. Static dead-time knee and the openloop
  running loss (#93): the static fit uses 6 angles x 2 directions and the openloop fundamental sees the mean of the
  legs, so leg differences average out in both (reasoning, not run).
- Left (board): a direction-independent 1x edge shift that depends on which board channel drives which motor phase:
  PWM coupling into the hall inputs (a board leg's switching moving the hall edge) fits that description and is not
  in the model. Scope test to tell: hall line + phase node of each leg at 2 rad/s, wires as built and swapped
  (does a hall edge jitter / move near a switching edge of one leg?); per leg gate timing on the soldered V0BL /
  V1BL / V0CL / V1CL pins (dead time of legs B and C at both current signs) to confirm the < 0.2 us bound.

## 2026-12-19 02:30: #99 per leg dead time, sweeps without the linear fit (no board)
Candas asked to vary the leg dead times directly to be sure. `test_native/benchfw/leg_deadtime_sweep.py` (same builds,
protocol and metrics as the entry above; each case run, 3 seeds x 2 directions x 2 wirings, scored against the board:
edge error h1 / h2 as built and swapped + velocity 2x line x 100 as built; "cal" = as-built part of the score).
Reference model: score 4.27, as built 2.37.
- One leg at a time, -0.3 / -0.15 / +0.15 / +0.3 / +0.6 us (15 cases): the swapped-wiring 1x edge error stays at
  0.8-1.8 deg (board 3.5-4.1) for every value; best total 4.16 (dtb +0.15). The velocity 2x line magnitude can reach
  the board's (dtc +0.3 us: 0.043 / 0.039 against 0.041 / 0.037), but not its phase: the as-built score gets worse
  (2.37 -> 5.14 at dtc +0.3).
- Grid of the 3 legs, 0 .. 0.5 us by 0.1 (90 cases, lowest leg 0): best as-built score 2.11 (legs A 0, B +0.2,
  C +0.1 us) against 2.37 without, i.e. 11 % of the gap; total score never below 4.12. Velocity 2x line 0.030 / 0.031
  there; cases with the board's magnitude (B +0.2 C +0.2: 0.037 / 0.037) keep the wrong phase.
- Common dead time (tsw, all legs): no change of the 2x line or the edge pattern (h1 1.23-1.38, h2 0.59-0.69); id h6
  grows with it (0.005 at the fitted value, 0.011 / 0.018 / 0.030 at +0.15 / +0.3 / +0.6 us; board 0.044), but the
  static D 0.37 V fixes the mean dead time: the id h6 gap stays a shape question (node capacitance, 16/12 entry).
- Confirms the linear fit: no set of leg dead times reproduces the board's swapped-wiring edge pattern, and the
  best one removes only ~10 % of the as-built gap. Leg differences above ~0.2 us make the as-built fit worse.

## 2026-12-20: simplefoc/Arduino-FOC#529 `_sign` = `__builtin_signbit` on the ESC1 (no issue, project thread; USB only, no motor)
- Envs sign529_dev (simplefoc dev ae7b3ad) / sign529_pr (PR head 309c294), foc-testbench 75d4006, cloud build
  50671810250, flashed with OpenOCD (probe 0669FF485671664867233960), compute only (no driver), serial COM8.
  Board on USB only (Vbus read 3.88 V by the previous firmware, ME0 before the flash).
- `_sign(x)` for -2.5 / -0.1 / -0.0 / 0 / 0.1 / 2.5 (float) and -2.5 / 0.1 (double):
  dev -1 / -1 / 0 / 0 / 1 / 1, -1 / 1; PR -2147483648 / -2147483648 / -2147483648 / 0 / 0 / 0, -2147483648 / 0.
- angleOpenloop() step as in absoluteZeroSearch() (target 1.5*2PI, stop at 2PI, 1 rad/s, Ts 1 ms):
  dev 6284 steps to 6.2837 rad; PR still 0.0000 rad after 20000 steps (index search never ends without an index).
  Target -1.5*2PI: dev 6284 steps to -6.2837; PR -2147483.75 rad after one step.
- Bug confirmed on the target: `__builtin_signbit` gives 0 for positives and INT_MIN (arm-none-eabi) for negatives.

## 2026-12-20 21:12-21:20: #110 #68 ESC1 current sense vs AMC1301 module, static vectors (12 V, owner at the bench, go typed)
- Env `esc1_xm110` (foc-testbench 01e3367, cloud 50667024052, library f75196c), flashed with OpenOCD, motor 6427 (15 pp),
  12 V supply limited to 1 A, Vbus read 12.10 V. AMC1301 module in series in the ESC1 phases (CH1-3, x1, 0.41 V/A
  nominal); zeros 1.6440 / 1.6458 / 1.6445 V (+0 / +4 / +1 mA), sd 12-14 mA at 1 ms/div. Scope 169.254.58.172.
- `static_vector.py --port COM8` (new option, 6671676: commands on serial, dbg over SWD) `--targets 0.25 0.5 1.0 1.25
  --hold 10 --imax 1.85 --umax 0.6`, phase a then b, with `amc_scope.py --zero --log 130` in parallel. No fault, ME0 after.
  Open loop U for ia 0.26 / 0.51 / 1.01 / 1.27 A: 0.15 / 0.30 / 0.48 / 0.55 V.
- **Module channel order differs from the board**: CH3 = board A, CH2 = B, CH1 = C (same sign).
- Fit module = k x board + c over the 8 plateaus (both runs, 0.12-1.3 A):

| phase | k | offset | max residual |
|---|---|---|---|
| A (CH3) | 0.984 | +0.006 A | 16 mA |
| B (CH2) | 0.974 | -0.008 A | 11 mA |
| C (CH1) | 1.002 | -0.007 A | 26 mA |

- Against the module, the ESC1 reads ~1.5 % high (not 5 %). The same module read 1.035-1.043 x the F103 6427 board
  (17/12): ESC1 / F103 ~1.06. Module accurate -> ESC1 +1.5 %, F103 -4 %; F103 accurate -> ESC1 ~+6 % (matches R read
  5 % low, 14/12). Not settled without a reference better than 1 % (#91).
- Raw (local, data/ ignored): data/2026-12-20/amc_sv_{a,b}.csv, amc_zero_sv_{a,b}.json, static_vector_esc1_{a,b}.log.

## 2026-12-20 21:20-21:30: #110 ESC1 characteriseMotor (XM) with the fix, first try failed (12 V, owner at the bench, go typed)
- Same firmware `esc1_xm110` (cloud 50667024052), supply 12 V limited to 1 A, motor 6427 wheel free.
- Try 1, motor disabled (ME0) before `XM0.3` / `XM0.4`: `Fail. current too low` (result 3) both times: the driver is off
  while disabled, no current. R/L printed are the previous values, not a reading.
- Try 2, as on the virtual bench (`MT2 MC0 M0 ME1` then XM): MC0 refused without an aligned sensor, the firmware fell
  back to **velocity open loop**, so ME1 applied the voltage limit (0.55 V, left by static_vector) as a static vector:
  dbg showed ia -1.01, ib 1.93, ic -1.04 A before XM (more than the planned 1.5 A; supply limit 1 A at 12 V not reached).
  `XM0.3` printed `Est. R: 0.58` then `Meas L...` and **never returned** (no reply for > 50 s; loop stopped). PWM
  CCR1-3 all 1700 (zero differential voltage) when read; board reset over SWD (OpenOCD `reset run`): restarts
  disabled, enabled 0, currents ~0. XM0.4 not run.
- To find before another try: why the L step hangs on the board (not on the virtual bench), and why R 0.58 (expected
  0.27-0.34 with the dead time); start XM from a mode that applies no voltage (MLV0 or a voltage torque mode at 0 V).
- Log (local): data/2026-12-20/xm110_esc1.log.

## 2026-12-20 22:30: #110 why the ESC1 XM try failed (code reading + virtual bench, no board)
- Hang in the L step: pyOCD writes DEMCR = 0 when its session closes (pyocd 0.47 `CortexM.disconnect`, resume on
  disconnect); TRCENA off stops the DWT cycle counter; stm32duino 2.12 `delayMicroseconds()` is a CYCCNT loop
  (wiring_time.h) and never returns. The R step uses only `_delay()` (SysTick), the L step `delayMicroseconds()`:
  matches "Est. R printed, then stuck in Meas L". The virtual bench has no SWD: XM never hangs there (13 s per XM).
  XO (offset re-centre) has the same trap. Fix in bench.cpp: `dwtOn()` (TRCENA + CYCCNTENA) before every X command.
- Same sequence on the virtual ESC1 (reference motor, `MT2 MC0 M0 ME1`, then XM0.3, XM0.4): MC0 refused, open loop
  holds a 2.0 A static vector (as the board), XM0.3 R 0.344, XM0.4 0.272. Board R 0.58 at 0.3 V = ~0.52 A, i.e. ~0.22 V
  lost instead of the model's 0.16 V near the dead-time knee (model knee shape not fitted at < 1 A): XM0.3 + XM0.4
  (incremental R) will tell.
- XM now runs from ME0 only (the static vector before is gone): it switches the driver on at 0 V, measures, switches it
  off. The voltage is required (no 0.8 V default) and used as the voltage limit during XM: in open loop voltage mode
  the limit is OPENLOOP_VOLTAGE 0.3 V and characteriseMotor() silently clipped XM0.4 to 0.3 V. Virtual ESC1 from ME0:
  XM0.3 R 0.340, XM0.4 0.265, incremental 0.160 (true 0.160).


## 2026-12-20 21:37: #110 ESC1 characteriseMotor (XM) with the fix, from ME0 (12 V, owner at the bench, go typed)
- Firmware `esc1_xm110` d770d33 (cloud 50676246150: DWT counter restarted before X commands, XM only from ME0),
  12 V limited to 1 A, motor 6427 wheel free. No hang, result 0 both times, ME0 after.

| XM | R [Ohm] | Id [A] (= U/R) | Ld / Lq [mH] |
|---|---|---|---|
| 0.3 | 0.6133 | 0.489 | 0.459 / 0.483 |
| 0.4 | 0.5729 | 0.698 | 0.515 / 0.549 |

- Incremental R 0.1 / (0.698 - 0.489) = **0.48 Ohm**, not 0.16 as on the virtual bench. Same currents as the static
  vectors of the same evening (0.30 V -> 0.51 A, 0.48 V -> 1.01 A, 0.55 V -> 1.27 A): the board loses ~0.22-0.29 V at
  these currents (model: ~0.16 V), and the loss still grows with current below ~1 A (dead-time / Coss zone, not a
  constant offset), so the two-point method does not cancel it. The fix itself is not in question (factor 4/3 checked on
  the virtual bench); on this board the measurement needs a higher test current (> ~1.5 A: XM >= 0.6 V, owner to decide)
  or the dead time compensated during the measurement.
- Log (local): data/2026-12-20/xm110_esc1.log.

## 2026-12-20 21:42: #110 #99 ESC1 lost voltage vs current (dead-time shape), static vector to 3 A (12 V, owner at the bench, go typed)
- Firmware `esc1_xm110` d770d33 (cloud 50676246150), 12 V limited to 1 A, motor 6427 wheel free, AMC module in series.
- `static_vector.py --port COM8 --targets 0.25 0.5 0.75 1 1.5 2 2.5 3 --hold 3 --off 3 --imax 3.5 --umax 1.1 --owner-ok`
  (new flag: owner allowed > 0.8 V for this run). No fault, ME0 after. U steps 0.01 V.

| ia [A] | 0.247 | 0.503 | 0.759 | 1.006 | 1.542 | 2.014 | 2.553 | 3.004 |
|---|---|---|---|---|---|---|---|---|
| U [V] | 0.15 | 0.30 | 0.40 | 0.48 | 0.62 | 0.73 | 0.86 | 0.97 |
| U - 0.155 I | 0.112 | 0.222 | 0.282 | 0.324 | 0.381 | 0.418 | 0.464 | 0.504 |
| U - 0.21 I | 0.098 | 0.194 | 0.241 | 0.269 | 0.296 | 0.307 | 0.324 | 0.339 |

- Slope above 1.5 A 0.240 Ohm: the AMC module adds 2 x R100 in parallel = 0.05 Ohm in series per phase, so the circuit
  is ~0.21 Ohm (motor 0.155 + module 0.05 + MOSFET / shunt), not 0.155. With 0.21: the loss rises steeply to ~0.27 V at
  1 A, then flattens to ~0.30-0.34 V from 1.5 to 3 A (slow rise left: R a little above 0.21, or board gain).
  Also explains part of XM R being high tonight (module in series).
- Plot (local): data/2026-12-20/esc1_deadtime_shape.png; log static_vector_esc1_dt.log, amc_dt.csv.

## 2026-12-20 21:52: #110 #99 ESC1 dead-time shape again, AMC module removed (12 V, owner at the bench, go typed)
- Same firmware and command as 21:42 (to 3 A, --umax 1.1 --owner-ok), ESC1 wired to the motor directly. No fault, ME0 after.

| ia [A] | 0.238 | 0.514 | 0.751 | 1.036 | 1.533 | 2.051 | 2.507 | 3.022 |
|---|---|---|---|---|---|---|---|---|
| U [V] | 0.13 | 0.27 | 0.35 | 0.42 | 0.52 | 0.61 | 0.69 | 0.78 |
| U - 0.16 I | 0.092 | 0.188 | 0.230 | 0.254 | 0.275 | 0.282 | 0.289 | 0.296 |

- Fit above 1.5 A: slope 0.175 Ohm, intercept 0.252 V. Loss with R 0.16: steep to ~0.25 V at 1 A, then flat
  0.275-0.296 V from 1.5 to 3 A (the module run gave the same shape, +0.03 V). Plot (local): data/2026-12-20/esc1_deadtime_shape2.png.

## 2026-12-20 21:55: #110 ESC1 XM0.3 / 0.4 / 0.6 with the fix, AMC module removed (12 V, owner at the bench, go typed)
- Firmware `esc1_xm110` d770d33 (cloud 50676246150), from ME0, ME0 after each, no fault, no hang.

| XM | R [Ohm] | Id [A] (= U/R) | Ld / Lq [mH] |
|---|---|---|---|
| 0.3 | 0.5578 | 0.538 | 0.408 / 0.498 |
| 0.4 | 0.3575 | 1.119 | 0.503 / 0.665 |
| 0.6 | 0.2653 | 2.262 | 0.570 / 0.862 |

- **Incremental R 0.4 -> 0.6: 0.2 / (2.262 - 1.119) = 0.175 Ohm**, same as the static vector slope above 1.5 A (0.175):
  above the dead-time knee the two-point method works. Expected 0.16 (motor 0.155 + MOSFET / shunt): +9 %, partly the
  ESC1 gain (1.5-6 % high). Without the fix (x 4/3) it would be 0.233. 0.3 -> 0.4: 0.17 (crosses the knee, not usable).
- L grows with the test voltage (Lq 0.50 -> 0.86 mH; LCR meter 0.370 mH): the L step is also disturbed on the board
  (dead time during the voltage steps); not a check of the L fix.

## 2026-12-20 22:10: #110 #99 tanh model of the ESC1 dead-time loss, offline (no board)
- Fit of the 21:52 static vector sweep (no module): loss(I) = P tanh(I / Ic). R fixed 0.16: P 0.287 V, Ic 0.691 A, rms 5.3 mV
  (max 9.2); R free: P 0.262 V, Ic 0.618 A, R 0.171, rms 3.0 mV (max 6.7). The shape fits well.
- XM 0.3 / 0.4 / 0.6 R corrected with it, (U - loss(U/R)) / (U/R): 0.210 / 0.120 / 0.139 (R fixed), 0.217 / 0.136 / 0.150
  (R free): not consistent. The curve is for a vector on phase A (currents I, -I/2, -I/2: composite of 3 phase losses);
  XM applies its vector at the current electrical angle, other phase currents, other loss. A per-phase model
  (sign(i) g(|i|) on each leg) is needed to correct XM; L cannot be corrected offline (no time data).
- Plot (local): data/2026-12-20/esc1_deadtime_tanh.png.

## 2026-12-20 22:15: #110 #99 ESC1 XM with per-phase tanh dead-time compensation (12 V, owner at the bench, go typed)
- Firmware `esc1_xm110` foc-testbench ee16a10 (cloud 50680481243, XQ: per-phase comp sign(i) P tanh(|i|/Ic) during XM
  only), XQ P 0.218 V, Ic 0.493 A, R 0.16 (fit of the 21:52 sweep). No AMC module. From ME0, ME0 after each, no fault.

| run | R [Ohm] | Ld / Lq [mH] |
|---|---|---|
| XM0.3, tanh | 0.1594 | 0.293 / 0.384 |
| XM0.4, tanh | 0.1633 | 0.333 / 0.440 |
| XM0.6, tanh | 0.1639 | 0.377 / 0.509 |
| XQ0, XM0.4 (no comp) | 0.4488 | 0.476 / 0.556 |

- **R 0.159-0.164 at 0.3-0.6 V** (motor 0.155 + MOSFET / shunt ~0.16; virtual bench 0.162): the fix + the tanh
  compensation give the right R in one point. Without compensation 0.449. L closer (LCR 0.370 mH; Ld 0.29-0.38,
  Lq 0.38-0.51), still grows with the voltage: the L step is not fully corrected.

## 2026-12-20 22:45: #110 per-phase tanh dead-time compensation during XM, virtual ESC1 (no board)
Bench firmware: `XQ<P>,<Ic>[,<R>]` sets a per-phase compensation used by XM only (wrapper driver: each phase voltage
gets sign(i_k)·P·tanh(|i_k|/Ic), i_k = (u_k − mean)/R from the commanded voltages; loopFOC does not run during XM).
`XQ0` off. Env esc1_xm110 defaults P 0.218, Ic 0.493, R 0.16 (board fit of 22:10). Library f75196c (fix), drivers 624b912.
Virtual ESC1 (reference motor R .155 + rds 5 mΩ → .160, Ld .358, Lq .430 mH; sim per-phase loss: P = 3/4 × 0.158
plateau = 0.1185 V), XM from ME0:

| XQ (P, Ic, R) | XM0.2 R / Ld / Lq | XM0.3 | XM0.4 |
|---|---|---|---|
| off | .581 / .602 / .845 | .339 / .562 / .756 | .268 / .577 / .617 |
| .1185, .05, .16 | .162 / .320 / .401 | .162 / .362 / .395 | .163 / .382 / .392 |
| .1185, .10, .16 | .162 / .322 / .406 | .162 / .355 / .409 | .163 / .376 / .397 |
| .095 (−20 %) | .191 / .368 / .441 | | .177 / .383 / .430 |
| .142 (+20 %) | .140 / .294 / .362 | | .151 / .386 / .362 |
| .1185, .05, R .2 | .162 / .324 / .379 | | .163 / .391 / .395 |

R within 1.5 % of the model at every voltage (fix without dead time: .1612); L −10..+3 % (no-dead-time floor .378/.440).
P error ±20 % → R ∓12..18 % at 0.2 V, ∓6..9 % at 0.4 V; R estimate error barely matters. Board next (Vaio).

## 2026-12-20 23:30: #110 #7 dead-time compensation ramp vs physical shape, ESC1 model fitted to the board (no board)
- Model dead time refitted on the 21:52 board loss curve (static vector, no module): tsw -8e-8, coss 1.5e-8 (ESC1
  profile was -4.3e-7 / 2e-9, plateau 0.16 V): loss vs current rms 3.2 mV from the board. XM without compensation on
  it: 0.3 / 0.4 / 0.6 V → R 0.550 / 0.452 / 0.314 (board 0.558 / 0.449 / 0.265).
- Per-phase fits of the model loss (composite, vector on A): tanh P .221 Ic .483 (rms 7.6 mV), physical knee
  (patch dt-physical-shape, D .240 i0 .280, rms 6.0 mV), linear ramp D .215 th .558 (rms 11.6 mV).
- XM with XQ (new 4th argument: 0 tanh, 1 ramp; Commander line max 19 characters), 0.2..0.8 V: tanh R .162-.165,
  ramp .154-.167 (true .160); Ld .21-.38, Lq .26-.36 for both (true .358/.430; L still off at low V).
- Running, simulated board = ESC1 values + 6427 motor + halls (simfw sim-hall on bench/deadtime-compensation-dev +
  dt-physical-shape patch), velocity PI 0.2/0.3, scripts /mnt/project-files/issue-110/run_*.py:
  - foc_current 300 Hz, 0 load (iq 0.4 A): none, ramp and physical identical (iq 6th harmonic <= 1.5 mA, noise same).
    0.3 Nm (iq 1 A), 6th harmonic 2 / 5 rad/s: none 6.8 / 10.4, ramp 1.0 / 1.7, physical 1.7 / 0.9 mA.
  - foc_current 100 Hz, 0.3 Nm: none 16 / 26, ramp 1.3 / 4.7, physical 2.8 / 3.0 mA. estimated_current: none 5.8 / 8.6,
    ramp 1.2 / 0.7, physical 1.5 / 0.9 mA. Speed sd and measured-current noise: no difference ramp vs physical.
  - Current step at standstill 0 → 0.15 → -0.15 A (300 Hz): time to 90 % none 8.9 / 7.2, ramp 2.6 / 4.4, physical
    1.2 / 2.6 ms (nominal 1.2 ms). 100 Hz: 22.7 / 20.2, 16.3 / 11.3, 16.1 / 9.1. estimated_current: 9.8 / 8.2,
    9.2 / 5.5, 2.6 / 4.5. Velocity steps 1 → 3 → 1 rad/s: no difference.
  - Voltage mode: both compensations worsen the ripple at 0 load (6th harmonic 2 → 30-40 mA): the library takes
    Uq / R as the current, which includes the back-EMF (saturated, hard sign): a library issue of #7, not of the shape.
- Conclusion: the shape only matters while the current stays inside the knee (< ~0.5 A) and the PI must react
  (current steps through zero at standstill: physical gives the nominal PI response, ramp 2x slower). Running ripple
  and noise: ramp ≈ physical. Graph /mnt/project-files/issue-110/ramp_vs_physical_esc1.png.

## 2026-12-20 23:50: #110 #7 regulation at 0 A while turning, ramp vs physical shape (ESC1 model fitted to the board, no board)
- Same model as 23:30. Velocity mode to w, then torque mode foc_current target 0. Driven wheel: `set J=1000` (speed held);
  free wheel: normal J, coast. Compensation sign from the setpoints (default) and from the measured currents (DM1).
  Scripts /mnt/project-files/issue-110/run_zero*.py.
- Driven, 1-12 rad/s (12 V tops out near 12 rad/s), current loop 300 and 100 Hz: none, ramp, physical, ramp DM1,
  physical DM1 all the same: mean true iq -0.6..-2.2 mA, id <= 0.4 mA (drag <= 1 mNm), true iq sd 7-26 mA (grows with
  speed, same without compensation), measured iq sd 15 mA (300 Hz) / 10 mA (100 Hz).
- Free wheel 2 / 5 / 10 rad/s: time to half speed 34 / 81 / 153 ms in all compensated cases (35 / 82 / 155 none),
  driver off 30 / 74 / 141 ms (dry friction dominates).
- Why: at 0 A the dead-time loss itself is ~0 (inside the knee, loss ∝ current), and with setpoint sign the library
  compensation is 0 too. Nothing to compensate; shape irrelevant.

## 2026-12-21 00:10: #110 #7 MXLEMMING observer at low speed, ramp vs physical shape (ESC1 model fitted to the board, no board)
- Same model as 23:30 (ESC1 12 V 25 kHz, 6427, dead time fitted to the board), observer R 0.16 (MR0.16), KV = model.
  Compensation: none / ramp D0.215 DT0.558 / physical D0.240 DT-0.280 (library bench/deadtime-shape a37687b =
  f75196c + dt-physical-shape patch). Scripts /mnt/project-files/issue-110/obs_pass.py, obs_act.py.
- Passive (halls drive, obs_floor.py), p95 |angle error| [deg el.] at 0.5 / 1 / 2 / 5 rad/s, no load: none 64 / 31 /
  19 / 9 (floor 2 rad/s), ramp 22 / 7 / 4 / 2, physical 15 / 5 / 3 / 1 (floor 0.5 for both; DM1 sign same values).
  0.3 Nm: hall drive stalls below 2 rad/s (not an observer result); from 2 rad/s ramp 1 / physical 2 deg, none 24.
- Sensorless (observer drives the FOC, sim-sensorless build), start at 5 rad/s then steps down, speed held 4 s:
  floor none 1.5 rad/s (p95 30 deg; fails at 1), ramp 0.3 (0.2 with 0.15 Nm load), physical 0.3 (both loads).
  p95 error 0.5 rad/s: ramp 13 / physical 9 deg (no load), ramp 4 / physical 7 deg (0.15 Nm).
- Conclusion: the compensation itself lowers the sensorless floor 1.5 → 0.3 rad/s; ramp and physical shape are equivalent.
- Board test prepared: env esc1_sensorless (OBSERVER_LINKED on the ESC1, library a37687b). Not run.

## 2026-12-20 22:53-22:58: #110 #7 sensorless floor on the ESC1, no comp vs ramp vs physical shape (12 V, owner at the bench, go typed)
- Env `esc1_sensorless` (foc-testbench 7f1cf50, cloud 50684279038, library a37687b, drivers 624b912), MXLEMMING observer
  drives the FOC, motor 6427 free wheel, Vbus 12.10 V, flashed with OpenOCD (probe 0669FF485671664867233960), magic ok.
- `tools/sensorless_steps.py` (new: setup, XT60 for the run then XT30, M5 ME1, 10 s start, 5 s steps 3 / 2 / 1.5 / 1 /
  0.7 / 0.5 / 0.3 / 0.2 rad/s spoken by the PC, dbg logged over SWD at ~20 Hz, ME0). Setup ME0 MR0.16 MT2 MC1 MVP0.2 MVI0.3.
- Observer velocity, mean / sd of the last 3 s of each step (iq ~0.41-0.45 A while turning):

| step [rad/s] | none (D0) | ramp (D0.215 DT0.558) | physical (D0.240 DT-0.280) |
|---|---|---|---|
| 3 | 2.99 / 0.31 | 3.01 / 0.06 | 3.00 / 0.06 |
| 1.5 | 1.49 / 0.32 | 1.50 / 0.07 | 1.51 / 0.07 |
| 1 | lost (±100 rad/s, iq 0) | 0.98 / 0.08 | 1.02 / 0.09 |
| 0.7 | lost | 0.69 / 0.11 | 0.68 / 0.10 |
| 0.5 | lost | 0.52 / 0.13 | 0.52 / 0.14 |
| 0.3 | 0.27 (iq 0.05, not turning) | 0.35 / 0.21 | 0.02, iq 0.60 (stalled) |
| 0.2 | 0.19 (iq 0.08) | -0.06, iq 0.59 (stalled) | spikes to 2.7, iq 0.84 |

- Owner's eyes: none stops at 1 rad/s; ramp jerks a little at 0.7, still turns, stops at 0.2; physical stops at 0.3.
- Floor on the board: none 1.5, ramp 0.3, physical 0.5 rad/s (simulation: 1.5 / 0.3 / 0.3). The compensation gain is
  confirmed (1.5 → 0.3-0.5); the ramp held one step lower than the physical shape here (one run each, not repeated).
  Compensation also cuts the speed noise at 3 rad/s 5x (sd 0.31 → 0.06). CSVs: .pio/runs110 on the Vaio (not in git).

## 2026-12-21 00:40: #110 3-point R measurement on the ramp (Candas' algorithm), virtual ESC1 fitted to the board (no board)
- Library bench/characterise-3pt c43421b (f75196c + algorithm): ramp 100 steps (each step read, 4 samples), stops at
  motor.current_limit; upper half of the part reached cut in 3 segments, mean (V, I) each; slopes 1-2 / 2-3 agree within
  characterise_slope_tolerance (0.05) × slope 1-3 → R = slope 1-3 (high confidence), intercept printed (dead-time drop,
  not stored); else warning + V / I at the end. Bench `XW<V>[,<tol>]` (env esc1_r3, BENCH_CHARAC_3PT): R only.
- Model: board-fitted ESC1 dead time (tsw -8e-8, coss 1.5e-8), noise 0 / 0.04 / 0.1 A, motors 6427 (circuit 0.160),
  gimbal (5.005), drone (0.065). Errors vs circuit R. Scripts and data /mnt/project-files/issue-110/r3*.py, r3sweep2.json.
- 6427, current limit 2 A: never high confidence from 0.3 V (slope 1-3 over ~1-2 A still +29..+35 %: the knee is not
  finished at 2 A); fallback V/I +88..+96 % from 0.7 V (ramp cut at 2 A), worse than the fix alone (+28..+76 %, no cut).
  False high confidence at 0.2 V, no noise (+269 %): at 0.3 A the curve is straight inside the knee.
- 6427, current limit 4 A: high confidence from 1.0 V, R +4.9..+5.9 %, drop 280-291 mV (board static vector: 0.29 V);
  with noise 0.1 A two cases fall to low (gap 6.0 %).
- Gimbal (2 A): high from 2 V without noise (R +2..+9 %), from 4 V with 0.04 A noise; with 0.1 A noise the gap stays
  6.6-12 % (low, but V/I is then +2..+10 %).
- Drone: never on the plateau even at 4 A (slope +27 %), always low confidence (correct).
- Gap (|s12 - s23| / s13): plateau cases 0-6 %, knee cases >= 7.9 % (6427): a 7 % threshold would separate them here.

## 2026-12-20 23:41: #110 3-point R measurement on the ESC1, current limit 2 A (12 V, owner at the bench, go)
- Env esc1_r3 (foc-testbench 5938048, cloud 50689240904, library bench/characterise-3pt c43421b), flashed with OpenOCD
  (probe 0669FF485671664867233960), magic ok, Vbus 12.12 V, motor 6427, free wheel, AMC module removed.
  `tools/r3_steps.py --port COM8` (ME0, XW<V>, ME0 per step, spoken), tolerance 0.05, current limit 2 A. No fault.
- Points = mean (V mV, I A) of the 3 segments; gap = |s12 - s23| / s13; sim = simulator prediction (R / Imax).

| XW [V] | P1 | P2 | P3 | s12 / s23 / s13 [mΩ] | gap | verdict | R [Ω] | intercept [mV] | Imax [A] | sim |
|---|---|---|---|---|---|---|---|---|---|---|
| 0.2 | 116 / 0.230 | 150 / 0.281 | 184 / 0.334 | 663 / 643 / 653 | 3.0 % | high | 0.653 | -34 | 0.38 | 0.66 / 0.34 |
| 0.3 | 174 / 0.289 | 225 / 0.392 | 276 / 0.499 | 495 / 477 / 486 | 3.7 % | high | 0.486 | 34 | 0.57 | 0.56 / 0.55 (low) |
| 0.4 | 232 / 0.401 | 300 / 0.571 | 368 / 0.780 | 399 / 327 / 359 | 20 % | low | 0.448 | 88 | 0.92 | 0.45 / 0.88 |
| 0.5 | 290 / 0.537 | 375 / 0.797 | 460 / 1.153 | 327 / 239 / 276 | 32 % | low | 0.355 | 142 | 1.36 | 0.37 / 1.3 |
| 0.6 | 348 / 0.700 | 450 / 1.105 | 552 / 1.636 | 252 / 192 / 218 | 27 % | low | 0.313 | 196 | 1.92 | 0.31 / 1.9 |
| 0.7 | 350 / 0.742 | 455 / 1.163 | 560 / 1.710 | 249 / 192 / 217 | 26 % | low | 0.304 | 189 | 2.00 (step 87) | 0.31 / 2 |
| 0.8 | 356 / 0.772 | 464 / 1.216 | 568 / 1.744 | 243 / 197 / 218 | 21 % | low | 0.305 | 188 | 2.02 (77) | 0.31 / 2 |
| 1.0 | 360 / 0.752 | 470 / 1.221 | 575 / 1.765 | 234 / 193 / 212 | 19 % | low | 0.309 | 200 | 2.01 (62) | 0.31 / 2 |
| 1.2 | 360 / 0.775 | 468 / 1.220 | 576 / 1.771 | 243 / 196 / 217 | 22 % | low | 0.302 | 192 | 2.07 (52) | 0.31 / 2 |
| 1.5 | 368 / 0.768 | 480 / 1.250 | 585 / 1.799 | 233 / 191 / 211 | 20 % | low | 0.308 | 206 | 2.05 (42) | 0.31 / 2 |

- From 0.4 V the board follows the simulator within 2-5 % (R and Imax); from 0.7 V the ramp is cut at 2 A, the three
  points stay at ~0.36-0.58 V / 0.75-1.8 A whatever the voltage, R (V/I) 0.30-0.31.
- Difference: false high confidence at 0.3 V too (gap 3.7 %), the simulator gave low there (only 0.2 V was false high).
  A 7 % threshold would not reject it: at 0.3-0.5 A the curve is straight inside the knee. A minimum current (or a
  minimum share of the ramp above the knee) is needed, not only the slope agreement.
- Slope 2-3 at 1.2-1.8 A: 0.19-0.20 Ω (plateau slope from the static vector 0.175): still in the knee at 2 A.

## 2026-12-20 23:44: #110 3-point R measurement on the ESC1, current limit 4 A (12 V, owner at the bench, go for 4 A)
- Same setup as 23:41; `MLC4`, `tools/r3_steps.py` XW0.8 / 1.0 / 1.2 / 1.5, then `MLC2` (limit back to 2 A). No fault.

| XW [V] | P1 | P2 | P3 | s12 / s23 / s13 [mΩ] | gap | verdict | R [Ω] | intercept [mV] | Imax [A] | sim |
|---|---|---|---|---|---|---|---|---|---|---|
| 0.8 | 464 / 1.211 | 600 / 1.932 | 736 / 2.709 | 189 / 175 / 182 | 7.4 % | low | 0.256 | 244 | 3.07 | 0.26 / 3.0, low |
| 1.0 | 560 / 1.707 | 725 / 2.629 | 885 / 3.559 | 179 / 172 / 176 | 3.8 % | high | 0.1755 | 260 | 4.00 (step 96) | 0.169 high, 0.28 V |
| 1.2 | 558 / 1.672 | 726 / 2.633 | 894 / 3.614 | 175 / 171 / 173 | 2.0 % | high | 0.1730 | 269 | 4.07 (81) | 0.168 |
| 1.5 | 563 / 1.713 | 735 / 2.689 | 900 / 3.646 | 177 / 172 / 175 | 2.6 % | high | 0.1746 | 264 | 4.10 (65) | 0.168 or low |

- High confidence from 1.0 V as predicted; R 0.173-0.176 (sim 0.168-0.169, i.e. +3-4 %), the same as the static
  vector plateau slope without the module (0.175, test-log ed15c56); the known ESC1 gain error is not removed here.
  Dead-time drop 0.26-0.27 V (sim 0.28-0.29, static vector 0.275-0.296). Spread of R over 3 runs: 1.5 %.
- 0.8 V: gap 7.4 %, low (V/I 0.256 as predicted): just above a 7 % threshold too.
- Ramp end overshoots the 4 A limit by up to 0.1 A (one ramp step at 1.5 V = 15 mV ≈ 0.09 A).

## 2026-12-21 01:10: #110 3-point R verdict: criterion on the intercept (sim + the 23:41 / 23:44 board points, offline)
- Added sim cases without dead time (tsw -0.8e-6, coss ~0): 6427, gimbal, drone, noise 0 / 0.04 / 0.1 A, 2 A limit
  (data /mnt/project-files/issue-110/r3nodt.json). rel = intercept / V of point 1 = 1 - s13 / (V1 / I1): how much
  steeper the bottom of the ramp is than its upper part.
- Slope agreement alone (5 % or 7 %): 4 false high (sim 0.2 V +269 % ×2, board 0.2 V +273 %, board 0.3 V +178 %).
  + rel >= 0.3 (or 0.2..0.4, same result): 0 false high; all board and sim plateau cases keep high (rel 46-53 %).
  rel of the false cases: sim 15.5 %, board -29 % and +19.5 % (0.2 would be too close to the board 0.3 V case).
- Without dead time rel stays within -9..+18 % → low, but then V / I is right (-2.8..+3.9 %), as slope ≈ V / I.
  Gimbal with dead time: rel 1-5 % → low, V / I +1..+13 %.
- Limit: a ramp entirely inside the knee (board 0.2-0.3 V, ~0.3-0.5 A) and a board without dead time both give a
  straight line through 0: no ramp criterion can tell them apart; the new criterion only makes the verdict honest
  (low), V / I stays wrong in the knee case. Graph /mnt/project-files/issue-110/r3_criterion.png, script crit.py.

## 2026-12-21 01:40: #110 3-point R with the ramp starting at the programmed dead-time drop V_dt (sim + board curve replay)
- Library bench/characterise-3pt + characterise_ramp_start / characterise_min_intercept_ratio (XW<V>,<tol>,<start>,<rel>,
  sim only, not pushed yet). V_dt = 0.02 × 12 V = 0.24 V. Verdict: slopes within 7 % and intercept / V1 >= 30 %.
  Sim ESC1 boards: fitted to the board, "little" dead time (tsw -0.7e-6, coss 2e-9), none; 6427, gimbal, drone; noise
  0.04 A; V 0.3-1.44 (gimbal 2-8); limits 2 / 4 A. Data rs3.json, graph r3_vdt_start.png (project files issue-110).
- 6427, board-fitted: from V_dt, **false high at 0.48 V (+42 %)** with 2 and 4 A; from 0 V low there. 4 A: from V_dt
  high from 0.72 V (+11 %), from 0 V from 0.96 V (+6 %); both +3..+5 % at 0.96-1.44 V. 2 A: both low, V/I +89..+90 %.
- Drone, board-fitted: from V_dt false high at 1.44 V / 2 A (+43 %), high at 0.72 V / 4 A (+11 %); from 0 V never high.
- Little / no dead time: never high (rel < 30 %); V/I within +15 % (little) / ±4 % (none). Gimbal: always low, V/I ±5 %.
- Start step: on the board without dead time the drone gets 3.7 A at the first step with a 2 A limit (the ramp can only
  stop after it): starting at V_dt is a current step on good boards and low-R motors.
- Board replay (no new board run): 3-point algorithm run offline on the board loss curve (tanh fit of the 21:52 static
  vector, vector on phase A): from V_dt at 0.3 V gap 3.3 %, rel 28.3 % (just under 30: marginal), from 0 V gap 14 %.
  4 A: from V_dt +1 % at 0.96-1.44 V and +8 % high at 0.72 V; from 0 V +4 % from 0.96 V.
- Conclusion: starting at V_dt does not remove the false highs (it adds some), gains ~0.25 V of test voltage at 4 A.

## 2026-12-21 02:10: #110 3-point R, ramp from 0 V but points only above V_dt (sim + board curve replay)
- Candas' idea, corrected: the ramp still starts at 0 V; only the measuring window changes: steps whose voltage is
  >= V_dt (0.24 V) up to the ramp end (test voltage or current-limit cut) are split in 3, instead of the upper half.
  Library bench/characterise-3pt 3e229d6 (characterise_measure_from), XW<V>,<tol>,<from>,<rel> (3rd arg = measure from,
  0 = upper half), env esc1_r3 pinned on it. Same sim grid as 01:40 (data rs3.json; the jump version kept as
  rs3_jump.json), graph /mnt/project-files/issue-110/r3_window_vdt.png.
- Sim false high (verdict high, error > 10 %): upper half 0; window from V_dt **1: drone, board-fitted, 0.3 V,
  +232 %** (2 and 4 A: window 0.24-0.3 V is entirely in the knee, straight, rel 49 %).
- True high lost: 6427 board-fitted 4 A at 0.96 / 1.44 V (upper half +6 / +4 %): from V_dt the window starts at ~0.2 A,
  inside the knee, slopes disagree (gap > 7 %) → low, V/I +48 / +47 %. Drone little dead time 1.44 V / 2 A (upper
  half +3 % high) → low. From V_dt never gives a correct high anywhere.
- 6427 0.48 V board-fitted (false high +42 % with the jump version): low now (rel 47 %, gap > 7 %).
- Little / no dead time, gimbal: low with both windows, V/I unchanged (same ramp).
- Board replay (offline, board loss tanh fit and raw 21:52 static curve, 0.2-1.5 V, 2 / 4 A): from V_dt never high
  (0 false, but 4 A 0.96-1.5 V low with V/I +33..+35 % vs .175); upper half 0 false high, high from 0.8-0.96 V at 4 A,
  R .166 (fit) / .174 (raw, extrapolated above 0.78 V with slope 0.17). Script board_replay2.py.
- Conclusion: measuring from V_dt puts the knee inside the window (the knee lies above V_dt, not below), so it loses
  the good highs and adds a false one at low voltage. Upper half + intercept criterion stays the best of the three.

## 2026-12-21 02:40: #110 3-point R, ramp from 0 up to k × V_dt or the current limit (sim + board replay)
- Candas' variant (voice call): no fixed test voltage; ramp from 0 until k × V_dt (V_dt = 0.24 V on the ESC1) or
  current_limit; verdict on the upper half of the reached ramp (slopes within 7 %, intercept >= 30 % of V1); proposed
  rule: cut by the current limit before k × V_dt, or verdict low → "low confidence: raise current_limit". Simulated
  with the existing XW (100-step ramp to k × 0.24 V = same ramp): k 3 / 4 / 5, limits 1-4 A, 6427 / drone / gimbal,
  boards ESC1-fitted / little / no dead time, noise 0.04 A (rk.json, 108 runs), + offline replay on the 21:52 board
  curve (rk_board.json). Graph /mnt/project-files/issue-110/r3_ramp_kvdt.png.
- **0 false high** anywhere.
- Correct highs only for the 6427 on the ESC1 at 4 A, k 4 and 5 (sim +6 / +4 %, board replay -1 %), and drone little
  dead time k5 / 2 A (+7 %). All of them are cut by the current limit (step 99, 80, 15): the "cut → low" rule would
  reject every correct high. Tonight's board XW agrees: 4 A at 1.0 V (cut step 96) and 1.2 V (cut 81) high, R .1755 /
  .1730; every 2 A run and 0.8 V / 4 A low.
- k matters little; the current does: 6427 on ESC1 needs >= 4 A (3 A: gap 8-14 %, V/I +47..+62 %). Drone on ESC1
  never high up to 4 A (V/I +114 %).
- No dead time: always low (intercept < 30 %) but V/I within ±5 %: the "raise current_limit" message is wrong advice
  there. Little dead time: low, V/I +5..+47 %.
- Gimbal 5 Ω: k 3 (and k 4 on the ESC1 model) end in the library error "current too low" (< 0.25 A); k 5 low with
  V/I -3..+5 %.

## 2026-12-21 03:20: #110 MESC-style inductance vs characteriseMotor (sim only)
- New virtual-bench command `XY<Vsq>[,<Ibias>[,<periods>]]` (BENCH_SIMULATOR only): d voltage raised until id >= Ibias
  (1.5 A, above the dead-time knee), then +-Vsq square on top, <periods> PWM periods per half, on d (Ld) then q (Lq),
  400 cycles; L = 2 Vsq t_half / (mean rise - mean fall) (R, back-EMF and dead-time drop cancel). Reads are taken one
  PWM period after each switch (the new duty applies from the next period: without that, L x n/(n-2)).
  Compared with XM (characteriseMotor) on lib dev 5cfdabf and with the fix (bench/characterise-3pt 3e229d6), 6427
  model, ESC1 fitted / little / no dead time, noise 0.04 A, V 0.1-1.0. Data lysweep.json, graph
  /mnt/project-files/issue-110/l_mesc_vs_characterise.png. Model truth Ld 0.358, Lq 0.430 mH.
- MESC-style, 3 periods per half (120 us): Ld 0.341-0.359, Lq 0.399-0.471 on all three boards; from 0.2 V within
  -1..+4 % (Ld) and -5..+4 % (Lq), flat with the voltage. Bias 0.3-2 A at 0.5 V: Ld .352-.366, Lq .412-.440.
- MESC-style, 1 period per half (40 us, as MESC): same without noise (±7 %), with 0.04 A noise scatter up to -28 %
  (Ld 0.1 V, no dead time) / +21 % (Lq 0.1 V): the current swing (~0.05 A at 0.5 V) is close to the noise.
- characteriseMotor with the fix: board-fitted Ld .41-.51 / Lq .49-.62 (+15..+44 %), rises then falls with V (as the
  board 20/12: Ld .29-.38, Lq .38-.51, rising with V); little dead time +7..+16 %; no dead time ±5 %.
- characteriseMotor dev: -20..-30 % without dead time (the /1.5); on the fitted board the dead time cancels it by
  chance (Ld .36-.40, Lq .37-.50, 0.1 V .56 / .95).
- Caveat: in the sim the delays are exact multiples of the PWM period; on an MCU the square and the reads must be
  synchronised with the PWM (MESC does it in the ADC interrupt), which characteriseMotor cannot do with delays.

## 2026-12-21 04:00: #110 zigzag inductance with plain delays (no PWM sync), sim only
- Virtual-bench command `XU<Ub or -Ibias>,<dV>,<half us>` (dV < 0: fraction of the plateau voltage): d voltage plateau
  (open loop voltage, as characteriseMotor), then +-dV square on d (Ld) then q (Lq) with delayMicroseconds only; the
  current is read every 10 us from 80 us after each switch to the end of the half, slope by least squares against
  micros(); L = 2 dV / (slope up - slope down); ~0.4 s per axis. ESC1 model fitted to the board, noise 0.04 A,
  current limit 2 A, dV = 25 % of the plateau, halves 110 / 250 / 530 / 1030 us (PWM 40 us, not multiples).
  Plateaus: half the current limit (1 A), 4 x V_dt (0.96 V), where the R ramp stopped (k 4: 2 A for 6427 and drone,
  0.96 V for the gimbal). Data lusweep.json, graph /mnt/project-files/issue-110/l_zigzag_plain_delays.png.
- 6427 (tau ~2.5 ms): Ld / Lq within -5..+5 % for every plateau and every half (1030 us: +2..+4 %).
- Drone (15 uH, tau ~0.25 ms): only 110 us is right (-4..-9 %); 250 us +12..+130 %, longer >> (the current settles
  within the half, the slope flattens). 4 x V_dt = 9.8 A on this motor.
- Gimbal (2 mH, tau ~0.4 ms): 110-250 us within -2..+7 % (except Ld -23 % at 110 us on the 0.18 A plateau, inside the
  knee); 530 us +18..+29 %, 1030 us +75..+82 %. Half the limit is not reachable (3 V cap: 0.55 A).
- Plateau choice matters little once above ~0.5 A; the half length must stay below ~tau / 2: tau = L / R is unknown
  before the measurement -> start short (~100 us) and lengthen while L / R allows, or fit the exponential.
- Plain delays are enough in the sim: the PWM update lag and the sample age only shift the reads in time (skipped
  80 us), they do not bias a slope. Real MCU: each read costs time (fewer points), not simulated.

## 2026-12-21 04:30: #110 zigzag inductance ready for the ESC1 (env esc1_zigzag, tools/xu_steps.py), virtual ESC1 check
- XU now also on the board (`BENCH_ZIGZAG_L`, env esc1_zigzag = esc1_r3 + flag, same library 3e229d6):
  `XU<Ub|-Ibias|0>,<dV>,<half us>`, Ub = 0: plateau at the R ramp stop point (id >= current_limit); plateau voltage
  capped at 4 x V_dt (0.96 V); XU switches the driver off itself if |id| or |iq| > 1.3 x current_limit (blocking
  command: the bench overcurrent cut does not run). Prints plateau V / I, dV, reads per half, id min/max, Ld, Lq.
- Virtual ESC1 (board-fitted, 6427, noise 0.04 A, limit 2 A): XU0,-.25,110: plateau 0.618 V / 2.01 A, Ld .364 Lq .416;
  XU-1,-.25,110: 0.434 V / 1.04 A, .351 / .416; XU0,-.25,250: .360 / .424 (17 reads per half); limit 4 A:
  0.950 V / 3.98 A, .346 / .414; XU0.9 with 2 A limit: stopped at the trip (3.5 A) as intended.
- tools/xu_steps.py: steps `S:<frac>:<half>` (stop point), `I<A>:<frac>:<half>`, `V<V>:<frac>:<half>`, spoken.

## 2026-12-21 01:17: #110 ESC1 zigzag inductance XU, 7 steps (12 V, owner at the bench, wheel free)
- ESC1, env esc1_zigzag (foc-testbench 4b9c914, lib 3e229d6, cloud 50699306842), OpenOCD flash, magic ok; 6427
  motor, 12 V, AMC1301 module removed from the phases (owner), current limit 2 A, `tools/xu_steps.py` (dV 25 % of the plateau), ME0 after each step and at the end.
  Raw replies on the Vaio (C:/Dev/notes/issue-110/xu_esc1_2026-12-21.txt). LCR (DE-5000): Ld 0.358, Lq 0.430 mH.

| step | plateau | half us | reads/half | Ld mH (vs LCR) | Lq mH (vs LCR) | sim Ld / Lq |
|---|---|---|---|---|---|---|
| 1 | 0.42 V / 0.99 A | 110 | 3 | 0.302 (-16 %) | 0.329 (-24 %) | .351 / .416 |
| 2 | 0.42 V / 1.01 A | 250 | 9 | 0.328 (-8 %) | 0.417 (-3 %) | .365 / .419 |
| 3 | 0.42 V / 0.98 A | 530 | 23 | 0.356 (-1 %) | 0.437 (+2 %) | .363 / .434 |
| 4 | 0.61 V / 2.03 A | 110 | 3 | 0.316 (-12 %) | 0.337 (-22 %) | .364 / .416 |
| 5 | 0.61 V / 2.03 A | 250 | 9 | 0.317 (-11 %) | 0.398 (-7 %) | .360 / .424 |
| 6 | 0.61 V / 2.04 A | 530 | 23 | 0.351 (-2 %) | 0.436 (+1 %) | .364 / .433 |
| 7 | 0.42 V / 0.99 A | 1030 | 48 | 0.395 (+10 %) | 0.459 (+7 %) | .375 / .448 |

- 530 us is right on both plateaus (within 2 % of the LCR, matches the sim). 110 us reads low (-12..-24 %): only
  3 reads per half on the board (~25 us per read; the sim assumed 10 us), the slope fit has too few points. 250 us
  still low on Ld (-8..-11 %). 1030 us high (+7..+10 %, sim +4..+5 %): the current starts to settle (tau ~2.5 ms).
- Plateau 1 A vs 2 A: same result at 530 us, so the plateau choice matters little here, as in the sim. No trip.

## 2026-12-21 21:00-21:35: #124 Phoque2 first power-up (12 V, no motor command)
- Flash: USB DFU (dfu-util, WinUSB via Zadig) needs the 12 V (BOOT button). Old shipped firmware not kept.
- env phoque2 (step-1 fw): SC60228 0 errors, zero read noise at rest; 2 hand turns each way = 2.07 encoder turns, back
  to 0.07 turn. Vbus read 11.45 V vs multimeter 12.05 V on the board (H2-H1) → VBUS_GAIN 23 → 24.2 (680abca).
- env phoque2_enc (b6038d9 parent): froze at start-up. Cause: generic G4 low-side current sense needs all pins on one
  ADC; U PA2 is on ADC1, V PA7 / W PC4 on ADC2 (the ESC1 has its own 2-ADC b_g431 code). Fix (owner's choice): 2 shunts
  V, W (CS_PINS _NC, PA7, PC4), bench refuses the loop / motor commands if currentSense.init() fails (b6038d9).
- env phoque2_enc, build 50891283935 (e14e3e6): Vbus 12.15 V (meter 12.05, +0.8 %), DRV8323 no fault (gain 40 V/V),
  current sense init OK, FOC init "Ready", E: encoder 0 errors. EB (jump to the system DFU bootloader) works: DFU
  device in ~1 s, reflashed without buttons, back on COM7 (dfu-util exit code 74 on :leave, write OK). Script on the
  Vaio C:\Dev\notes\phoque2-fw\dfu_cycle.py. Not done: phase currents at rest, current gain / sign, temperature
  (old fw showed ~100 °C on a cold board).
## 2026-12-21 05:00: #110 zigzag XU, board vs sim graph; read spacing in the sim
- XU 4th argument (optional): delay between reads [us] (default 10), to replay the board's read spacing in the sim.
  Sim (ESC1 fitted, 6427, noise 0.04 A, limit 2 A), reads 25 us apart (board: 3 / 9 / 23 / 48 reads per half):
  1 A plateau Ld .335 / .339 / .361 / .372, Lq .379 / .424 / .434 / .445 at 110 / 250 / 530 / 1030 us (10 us apart:
  .351 / .365 / .363 / .375 and .416 / .419 / .434 / .448). So part of the board's low 110 us result is the read
  count; the board is still lower (Ld .302, Lq .329): with 3 reads several fall on the same ADC sample (40 us).
- Graph /mnt/project-files/issue-110/l_zigzag_esc1_board.png: top = square on the 1 A plateau (RL model with the ESC1
  dead-time curve, PWM 40 us, duty from the next period, reads as many per half as on the board), bottom = Ld / Lq vs
  half-period, board 1 A / 2 A, sim 25 / 10 us reads, LCR lines. Data lub.json, script plot_lboard.py.

## 2026-12-21 05:40: #110 zigzag XU, correction of the long-half bias (sim)
- XU now also prints, per axis: (1) R-corrected L = (2 dV - R (i_up - i_dn)) / (b_up - b_dn), R = motor.phase_resistance
  (MR<R>), i = mean of the reads of each half; (2) exponential L from the curvature (parabola fit per half, no R
  needed): tau = -(b_up - b_dn) / (2 (c_up - c_dn)), L = 2 dV / ((b_up - b_dn) + (i_up - i_dn) / tau), and tau d/q.
  The straight-line L stays in the "XU: half" line (xu_steps.py unchanged).
- Sim, ESC1 fitted, noise 0.04 A, reads 10 us apart, halves 110-3000 us (data luc.json, graph
  /mnt/project-files/issue-110/l_zigzag_correction.png). Exponential: 6427 1 / 2 A within ±3 % from 250 to 3000 us
  (line +36..+41 % at 3000, R-corrected +13..+20 %); gimbal (tau 0.4 ms) ±7 % from 250 to 1030 us (line +79 % at
  1030); drone (tau ~0.1 ms) +4..+5 % / -8..-2 % at 250-400 us only. tau measured: 6427 1.5-2.5 ms (= L / R_inc,
  R_inc ~0.22 at 1 A: the dead-time slope adds to R), gimbal 0.36-0.45, drone 0.07-0.12 ms.
- The R x i correction with the model R only halves the bias: the slope that matters is the incremental R including
  the dead-time slope at the plateau current (6427: ~0.22 at 1 A vs 0.165), which the curvature gives directly.
- Rule without reference (crit_l.py): keep a half if reads >= 10 and 0.3 <= (H - 80 us) / tau <= 3 (below 0.3 the line
  is enough, above 3 the parabola no longer fits the exponential); plateau = first two successive kept halves within
  5 %. Result: 7 of 8 axes accepted within ±4.6 % (6427 Ld/Lq 1 and 2 A, drone Ld +4.6 %, gimbal Ld +3.4 %, Lq -1.5 %);
  drone Lq: no plateau (honest).
- Board: the 01:17 run kept only the final L per step (no reads), so it cannot be corrected offline; rerun with this
  firmware (prints all three) needed. On the board reads are ~20 us apart, so reads >= 10 means halves >= ~300 us.

## 2026-12-21 06:30: #110 zigzag + exponential + averaging, auto stop, vs characteriseMotor (sim)
- XU: blocks of 16 cycles give standard errors of the slope gap (bw) and of the curvature gap (cw); best estimate =
  exponential if |cw| > 3 SE (>= 4 blocks) and (H - 80 us) / tau >= 0.3, else the line. `XE<max cycles>[,<tol>]`:
  repetitions per axis (0 = 0.4 s worth) and auto stop when SE(bw) / bw <= tol (and SE(cw) / |cw| <= 5 tol if exp).
  Prints "XU: best Ld / Lq (line|exp), cycles d/q, time d/q".
- Sim ESC1 fitted, noise 0.04 A, reads 35 us apart (no read cost in the sim yet), cycles 25-800 and auto stop 1 / 2 %
  (max 1 s per axis); characteriseMotor with the fix (XM) at 3 voltages. Data lrep.json, graph
  /mnt/project-files/issue-110/l_zigzag_averaging.png.
- 6427 (1 A): halves 250-1500 us within ±2 % from 200 cycles; auto stop 2 %: 0.14-0.4 s per axis, worst 0..3 %.
  180 us: only 3 reads per half, no curvature, -9..+8 % even at 800 cycles.
- Drone: only 250 us right (+6 / -4 %, auto stop 0.03 s); 180 us +18 / +36 % (3 reads, no curvature);
  >= 400 us +13..+150 % (the parabola no longer follows the exponential, H >> tau).
- Gimbal (0.96 V plateau, 0.18 A): 400-530 us ±4 % at 400-800 cycles (0.7-1 s); auto stop 2 % often ~1 s or stops
  early at +10..+20 %.
- characteriseMotor (fix): ~12 s for the L part (both axes), 6427 +14..+43 %, gimbal +17..+23 %, drone fails / +178 %.

## 2026-12-21 07:00: #110 board read rate in the sim, replay of the 01:17 XU board steps
- Board read rate from the 01:17 counts (3 / 9 / 23 / 48 reads per half at 110 / 250 / 530 / 1030 us, first read at
  min(80 us, H / 2)): one 3-phase read + dq + loop every ~20 us with the 10 us delay -> ~10 us per read (not 35 us).
  Sim: new cfg `adc_read_us` (time per ADC channel read, advances the plant; added to the loop time inside loop()),
  3.3 us per channel on the ESC1 (3 shunts). ADC quantisation already 12 bit: 3.3 V / 4096 / (0.003 x 64/7) = 29.4 mA
  per count, as the board.
- Replay of the 7 board steps (ESC1 fitted, noise 0.04 A, limit 2 A, XE0 = 0.4 s worth): reads per half now 3 / 9 /
  23 / 48 = board. Line L, sim vs board: 110 us Ld +3 / -16 %, Lq +5 / -23 % (1 A), +3 / -12 %, +5 / -22 % (2 A);
  250 us +2 / -8 %, -1 / -3 % (1 A), +2 / -11 %, +3 / -7 % (2 A); 530 us +1 / -1..-2 %, 0..+1 / +1..+2 %; 1030 us +4 / +10 %,
  +4 / +7 % (exponential in the sim: +1 / 0 %). Data l7.json.
- So the read count and the ADC steps do NOT explain the board's low L at 110-250 us (the stale ADC sample only
  shifts the reads, unbiased over the unsynchronised phase). Remaining lead: the motor's inductance falls with
  frequency (eddy currents in the laminations; a 110 us half = ~4.5 kHz square, LCR at 100 Hz); the sim has a
  constant L. Check: DE-5000 at 1 kHz and 10 kHz on the motor alone.

## 2026-12-21 07:40: #110 zigzag XU on a slow board (simulated F103), running sums
- XU per-half fit now uses running sums (O(1) per read, u from the middle of the read window, i relative to id0, all
  float): on a slow MCU the old store-then-fit step ran between halves with the voltage still applied (sim, F103,
  45 reads: line -7 %, exp +8 %). ESC1 results unchanged (530 us .362 / .431, 1030 us exp .363 / .429). XE 3rd
  argument (sim only): MCU time of the per-half step [us].
- Simulated F103 hoverboard (build f103 + BENCH_6427_CS_CAL, 26 V, PWM 16 kHz, 2 shunts, ~40 mA per count, noise
  0.085 A), limit 1.48 A, read cost 25 / 45 (estimate, ~2900 cycles of soft-float read + Clarke/Park + sums) / 90 us
  per read + 10 us delay, 25 us per half; 1 s per axis and auto stop 2 %. Data lf103.json, graph
  /mnt/project-files/issue-110/l_zigzag_f103.png.
- 6427 (1 A): works from 400 us halves (>= ~6 reads): worst 1-6 %; 530-2000 us 1-4 % at any read cost; auto stop
  2 % ends in 0.25-0.4 s at 1500-2000 us (0.16-0.84 s at 400-1030 us, one +8 % Lq at 1030 us / 45 us reads).
  Below 400 us: < 3 reads (nothing) or +16 %.
- Gimbal (0.18 A plateau = 2 counts of noise): 3-33 %, no reliable duration. Drone: trips at 1.48 A (dV x H / 15 uH
  >> limit); with 4 A and dV 5 %: +17..+40 %. Not measurable this way on this board.
- Eddy-current lead (board L low at 110-250 us): Candas measures the motor alone with the DE-5000 at 1 and 10 kHz.

## 2026-12-21 08:30: #110 relay identification of the current loop (sim only)
- New bench commands (BENCH_SIMULATOR or BENCH_ZIGZAG_L): `XX<Ic>,<dV>[,<h1 mA>[,<h2 mA>[,<ms>]]]` relay on d around Ic
  (plateau voltage found by a ramp as XU, cap 4 V_dt), d at Ic / 1.5 Ic, q around 0 A with d held; self trip at
  1.3 x current limit. `XXW<from>,<to>[,<ms>]` fit window (default 0.25..0.6 of the previous half of that sign), run
  length. `XXS<P>,<I>[,<i0>,<i1>]` d current step with given PI gains (loopFOC-like loop, bench LPF), prints rise and
  overshoot. Sim: trace rows now also on ADC reads (blocking commands appear in traces).
- First version (L and delay from switching times with two hysteresis widths) failed: PWM 40 us locks the cycle, ±20 %.
  Line fit per half from 1/3 to the end: +8..+20 % with noise (noise-triggered switching biases the last reads); window
  0.25..0.6 + R x mean-current gap term: fixed.
- ESC1 model (fit board, 6427, noise 0.04, adc_read_us 3.3, Ic 1, dV -0.5, h 250/500 mA, 0.5 s), 6 seeds:
  Ld -4.8..+1.1 %, Lq -4.9..+1.6 %, delay 72-84 us, R 0.20 (truth 0.16: 1-1.5 A still in the dead-time knee; V/I 0.425).
- F103 model (CS_CAL, read 45 us, noise 0.085, Ic 0.7): 100 ms runs Ld -12..+23 %, Lq -8..+39 %; 500 ms runs
  Ld -2..+12 %, Lq -7..+17 %; delay 170-250 us; R 0.28-0.29.
- ESC1 drone: halves ~120 us = 3 PWM periods, L wrong (+800 %). ESC1/F103 gimbal at 0.1 A: noise-level, fails.
- PI from the relay (wc = (pi/6)/(delay + LPF Tf), P = L wc, I = R wc), XXS step true id: ESC1 P 1.02 I 591 rise 420 us,
  overshoot 6 % (library default P 2 I 100: 140 us, 23 %); F103 P 0.335 I 272 rise 1300 us, 10 % (default: 90 %,
  ringing). Gains from true L/R with assumed delay 0-150 us give 5-19 % overshoot: the delay guess matters less than Tf.
- Commit see git log (bench.cpp XX/XXS, simfw.cpp traceTick). Graph /mnt/project-files/issue-110/relay_current_loop.png.

## 2026-12-21 09:30: #110 most reliable R and L routine, one hour of iterations (sim only)
- Bench command `XXC<Imax>[,<Vmax>]` (~90 lines, BENCH_SIMULATOR or BENCH_ZIGZAG_L): d ramp, the voltages where id
  crosses 30..100 % of Imax held 20 ms + 64 reads averaged; R from U = R I + a - b/I (dead-time drop that shrinks as
  the switching transition shortens with the current) over the 8 points, plain line over the upper 5 printed too; then
  zigzag around the 60 % voltage: first short pass, then half = L / 2 R_inc (>= 10 reads), step for 20 % of Imax ripple,
  R_inc = R + b/I^2 in the L term, blocks of 16 cycles until 2 % (max 1 s). Flags: R <= 0.3 x line -> "raise Imax";
  L/2R < half the minimum half -> "motor too fast".
- Iterations: 4 holds -> PWM duty quantisation gives ±10 % local slopes (8 points); ramp LSQ instead of holds -> noise
  in I biases the slope low (gimbal -6..-60 %): holds kept. Plain line on dead-time boards: +18 % (ESC1 6427 2 A),
  +40 % (ESC1 drone), +30 % (F103 6427): a - b/I model brings them to -4..+6 %, F103 6427 -3..+11 %.
- Matrix (3 seeds): ESC1 fit/little/none x 6427 (2 and 4 A), drone 2 A, gimbal 0.5 A; F103 (read 45 us, noise 0.085)
  with and without dead time. R within ±6 % except: ESC1 small/no dead-time 6427 at 2 A +7..+9 % (also the plain
  line, ok at 4 A, unexplained), F103 gimbal +13..+19 %, F103 drone flagged (knee deeper than 1.48 A).
  L within ±7 % on every ESC1 case and F103 6427; drone ESC1 0-9 % (flagged, conservative); F103 gimbal/drone flagged.
- Graph /mnt/project-files/issue-110/rl_best_method.png, data m5.json, scripts m2.py, plot_best.py.

## 2026-12-21 10:40: #110 XXC robustness and sine injection for L (sim only)
- Builds: sim `simfw_esc1_ly` / `simfw_f103_ly` (BENCH_CHARAC_3PT, F103 + BENCH_6427_CS_CAL), bench.cpp on this commit.
- XXC changes: rotor aligned first (ramp to 0.7 Imax, 300 ms, then Imax), points taken on a DOWN ramp, angle rounded to a
  multiple of 60 deg el (3rd arg = angle offset), curved model also when the line intercept > 20 % of the top voltage,
  R flagged when the line slope <= 0, L flagged when <= 0.
- XXC robustness (th0 0/60/150/270, angle 45/90, offset, gain, dead-time per phase, noise; 3 seeds): ESC1 6427 48/48 ok,
  R -5.6..+4.7 %, L <= 5.2 %; ESC1 drone L always flagged (motor too fast); ESC1 gimbal R -3.6..+11 %, L <= 15 %, noise
  0.15 A trips; F103 6427 R -3.9..+11.6 %, L <= 6 %; F103 gimbal flagged or trips.
- XXC matrix (3 seeds): ESC1 6427 R/L +-2 %, drone R -8..+2 % (L flagged with dead time), gimbal R +-7 %, L <= 14 %;
  F103 6427 R +1..+6 %, L <= 6 %; F103 drone trips (R flagged), gimbal flagged.
- New XXF<f>,<A>,<Ib>: d bias Ib, sine A at f on d then q (max(20/f, 0.3 s) each), lock-in of current vs commanded
  voltage, delay correction Z*exp(-j w tau), tau = 1 PWM period + read time. Results (3 seeds, A sized for ~0.4-0.5 A
  ripple): ESC1 6427 200-1000 Hz Ld/Lq within 2.5 %; drone 300-3000 Hz within 1.3 % (no dead time), with dead time
  Lq -10 % at bias 1 A, -2..-4 % at 2-3 A (bias must be >= 2x the ripple); gimbal 300 Hz within 2 %; F103 6427 within 3 %,
  F103 gimbal within 8 %, F103 drone 11-31 % (too fast for 45 us reads). Without the delay correction L is -15..-75 %
  off from ~800 Hz. Real part = incremental R (R + dead-time slope at Ib: 6427 0.22 at 1 A with dead time), not R.
- Lq at 50 Hz is -20 % (rotor moves under q injection): use >= 200 Hz.
- Graph /mnt/project-files/issue-110/l_sine_vs_zigzag.png, scripts xf.py, sw1-4.py, plot_sine.py there.

## 2026-12-21 11:00-12:15: #110 ESC1 model: R refit on the board data, eddy-current option for L (sim only, no board)
- Board R readings reconciled (6427 on the ESC1): static vector sweep 0.24-3 A (20/12 21:52, no AMC module) fitted with
  U = R I + a - b/I (dead-time drop still rising as the commutation shortens): R 0.160-0.165 as read, a 0.30-0.32 V,
  b 0.05-0.066; the same fit on the old model (true circuit 0.160) gives back 0.158-0.160. XW 4 A ramps (20/12 23:44),
  3 points each, same fit: 0.164-0.169. So the 0.175 "slope above the knee" (XM 0.4-0.6, static sweep, XW) is R plus
  the dead-time tail b/I^2 (~0.015 Ohm at 2 A, hence ~+8-9 % at 2 A); the old model with R 0.160 already gave 0.174 on
  the static sweep. charac_run's 0.1475 (14/12) is its flat-knee fit: the same fit on the board sweep gives 0.145
  (<= 2 A) and on the model 0.166: the knee shape biases it by ±15 %, not the current gain.
- With the AMC1301 gains (board reads +1.6 % A, +2.7 % B, C exact; test-log 20/12 21:12) in the model (gaina / gainb),
  grid over rds / tsw / coss on the static sweep then the XW points: rds 0.011, tsw -1.2e-7, coss 1.5e-8: static rms
  2.5 mV (= the 0.01 V command step), XW rms 4.5 mV, XW slope 0.1715 (board 0.173-0.176). Circuit 0.166 Ohm = motor
  0.155 (DE-5000, ±0.0025) + ~11 mOhm MOSFET / shunt / traces / leads. Now the ESC1 profile defaults of simfw
  (with the reference motor R 0.155, Ld 0.358, Lq 0.430 mH, KV 17.17); before tsw -0.43e-6, coss 2e-9, rds 0.005.
- L: new plant option (Arduino-FOC-sim branch claude/project-thread-ecirc9): part ed / eq of Ld / Lq in parallel with
  R_e = 2 pi fe e L (eddy currents), L(f) = L (1 - e + e / (1 + (f / fe)^2)), off by default. Replay of the 7 board
  XU steps (01:17; reads 3 / 9 / 23 / 48 per half as the board, 3 seeds): constant L rms 11.6 % vs board (110 us
  Ld +11..+13 %, Lq +22..+23 %); grid e 0.1-0.4 x fe 1-5 kHz: best ed 0.12, eq 0.20, fe 2000: rms 3.1 % (110 us
  -1 / 0 %, 250 us Ld +5..+8 %, Lq -1..-3 %, 530 us 0..-2 %). Ld alone prefers ed 0.10 at 1 kHz, Lq 0.25 at 3 kHz: the
  3-read points are noisy, the values are loose. 1030 us Ld stays -6 % (board +10 % vs LCR): not eddy currents.
- Check (DE-5000, motor alone, same rotor position, one phase pair, Ls and ESR): prediction with these values at the
  740 uH (100 Hz) position: 1 kHz ~720 uH, ESR ~0.56 Ohm; 10 kHz ~645 uH, ESR ~1.5 Ohm line to line (ESR 0.31 at DC). Without
  eddy currents: L flat within ~2 %, ESR ~0.31-0.35. If confirmed: switch ed / eq on in the ESC1 profile.
- Scripts /mnt/project-files/issue-110/eddy/ (sv.py, grid.py, xw.py, fit.py, l7.py, eg.py), data grid*.json, eg.json.

## 2026-12-21 14:10: #110 ESC1 model: eddy currents from the DE-5000 at 100 Hz / 1 kHz / 10 kHz (owner's LCR readings, sim)
- DE-5000 (owner, 13h, read by voice), motor 6427 alone, yellow-green pair, series Ls / Rs after open / short
  calibration, wheel not moved within a series. Min Ls position: 100 Hz 731 (728) uH / 0.30 Ohm, 1 kHz 707 uH / 0.509,
  10 kHz 615 uH / 9.51 Ohm. Max Ls position: 986 (987) uH / 0.48, 850 uH / 0.586, 712 uH / 12.37 Ohm. Cogging makes the
  extrema uncertain by a few % (14/12 at 100 Hz: 715-860 uH).
- L falls with frequency: confirmed. One branch per axis fitted on the L values (per phase = line to line / 2):
  d 0.366 mH, ed 0.165, fe 1994 Hz (board-XU fit this morning: ed 0.12, fe 2000); q 0.495 mH, eq 0.283, fe 1006 Hz.
  New plant key `feq` (q axis corner, 0 = fe). The 10 kHz ESR (+4.6 / +6.0 Ohm per phase) is far above one branch
  (0.9 / 1.0): a second fast branch (~17-20 kHz) fits L + R together, with little effect on L below 5 kHz: not modelled.
- Replay of the 7 board XU steps with these LCR values (not tuned on the board, 3 seeds): rms 4.4 % (Ld -4 / +6..+9 /
  +2 %, Lq +1..+2 / -1..-3 / +5..+6 % at 110 / 250 / 530 us, 1030 us -4 / +11 %); constant L 11.6 %; board-tuned
  ed 0.12 / eq 0.20 3.1 %. Lq 0.465-0.475 mH at 100 Hz (eq 0.24-0.26) gives 4.1-4.2 %: within the cogging uncertainty.
- ESC1 profile of simfw now: Ld 0.366, Lq 0.495 mH, SIM_EDDY 0.165, 0.283, 2000, 1000 (static R sweep unchanged).
  Script /mnt/project-files/issue-110/eddy/lcr.py.

## 2026-12-21 13:30: #77 6th harmonic of id on the F103 6427: real current, dead-time shape refit (virtual bench, no board)
Board data already recorded (Vaio): `data/2026-12-16/trace_6427fix_p2/_m2` (trace_run, +-2 rad/s, D 0.409, PI
0.2/0.3), `data/2026-12-17/xj_*` (same with id +-0.5 A), `data/2026-12-17/adc_sync_v5/_v15_*_scope.npz` (AMC1301
module on the 3 phases, 120 ms at 0.4 us, 5 and 10.9 rad/s, default settings, dead-time compensation 0),
`data/2026-12-16/static_vector_6427_cal94_a2/_b.log` (0.25-1.3 A on phases A, B) and `charac_6427_perf.json`
(deadtime: R 0.1966, Ud 0.367, knee 0.126 A). Model simfw_f103_cal (Arduino-FOC 5cfdabf, drivers 1f67e02). Scripts:
project files issue-77/scripts-h6 (evall.py: static vectors + charac-like fit + running harmonics in one call).

- **The h6 is in the true current, not in the sensing.** AMC module, true current vector against its own uniform
  rotation, 6th harmonic across / along the current: 5 rad/s 0.051 / 0.043 A, 10.9 rad/s 0.067 / 0.084 (model with the
  same commands 0.019 / 0.017 and 0.033 / 0.021). Board read vs module on the 150 synchronised samples: no error that
  follows the current sign (fit 0.000-0.013 A, +-0.012), so the multimeter intercepts of 16/12 do not act while turning.
- In the frame of the current (+2 rad/s, compensation 0.409 V, ramp 0.2 A), 6th harmonic across / along: board 0.044 /
  0.001 at id 0 (|I| 0.38 A), 0.024-0.035 / 0.010-0.026 at id +-0.5 (|I| 0.63 A). Model with a linear coss: across at
  id 0 rises as coss falls (4.9 nF 0.005, 3 nF 0.020, 2.2 nF 0.034, 1.5 nF 0.045) while across at id +-0.5 falls (0.044,
  0.029, 0.018, 0.011): 1.5 nF fits id 0 and the AMC run (0.053 / 0.032), 3-3.5 nF fits id +-0.5; no coss fits both.
- Tried and rejected (plant code kept as patches in project files issue-77, not pushed): a switching delay growing with
  the leg current, saturating (tswi, tswis; 36 cases: static knee fit stays 0.055-0.07 A, id +-0.5 harmonic too low)
  and a voltage dependent node capacitance cnl / sqrt(1 + vds / vj) on each MOSFET (48 cases: best error 0.026 A,
  not better than a linear coss).
- Static vectors: the board needs ~0.3 V/A above 0.5 A, the model with R 0.155 only ~0.22: the board side adds
  resistance (charac_run R 0.197 vs 0.164 on the old model).
- **Refit** (F103 profile, simfw.cpp): coss 4.9 -> 3 nF, tsw 0.25 -> 0.2 us, R 0.155 -> 0.19 (motor + board).

| | static vectors rms | charac R / Ud / knee | id h6 id 0 | id / iq h6 id +0.5, -0.5 | AMC 5 rad/s across / along | uq at 2 rad/s |
|---|---|---|---|---|---|---|
| board | | 0.197 / 0.367 / 0.126 | 0.044 | 0.022 / 0.032, 0.032 / 0.030 | 0.051 / 0.043 | 0.586 |
| old profile | 41 mV | 0.164 / 0.385 / 0.147 | 0.005 | 0.030 / 0.040, 0.042 / 0.031 | 0.019 / 0.017 | 0.568 |
| refit | 25 mV | 0.200 / 0.362 / 0.095 | 0.023 | 0.018 / 0.025, 0.029 / 0.016 | 0.039 / 0.029 | 0.600 |

  Velocity sd, iq mean / sd, velocity h1 / h2 at +-2 rad/s unchanged (0.069-0.073, 0.380, 0.051). Half of the id h6
  gap remains; so does id h3 (board 0.025, model 0.007).
- Reading: the board's loss looks sharper than its static knee when turning at small current, and softer at larger
  current. Something that depends on more than the instantaneous phase current (gate drive with the duty, bootstrap,
  per-leg timing with the current direction) is not in the model. Check at the bench (scope, soldered points of #99):
  node voltage of one leg in the dead time at 0.1, 0.3, 0.6 A, static and turning at 2 rad/s.

## 2026-12-21 17:02: #110 XXC and XXF on the ESC1, first board run (12 V, owner at the bench, wheel free)
- ESC1, env esc1_zigzag (foc-testbench 534d260, branch claude/project-thread-fjtdx7, cloud 50839102199), OpenOCD flash,
  magic ok, Vbus 12.13 V, current limit 2 A (unchanged), 6427 motor reconnected after the LCR measurements, no clamp.
  bench_cmd.py on COM8, one command per step, spoken steps, ME0 after each. No STOPPED, no odd noise reported.
  Raw replies on the Vaio: C:/Dev/notes/issue-110/xxcf_esc1_2026-12-21.txt.
- References (owner, DE-5000, motor alone, same day, already per phase = line-line / 2): 100 Hz Ld 0.366 Lq 0.493 mH, R 0.15 Ohm; 1 kHz Ld 0.354 Lq 0.425 mH.

```
XXC2,1.5
XXC points I/U: 0.6011/0.3020 0.8091/0.3640 0.9926/0.4140 1.1523/0.4500 1.3611/0.4900 1.5959/0.5340 1.7443/0.5620 1.9264/0.6000
XXC: R [Ohm] 0.1606 (line 0.2176, curved 0.1606, used curved), drop [V] 0.325, Ld [mH] 0.3807, Lq [mH] 0.4362, half [us] 1021, dV [V] 0.172, read [us] 19.8, cycles 80/80
XXC2,1.5
XXC points I/U: 0.6185/0.3120 0.8126/0.3680 0.9759/0.4100 1.1709/0.4540 1.3567/0.4940 1.5923/0.5340 1.7336/0.5640 1.9975/0.6120
XXC: R [Ohm] 0.1619 (line 0.2137, curved 0.1619, used curved), drop [V] 0.322, Ld [mH] 0.3839, Lq [mH] 0.4303, half [us] 1021, dV [V] 0.170, read [us] 19.8, cycles 80/80
XXF1000,1,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 1.000, d R -0.9022 L [mH] 0.3714 (comp R 0.2341 L 0.3964), q R -1.0359 L [mH] 0.4140 (comp R 0.2337 L 0.4440), read [us] 33.6
XXF500,.55,1
XXF: f [Hz] 500.0, Ib [A] 1.00, A [V] 0.550, d R -0.0253 L [mH] 0.4137 (comp R 0.2716 L 0.4047), q R -0.0101 L [mH] 0.4583 (comp R 0.3182 L 0.4469), read [us] 33.2
XXF200,.22,1
XXF: f [Hz] 200.0, Ib [A] 1.00, A [V] 0.220, d R 0.2041 L [mH] 0.4152 (comp R 0.2507 L 0.3987), q R 0.2693 L [mH] 0.4318 (comp R 0.3175 L 0.4105), read [us] 32.5
XXF1000,1,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 1.000, d R -0.9045 L [mH] 0.3711 (comp R 0.2309 L 0.3963), q R -1.0236 L [mH] 0.4146 (comp R 0.2462 L 0.4437), read [us] 33.6
```
- XXC: repeatable (R 0.161 / 0.162, Ld 0.381 / 0.384, Lq 0.436 / 0.430 mH). Curved fit used both times (line 0.21-0.22
  Ohm, dead-time drop 0.32 V). Ld +5 to +8 % above the LCR (0.354-0.366), Lq +1 to +3 % above the 1 kHz LCR (0.425).
- XXF: 1 kHz repeat within 0.1 % (L) and 6 % (q R comp). Raw R is negative at 1 kHz (-0.9 Ohm) and 500 Hz: the loop delay
  dominates, only the "comp" values are usable. Comp Ld 0.396 / 0.405 / 0.399 mH (1000 / 500 / 200 Hz), +12 % above the
  1 kHz LCR; comp Lq 0.444 / 0.447 / 0.411 mH. Comp R_inc 0.23-0.32 Ohm, above the XXC R (0.16): the delay model
  (one PWM period + one read) is probably not exact, which moves both R and L.
- 17:20, follow-up (go typed by the owner for these two commands): is the Ld excess caused by phases B/C at -0.5 A
  (dead-time knee) with a 1 A bias? Same firmware, d bias 1.6 A (B/C at -0.8 A), ME0 after each, no STOPPED.

```
XXF1000,1,1.6
XXF: f [Hz] 1000.0, Ib [A] 1.60, A [V] 1.000, d R -0.9015 L [mH] 0.3621 (comp R 0.2083 L 0.3881), q R -1.1318 L [mH] 0.4126 (comp R 0.1434 L 0.4496), read [us] 33.6
XXF200,.22,1.6
XXF: f [Hz] 200.0, Ib [A] 1.60, A [V] 0.220, d R 0.1694 L [mH] 0.4020 (comp R 0.2147 L 0.3881), q R 0.1732 L [mH] 0.4319 (comp R 0.2218 L 0.4175), read [us] 32.6
```
- 1 A -> 1.6 A: comp Ld 0.396 -> 0.388 mH (1 kHz, -2 %) and 0.399 -> 0.388 (200 Hz, -3 %); still +10 % above the 1 kHz
  LCR (0.354). Comp Lq barely moves (0.444 -> 0.450, 0.411 -> 0.418). Comp R lower (d 0.23-0.25 -> 0.21; q at 1 kHz
  0.23 -> 0.14). The dead-time knee explains only a small part of the Ld excess.

## 2026-12-21 17:57-18:05: #110 ESC1 XXF with a negative d bias, wheel clamped (12 V, owner at the bench)
- Ld saturation check: is the XXF Ld excess (+10 % vs LCR) magnetic? Env esc1_zigzag, OpenOCD flash, magic ok, limit 2 A.
  Raw replies on the Vaio: C:/Dev/notes/issue-110/xxf_sat_esc1_2026-12-21.txt.
- Build 50845286355 (a264f05), wheel free, reference. First try with sandpaper on the clamp part touching: d/q swapped
  (rotor not aligned), discarded; sandpaper removed, second try:

```
XXF: f [Hz] 1000.0, Ib [A] 1.60, A [V] 1.000, d R -1.1062 L [mH] 0.4325 (comp R 0.2170 L 0.4656), q R -0.9672 L [mH] 0.3640 (comp R 0.1503 L 0.3944), read [us] 33.3   (sandpaper, discarded)
XXF: f [Hz] 1000.0, Ib [A] 1.60, A [V] 1.000, d R -0.9274 L [mH] 0.3648 (comp R 0.1880 L 0.3924), q R -1.1618 L [mH] 0.4150 (comp R 0.1182 L 0.4539), read [us] 33.3
```
- Build 50852733293 (abdb2ff, XXF 4th arg = hold at +|Ib|): `XXF1000,1,-1.6,10` from wheel free, the owner clamped the
  wheel during the 10 s hold (current kept, no ME0), then the two other runs clamped. No STOPPED.

```
XXF: HOLD
XXF: f [Hz] 1000.0, Ib [A] -1.60, A [V] 1.000, d R -0.9857 L [mH] 0.3387 (comp R 0.0642 L 0.3731), q R -1.1639 L [mH] 0.4228 (comp R 0.1397 L 0.4610), read [us] 33.4
XXF: f [Hz] 200.0, Ib [A] -1.60, A [V] 0.220, d R 0.1393 L [mH] 0.3845 (comp R 0.1825 L 0.3728), q R 0.1766 L [mH] 0.4351 (comp R 0.2254 L 0.4205), read [us] 32.3
XXF: f [Hz] 1000.0, Ib [A] 1.60, A [V] 1.000, d R -0.9761 L [mH] 0.3789 (comp R 0.1856 L 0.4084), q R -1.1620 L [mH] 0.4240 (comp R 0.1453 L 0.4619), read [us] 33.4   (clamped check)
```
- Comp Ld at -1.6 A: 0.373 mH (1 kHz and 200 Hz), vs +1.6 A free 0.392 / 0.388 and clamped 0.408. Ld is LOWER against
  the magnet, the opposite of magnetic saturation (less flux should give a higher L): saturation does not explain the
  excess. -1.6 A is still +5 % above the 1 kHz LCR (0.354). Comp Lq 0.461 / 0.421, unchanged within 2 %.
- The clamped +1.6 A check is +4 % on Ld vs free (0.408 vs 0.392): small rotor shift at clamping, or the clamp itself.
- 18:10, repeat (go typed by the owner; the owner had moved the wheel by hand so the alignment is visible). Same
  firmware (flash compared with the build 50852733293 firmware.bin: 0 bytes differ), same sequence, no STOPPED, ME0
  after each, steps announced aloud.

```
XXF1000,1,-1.6,10
XXF: HOLD
XXF: f [Hz] 1000.0, Ib [A] -1.60, A [V] 1.000, d R -1.0519 L [mH] 0.3576 (comp R 0.0579 L 0.3947), q R -1.1871 L [mH] 0.4207 (comp R 0.1130 L 0.4608), read [us] 33.4
XXF200,.22,-1.6
XXF: f [Hz] 200.0, Ib [A] -1.60, A [V] 0.220, d R 0.1323 L [mH] 0.4060 (comp R 0.1780 L 0.3947), q R 0.1738 L [mH] 0.4372 (comp R 0.2228 L 0.4229), read [us] 32.3
XXF1000,1,1.6
XXF: f [Hz] 1000.0, Ib [A] 1.60, A [V] 1.000, d R -0.9032 L [mH] 0.3531 (comp R 0.1784 L 0.3802), q R -1.1702 L [mH] 0.4192 (comp R 0.1240 L 0.4582), read [us] 33.4   (clamped check)
```
- Owner: the wheel moved at alignment; clamping it probably moved it a tiny bit; it did not move during the sines.
- Comp Ld at -1.6 A: 0.395 mH (1 kHz and 200 Hz), clamped +1.6 A check 0.380. The order is reversed vs the 17:57 run
  (-1.6 A 0.373, +1.6 A clamped 0.408): the run-to-run spread (4-5 %, rotor position / clamping) is as large as the
  effect looked for. No sign of saturation; Lq unchanged (0.461 / 0.423 / 0.458).
- 18:13, d bias 2 A (owner asked for a stronger alignment so the wheel moves less at clamping; go typed by the owner;
  2 A = current_limit, no limit or firmware change, smaller sine so the peak stays under the 2.6 A self trip).
  Same firmware, steps announced aloud, ME0 after each.

```
XXF1000,.8,-2,10
XXF: HOLD
XXF: f [Hz] 1000.0, Ib [A] -2.00, A [V] 0.800, d R -1.0120 L [mH] 0.3522 (comp R 0.0785 L 0.3871), q R -1.1735 L [mH] 0.4150 (comp R 0.1094 L 0.4547), read [us] 33.4
XXF200,.18,-2
XXF: STOPPED. f [Hz] 200.0, Ib [A] -2.00, A [V] 0.180, d R 0.0000 L [mH] 0.0000 (comp R 0.0000 L 0.0000), q R 0.0000 L [mH] 0.0000 (comp R 0.0000 L 0.0000), read [us] inf
```
- Step 1: comp Ld 0.387 mH at -2 A (vs 0.395 / 0.373 at -1.6 A in the two earlier runs), Lq 0.455.
- Step 2 tripped (|d| or |q| above 1.3 x 2 A = 2.6 A) before any measurement; the sequence stopped there, step 3 not run.
  ME0 sent, dbg.enabled 0 checked afterwards. Cause not known (2 A bias + ~0.34 A sine leaves ~0.25 A margin).
- Owner after the 18:13 run: the clamp slipped and came off during step 2, so the rotor jumped at -2 A: this explains the
  trip.
- 18:15, 2 A repeat (go typed by the owner, clamp tightened again), wheel free at alignment, no STOPPED, ME0 after each.

```
XXF1000,.8,-2,10
XXF: HOLD
XXF: f [Hz] 1000.0, Ib [A] -2.00, A [V] 0.800, d R -1.0642 L [mH] 0.3486 (comp R 0.0214 L 0.3875), q R -1.1847 L [mH] 0.4187 (comp R 0.1093 L 0.4588), read [us] 33.4
XXF200,.18,-2
XXF: f [Hz] 200.0, Ib [A] -2.00, A [V] 0.180, d R 0.1222 L [mH] 0.4032 (comp R 0.1676 L 0.3926), q R 0.1591 L [mH] 0.4345 (comp R 0.2079 L 0.4212), read [us] 32.3
XXF1000,.8,2
XXF: f [Hz] 1000.0, Ib [A] 2.00, A [V] 0.800, d R -0.8783 L [mH] 0.3480 (comp R 0.1867 L 0.3738), q R -1.1569 L [mH] 0.4166 (comp R 0.1289 L 0.4550), read [us] 33.4   (clamped check)
```
- Comp Ld at -2 A: 0.388 (1 kHz; 0.387 in the 18:13 run) and 0.393 mH (200 Hz); clamped +2 A check 0.374. Comp Lq
  0.459 / 0.421 / 0.455, unchanged.
- Summary of the clamped runs (comp Ld at 1 kHz, minus / plus bias): 17:57 0.373 / 0.408 (1.6 A), 18:10 0.395 / 0.380
  (1.6 A), 18:15 0.388 / 0.374 (2 A). Two runs of three give Ld slightly higher against the magnet (+4 %), the
  direction saturation predicts, but the spread between runs (rotor position, clamping) is the same size. With a
  positive bias, comp Ld goes down with the current: 0.396 (1 A), 0.388 (1.6 A), 0.374 (2 A clamped). Every value stays
  +5 to +12 % above the 1 kHz LCR (0.354, near zero current), so saturation does not explain the excess.

## 2026-12-21 18:40: #110 ESC1 XXF Ld vs sine amplitude (12 V, owner at the bench, wheel free)
- Does Ld grow with the sine amplitude (Rayleigh region / minor hysteresis loop)? Env esc1_zigzag, build 50852733293
  (foc-testbench abdb2ff), OpenOCD flash (probe 0669FF485671664867233960, COM8), magic ok, enabled 0 before the flash
  (ME0), Vbus 12.13 V, limit 2 A unchanged, phases reconnected, no clamp. Go typed by the owner after the question.
  bench_cmd.py one command per step, steps announced aloud, ME0 after each, no STOPPED, dbg.enabled 0 at the end.
  Raw replies on the Vaio: C:/Dev/notes/issue-110/xxf_amp_esc1_2026-12-21.txt.

```
XXF1000,.3,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 0.300, d R -0.7979 L [mH] 0.3694 (comp R 0.3182 L 0.3873), q R -1.0618 L [mH] 0.3967 (comp R 0.1581 L 0.4304), read [us] 33.4
XXF1000,.6,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 0.600, d R -0.9169 L [mH] 0.3741 (comp R 0.2246 L 0.3999), q R -1.0324 L [mH] 0.4057 (comp R 0.2095 L 0.4364), read [us] 33.4
XXF1000,1,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 1.000, d R -0.9507 L [mH] 0.3724 (comp R 0.1899 L 0.4008), q R -1.0582 L [mH] 0.4124 (comp R 0.2055 L 0.4442), read [us] 33.4
XXF1000,1.4,1
XXF: f [Hz] 1000.0, Ib [A] 1.00, A [V] 1.400, d R -0.9927 L [mH] 0.3853 (comp R 0.1880 L 0.4153), q R -1.0515 L [mH] 0.4195 (comp R 0.2309 L 0.4501), read [us] 33.4
```
- Comp Ld 0.387 / 0.400 / 0.401 / 0.415 mH for 0.3 / 0.6 / 1 / 1.4 V (sine current ~0.12 to ~0.55 A at 1 kHz):
  +7 % from the smallest to the largest amplitude. Comp Lq 0.430 / 0.436 / 0.444 / 0.450 (+5 %). Raw L moves the
  same way (d 0.369 -> 0.385, q 0.397 -> 0.420). The 1 V point repeats the 17:02 run (0.401 vs 0.396).
- L rises with the amplitude, as a Rayleigh (minor loop) behaviour predicts. A straight line through the four Ld points
  gives ~0.38 mH at zero amplitude, still ~+7 % above the 1 kHz LCR (0.354, small signal): the amplitude explains
  part of the excess, not all. At 0.3 V the signal is smallest, so the noisiest point (comp R d 0.32).
## 2026-12-21 18:00: #110 #125 ESC1 eddy currents refitted on the wheel-locked LCR values, R/L methods on the new model (sim only)
- DE-5000 per phase, wheel locked (#125, test-log aaa11b9), 100 Hz / 1 kHz / 10 kHz: Ld 0.357 / 0.347 / 0.302 mH,
  Lq 0.513 / 0.423 / 0.353 mH. One branch per axis, exact on the 3 points: Ld 0.357 mH, ed 0.162, fe 2170 Hz; Lq 0.515
  mH, eq 0.317, feq 880 Hz (afternoon by hand: 0.366 / 0.165 / 2 kHz, 0.495 / 0.283 / 1 kHz). ESC1 profile of simfw updated.
- Replay of the 7 board XU steps (3 seeds): rms 4.4 % (Ld -6 / +4..+7 / 0 %, Lq 0 / -2..-4 / +6..+7 % at 110 / 250 / 530 us;
  1030 us Ld -6, Lq +15 %).
- Methods on the new virtual ESC1 (6427, noise 0.04 A, reads 3.3 us per channel, 3 seeds). Truth: circuit R 0.166,
  L at 100 Hz 0.357 / 0.515, and L(f) of the model at the method's frequency (zigzag: f = 1 / 2 half):

| method | R | Ld (vs 100 Hz / vs L(f)) | Lq (vs 100 Hz / vs L(f)) |
|---|---|---|---|
| XXC 2 A (holds + zigzag ~1.1 ms halves, exponential) | 0.162 (-2 %) | 0.353 (-1 %) | 0.510 (-1 %) |
| XXC 4 A | 0.164 (-1 %) | 0.353 (-1 %) | 0.508 (-1 %) |
| XXF 200 Hz | | 0.352 (-2 / -1 %) | 0.489 (-5 / -4 %) |
| XXF 500 Hz | | 0.349 (-2 / -2 %) | 0.465 (-10 / -2 %) |
| XXF 1 kHz | | 0.338 (-5 / -3 %) | 0.414 (-20 / -2 %) |
| XU 250 us | | 0.342 (-4 / +4 %) | 0.390 (-24 / +3 %) |
| XU 530 us | | 0.350 (-2 / +1 %) | 0.434 (-16 / +1 %) |
| XU 1030 us | | 0.357 (0 / +1 %) | 0.484 (-6 / +1 %) |
| characteriseMotor fixed, XM0.6 | 0.301 (+81 %) | 0.484 (+36 %) | 0.706 (+37 %) |
| XM1.0 | 0.231 (+39 %) | 0.466 (+31 %) | 0.598 (+16 %) |

- Each L method reads the model's L at its own frequency within ±4 %; against the 100 Hz value, short pulses / high
  frequencies read low (Lq -16..-24 % at 250-530 us halves), as the board does. XXC stays within 2 % of R and of L at
  100 Hz. characteriseMotor (fix) is still dominated by the dead time (+31..+81 %).
- Board vs sim: XU 530 us board Ld 0.356 / 0.351, Lq 0.437 / 0.436, sim 0.350 / 0.434; XXF 1 kHz board (zero-amplitude
  extrapolation, cd71bf3) Lq 0.425 vs sim 0.414 (L(1 kHz) 0.423), Ld 0.38 vs sim 0.338: board Ld +12 % still unexplained.
- Scripts /mnt/project-files/issue-110/eddy/meth.py, data meth.json.

## 2026-12-21 19:00: #110 why the board Ld is +10 % (XXF 1 kHz 0.38 vs sim 0.34 / LCR 0.347), d-only causes (sim only)
- Virtual ESC1 (profile of 9aa56b7: eddy currents, dead time, AMC gains), XXF1000,1,1 (board conditions), 3 seeds.
  Base: Ld 0.339, Lq 0.412 (A 0.3 / 0.6 / 1.4 V: Ld 0.341 / 0.341 / 0.337, flat; the board rises .387 -> .415).
- XXF works at th = electrical angle rounded to 60 deg: d on a phase axis (A at start-up, open-loop angle 0), q on the
  B-C line (ia = 0). So a cause acting on the d-aligned phase only moves Ld.
- Rotor angle error (rotor locked at th0 from the d axis): 10 / 20 / 30 / 45 deg -> Ld 0.341 / 0.346 / 0.355 / 0.373,
  Lq 0.411 / 0.403 / 0.393 / 0.374. +12 % needs ~50 deg and would drop Lq by ~10 %: rejected (board Lq ok). The real
  wheel friction (tc 0.186) gives ~20 deg: Ld +2 %, Lq -2 %.
- Current gain of the d-aligned phase A: -8 % -> Ld 0.362 (+7 %), -13 % -> 0.375 (+11 %), Lq unchanged, same at
  200 Hz (0.390). Gain B -8 %: Ld +2 %, Lq +5 %. Reproduces the pattern, but a DC gain is excluded (AMC: A reads
  +1.6 %; XXC R on the same axis 0.161 = circuit, would read +13 %). Only an AC-only error of A's sense could do it.
- Per-leg dead time (A ±0.1-0.2 us, B +0.2 us): Ld within 1 %. Bias 2 A, no dead time: Ld 0.339-0.340. Delay
  compensation error: L error = -R_d x delay error, +0.04 mH needs ~-110 us (fitted delay 74 us = model): rejected.
- Not in the model, consistent with the data: the LCR "min of line to line" is Ld with d on a LINE axis (30 deg from
  the phases), XXF measures with d on a PHASE axis. An inductance varying with rotor position (harmonic of period
  60 deg el., or slot effects) of ±5 % would give the +10 % on d only. Board-free check (LCR, wheel clamped where XXF
  aligns: d current on phase A, then motor unplugged): A vs (B and C shorted) = 1.5 Ld at that position -> 0.52 mH at
  1 kHz if Ld = 0.347, ~0.57 if 0.38; A-B at the same position = 2 (0.75 Ld + 0.25 Lq) -> 0.73 / 0.78 mH.
- Script /mnt/project-files/issue-110/eddy/ld.py.

## 2026-12-21 19:55-20:05: #110 LCR at the d axis on phase A (12 V, owner at the bench, go typed for the vector)
- ESC1 wires: phase A = green (OUT1), B = blue (OUT2), C = yellow (OUT3) (owner; matches the AMC channel order of 20/12
  and #125 yellow = C).
- `static_vector.py --phase a`, esc1_zigzag build 50852733293 (not reflashed): 1 A (10 s) U 0.43 V, ia 1.061 / ib -0.558
  / ic -0.477 A; 2 A (8 s) U 0.61 V, ia 1.997 / ib -1.030 / ic -0.931 A, electrical angle 4.712 rad (phase A axis), no
  fault, ME0. Two earlier tries cut by the 30 s run timeout (hold 25 / 18 s + ~10-20 s voltage ramp), no fault. Raw log
  on the Vaio: C:/Dev/notes/issue-110/static_vector_phaseA_lcr_2026-12-21.txt.
- Wheel clamped there, motor unplugged, DE-5000 at 1 kHz: green vs (blue + yellow shorted) 513 uH = 1.5 Ld -> Ld 0.342 mH
  on the phase axis (LCR line-axis min 0.347); yellow vs (green + blue shorted) 606 uH = 1.5 (Ld/4 + 3 Lq/4) -> Lq 0.425
  (#125 1 kHz 0.423): rotor on the phase A axis, consistent.
- So the motor's Ld does not depend on the rotor position (phase axis = line axis): the position hypothesis of 19:00 is
  rejected. The board's Ld +10 % (XXF 1 kHz 0.38) is on the board side, on the axis through phase A (sim pattern: an
  AC-only gain of phase A's sense ~-12 %). Next check: XXF with d on phase B or C.

## 2026-12-21 20:27: #110 XXF 1 kHz with d on the phase A, B, C axes (12 V, owner at the bench, go typed)
- esc1_zigzag build 50852733293, motor.electrical_angle written over SWD with the motor off before each run, XXF1000,1,1,
  ME0 after each. Note: static_vector --phase a leaves the open-loop angle at 4.712 rad = 4.5 x 60 deg, XXF rounds it to
  300 deg = the -B axis: all XXF runs of the day had d on -B, not A.
- th 0 (A): d comp R 0.205, Ld 0.391; q comp R 0.210, Lq 0.454 mH. th 120 (B): STOPPED (over-current trip during the d
  sine; rotor probably still swinging after the 120 deg move, 300 ms before the sine). th 240 (C): d R 0.120, Ld 0.392;
  q R 0.191, Lq 0.442. Earlier on -B: Ld 0.396-0.401, Lq 0.444.
- Ld ~0.39 on A, C and -B = +14 % over the LCR 0.342 (phase axis, 1 kHz): NOT a single phase's sense chain. Lq +4..+7 %.
  Raw: Vaio C:/Dev/notes/issue-110/xxf_axes_esc1_2026-12-21.txt.

## 2026-12-21 22:15: #124 Phoque2 first motor current, static vector on U vs AMC1301 module (12 V, owner at the bench)
- Motor 5065 DE-5000: DCR 0.06 Ω line-line all pairs (R 0.030 Ω/phase, 2-digit display), L 1 kHz line-line min 22.4 /
  max ~33 µH (Ld ~11, Lq ~16.5 µH per phase), 1 kHz ESR varies with rotor position (eddy losses).
- env phoque2_enc build 50896460743 (74553dc, EI<ms> serial current window), flashed by EB (no buttons). Rest currents
  EI1000 x3: ia -0.010, ib +0.006..+0.009, ic +0.002..+0.004 A; instantaneous max 0.19-0.20 A (noise). Vbus 12.12 V.
  AMC1301 zeros 1.642/1.646/1.643 V.
- static_vector.py --serial (--scope, d480993) --pole-pairs 7 --umax 0.4 (owner OK) --targets 0.5 1 --phase a:
  0.38 V: board ia/ib/ic +0.515/-0.271/-0.244, module CH1/2/3 -0.257/-0.268/+0.537 A; 0.40 V (1 A not reached):
  +0.697/-0.361/-0.336 vs -0.359/-0.363/+0.722. Board U = module CH3 (channel or wire order to check); signs agree;
  ia (= -ib-ic) / module 0.96-0.97 (module gain nominal). Dead-time knee: ~0.35 V before current flows (DEAD_ZONE
  0.02 x 12 V = 0.24 V + DRV8323 dead time). No fault, no cut.
- 22:19 same setup, --phase b --targets 0.5 (new go): 0.37 V: board U(-V-W)/V/W -0.520/+0.464/+0.056, module
  U(CH3)/V(CH2)/W(CH1) -0.236/+0.460/-0.224 A. Channel map U=CH3, V=CH2, W=CH1. V right within 1 %, W wrong (sign):
  W_read ≈ W + 0.41 (V - W), also consistent with the 1st run (V ≈ W there, so its 4 % did not validate the gain).
  Likely cause: ADC2 injected sequence V then W at 2.5 cycles sampling (lib default) does not settle. Next: env with
  SIMPLEFOC_STM32G4_INJ_SAMPLETIME 24.5 cycles (lib bench/g4-sampletime 479ff25), same two vectors. No closed loop or
  rotation until then (the overcurrent cut reads these values).
- 22:25 env phoque2_enc build 50901978575 (24.5-cycle injected sampling, lib 479ff25), new go, vectors U then V at
  0.38 V, board / module [A]: vector U: U +0.534/+0.538, V -0.270/-0.269, W -0.264/-0.258; vector V: U -0.285/-0.270,
  V +0.562/+0.540, W -0.277/-0.258. W now right: cause confirmed = 2.5-cycle sampling (59 ns at 42.5 MHz ADC clock;
  ESC1 ~235 ns, F103 >=107 ns). Signs OK on 3 phases; max gap 0.022 A (~scope step); gain within ~7 %, 0.5 A too low
  to conclude (needs > 0.4 V for 1-2 A).
- 22:30 gain at 1/1.5 A (vector U, 0.43/0.48 V), board/module [A]: U +1.033/+1.020, +1.569/+1.540; V -0.520/-0.514,
  -0.785/-0.769; W -0.514/-0.504, -0.783/-0.763 → board reads 1-3 % above the (uncalibrated) module.
- 22:36-22:43 build 50905153817 (232eb8a: encoder read on demand during blocking initFOC, NTC on PB12): temperature
  30.5 °C with NTC high side / 22k low side (other topology 96.9 °C = the shipped firmware's ~100 °C). EA (SimpleFOC
  alignment, ALIGN_VOLTAGE 0.45 V, ~1.5 A) failed twice "Failed to notice movement" (first run: encoder 8.1 / 0.026
  during initFOC; second: encoder read, only 3.6° seen). Hand turn: encoder followed 103°, 0 errors.
- 22:48 bell-follow test (tools/phoque_follow.py, 5ca4a4c; vectors U→V→U, 0.65 V max, owner OK): motion for 17.1°
  expected: 1.5 A -0.8/+0.9°, 2 A -0.1/0.0°, 2.5 A +16.4/-5.6°, 3 A (0.61 V) +8.7/-8.6°. Holding torque (cogging +
  friction of the mount) ~1.5 A worth (~0.045 N·m with Kt 0.030): alignment at 1.5 A is at the limit. At 3 A the bell
  stops ~4° short each way. Encoder turns with the field. Board reads 2-4 % above the module up to 3 A.

## 2026-12-21 23:10 - 2026-12-22 00:15: #124 Phoque2 2nd motor, first rotation, dead time, velocity PI, KV (12 V, owner at the bench, one go per test)
Scripts as run: `tools/phoque/` (serial COM7 at 115200, voice). Raw logs and angle CSV: `data/2026-12-21/phoque2/`.
Builds: 50916659442 (b5dc94b, POLE_PAIRS 14, wrong), then 50917734132 (778b211: 7 pole pairs, CURRENT_LIMIT 3 A, cut 4 A,
ALIGN_VOLTAGE = FOC_VOLTAGE_LIMIT = 0.6 V), not reflashed or restarted from 23:47 on. 30.4-30.7 °C, 0 encoder error, no
driver fault, no cut in all the runs below.
- **2nd motor** (same label, turns more easily; 0.06 Ω line-line on all pairs, L 22.5-34.5 µH): bell-follow test, vector U -> V /
  back: 0.5 A -0.2/0; 1 A -0.4/+0.2; 1.5 A -0.3/+0.2; 2 A -7.8/+7.8; 2.5 A -8.3/+8.3; 3 A -8.4/+8.4° (17.1 expected with
  7 pole pairs). Breaks away between 1.5 and 2 A. Two phases swapped against the 1st motor (encoder direction reversed).
- **Alignment** (`align.py`: `EA`, blocking, no protection runs): 23:43 with 14 pole pairs, done, 2.95 A max, zero 1.1904
  (not valid). 23:50 with 7: done, direction CCW, zero 3.7368, current sense align 1, 2.91 / 2.92 / 2.95 A max. Both
  times "PP check: fail - est. pp 7.98" (45.1° mechanical per electrical turn instead of 51.4: the bell lags).
- **Open loop turn** 23:54 (`openloop_turn.py`: `MC3 MT0 D0 M0 DB0.35`, `ME1`, `DB` ramp to 0.6, `M0.8` / `M-0.8`): commanded
  +361.0 / -362.6°, encoder -348.5 / +356.7° (~316 if 8): **7 pole pairs**. Peak 3.15 A.
- **First closed loop** 23:57 (`rotate.py`: `MC1` (foc_current), `XH1`, `ME1`, `M0`, `M2` 10 s, `M0`, `M-2` 10 s, `ME0`; PI P 0.5 I 10
  Tf 5 ms, D0): turns both ways, irregular. Its mean speeds (2.43 / -2.45) come from ~2 readings/s: not valid, see 00:05.
- **Dead time** 00:02 (`deadtime.py`: `DC2` = calibrateDeadtimeCompensation, blocking, rotor held at 0.6 V first, then `D0`):
  compensation **0.2492 V** (1.04 x Vbus x dead_zone 0.240; knee 0.332), min. threshold (measured) 2.62 A, so **R 0.095 Ω** per phase seen by the
  board (DE-5000: 0.030). Module max 2.81 A.
- **Without / with compensation** 00:05 (`rotate_cmp.py`: per run `D0` or `D0.249`, `XH1 M0 ME1 M2|M-2`, 8 s, `ME0`; angle polled
  with `MMG6`, ~580-1190/s, first 1.5 s dropped, speed over 20 ms):

  | 2 rad/s, P 0.5 I 10 | mean | sd [rad/s] | min / max | below 0.2 rad/s | peak [A] |
  |---|---|---|---|---|---|
  | D0 fwd / rev | +1.99 / -2.00 | 1.06 / 1.04 | -0.75..4.58 / -4.76..0.67 | 2 / 3 % | 1.78 / 1.63 |
  | D0.249 fwd / rev | +2.00 / -2.00 | 0.84 / 0.82 | 0.50..3.67 / -3.84..-0.55 | 0 / 0 % | 1.50 / 1.44 |

  Largest ripple 14 per mechanical turn (2 per electrical turn), ~1.0 -> 0.95 rad/s: not the dead time. 42 per turn 0.52-0.56 -> 0.38-0.43.
  Nothing at 1 per turn among the 8 largest. Cause of the 14 not proven: cogging with unequal stator teeth is the
  suspect; a gain error between phases would also give it (1-4 % measured, seems too small).
- **Velocity PI** 00:08 (`rotate_pi.py`: same with `D0.249` and `MVP` / `MVI`; then `D0 MVP0.5 MVI10`): sd fwd / rev P 0.5 I 10
  0.84 / 0.82, P 1 I 20 0.41 / 0.41, **P 2 I 40 0.20 / 0.20 rad/s**; peak 1.51 / 1.54 / 1.76 A; 14 per turn 0.95 -> 0.44 -> 0.20.
  Owner: P 2 I 40 smoother but noisier. P 1 I 20 kept for the KV run.
- **KV without the scope** 00:14 (`kv_run.py`: `MC1 D0.249 MVP1 MVI20 XH1 M0 ME1`, `M3 M5 M7 M9`, 5 s each, `ME0`, then negative;
  mean `MMG1` (Vq) and `MMG3` (Iq) over whole turns; fit Vq = U0 sign(w) + R Iq + psi we):

  | w [rad/s] | +3.00 | +5.01 | +7.01 | +9.02 | -3.01 | -5.01 | -7.01 | -9.01 |
  |---|---|---|---|---|---|---|---|---|
  | Vq [V] | .1225 | .1628 | .2070 | .2498 | -.1185 | -.1592 | -.2037 | -.2502 |
  | Iq [A] | .582 | .565 | .570 | .566 | -.567 | -.555 | -.572 | -.559 |

  psi 3.10 mWb ± 0.04 (fit only), **KV 254 rpm/V** (peak line-line; +: 257, -: 251; 255 with R 0.03), label 320: gap not
  explained, back-EMF on the scope still to do. U0 0.000 V with R 0.095: agrees with the dead-time run. **Friction Iq ~0.57 A**, flat
  from 3 to 9 rad/s. Peak 2.57 A.
- Left on the board: defaults (D0, P 0.5 I 10); compensation, gains and alignment are lost at each restart.

## 2026-12-22 08:00: #124 #110 R/L methods on a Phoque2-like motor (sim only) and the one-go session
- simfw `sim-sensorless` (bench.cpp of this commit, lib candas-agent/Arduino-FOC 479ff25, drivers b64e0c6) with the
  Phoque2 + motor 2 values: R 0.030 (LCR), Ld 11 / Lq 16.5 µH, KV 254, pp 7, 12 V, 25 kHz, dz 0.02, shunt 3 mΩ x 40,
  3 phases, tsw +0.25 µs (gives the board's static vector line: 0.546 V -> 2 A here, 0.61 V -> 3 A on the board),
  noise 7 mA, adc_read_us 7.
- `XXC2,0.6`: R 0.0352 (+17 %: duty steps 3.5 mV ~ R x 0.12 A, 8 points over 2-4 counts), drop 0.475 V; L not
  measured (inf: motor too fast, half 80 µs). `XXF<f>,<A>,<Ib>`: 1 kHz 0.05 V 1.5 A Ld 11.2 / Lq 15.7 µH (+2 / -5 %),
  same at 500 Hz seed 1; Ib 1 A Ld +25 % / Lq -13 %; 500 Hz seed 2, 2 kHz, Ib 2 A: STOPPED (trip). -> On this motor the
  #110 routines are not reliable enough to set limits: the session uses the LCR R (0.030) and the measured flux
  (3.10 mWb) to compute its voltages; the library dead-time routine's 0.095 Ω is not a motor value.
- Session tool (`tools/phoque/session.py --steps full`): designer firmwares then bench firmware, 3 flashes, one go;
  plan from `tools/phoque/motor2.json`: alignment 0.60 V (~2.5 A on the measured vector line, ceiling 0.60 V = 3 A),
  closed loop 0.55 V (9 rad/s at 3 A), designer vectors 0.45 V (~1 A), safety net +0.05 V up to 0.70 V (closed loop
  only). Bench firmware `EM<foc>,<align>` (ceiling PHOQUE_SESSION_MAX_V 1.0), designer firmware `L<v>` (ceiling 1.0).
  Rehearsal on `mock_board.py`: full sequence parses end to end; MOCK_LACK=foc -> 0.60 V and the step passes,
  MOCK_LACK=align -> stops (ceiling). Nothing run on the board.
- 22/12 10h45 (owner: short session before 10 days away, collect data for the simulator): `cogging` step added (1 rad/s,
  one turn each way, iq vs mechanical angle in 360 bins: cogging = mean, friction = half difference, 14/turn line;
  `<log>.cogging_profile.csv`); `--steps full` reordered (bench measurements first, designer firmwares after, back to
  phoque2_enc, `bemf` with `--drill`); `--prepare-voice`. Mock rehearsal with a 0.1 A 14/turn ripple: found 0.100 A at
  14/turn. Encoder calibration: no independent angle reference on this bench (bell inertia too small for a coast
  reference: ~0.06 s from 8 rad/s); the raw logs are kept for offline checks. Firmware unchanged (build 51005374761).
- 22/12 15h10 (owner asked: was the session code simulated?): until now only the tool against `mock_board.py`. Now the
  bench firmware on the motor model (`test_native/benchfw/phoque2_session_sim.py`, simfw sim-encoder, lib 479ff25,
  Phoque2 + motor 2: R 0.030, Ld 11 / Lq 16.5 µH, KV 254, pp 7, 12 V, 25 kHz, 3 shunts 3 mΩ x 40, encoder 4096,
  cogging 0.005 N.m 14/turn, J 1.5e-4, tc 0.019; MLU 0.55, MLC 3, DC2): rotation ±2, KV ±3..9, 2 A step + coast, ±1 rad/s,
  tuned PI. 5 variants (base, KV 320, J 5e-5, J 5e-4, tc 0.04 + cog 0.01): **no cut**, true phase peak ≤ 2.97 A,
  |uq| ≤ 0.29 V in closed loop (limit 0.55), speed overshoot ≤ 11.5 rad/s at the 9 rad/s step (overspeed cut 15).
  Torque step: 30 ms fixed in the sim (the board's EJ stops at 8 rad/s) reached 21 rad/s with J 5e-5.
  Tuned PI (P 0.29, I 4.6 from J 1.5e-4, bandwidth capped by the velocity filter 1/(3 Tf)) gives MORE speed ripple than
  P1/I20 (sd 0.42 vs 0.11 rad/s with cogging): `verify` will likely show it; not a safety issue.
  First run had false overcurrent cuts: simulated-board default adc_off_shift 0.2 V (R_ds_on boards) read +1.67 A on all
  three shunt phases at enable; Phoque2 has shunts -> adc_off_shift=0. DC2 in the sim 0.357 V vs board 0.249 (dead time
  model not fitted to this board).

## 2026-12-23 08:21-08:24: #124 Phoque2 motor 2, KV on the scope (motor unplugged, turned by the owner's drill)
- Scope 169.254.58.172 (DS1104Z), CH1 only, x10 probe (the one from CH4), 2 V/div, 10 ms/div, 250 kSa/s, 30000 points (4 channels
  shown). `tools/phoque/kv_scope.py 1 <name> 10` = 3 x `bemf_capture.py --auto`, then `bemf_coast.py --wiring line --pp 7
  --cal-vdiv 2`. CH1 calibration made with another probe: about +-1 %. Rest level 0.000 V.
- Probe ground on BLACK, KV in rpm/V (peak line-line), ~1600 rpm (184-189 Hz el.), 22 windows per capture:

  | tip | capture 1 | 2 | 3 | mean | h5 | h7 |
  |---|---|---|---|---|---|---|
  | red | 294.95 | 295.14 | 294.99 | 295.0 | 2.1 % | 0.3 % |
  | yellow | 293.88 | 293.91 | 293.67 | 293.8 | 2.1 % | 0.4 % |

- **KV 294 rpm/V, psi 2.67 mWb** (label 320). Pairs within 0.4 %. The firmware method of 22/12 (254, psi 3.10 mWb, same KV
  definition) is 14 % low on the KV: cause not known, its Vq was only 0.12-0.25 V. To do: repeat it at higher speed (go needed).
- First attempt: 0 points read, single shot reported STOP (probably before the scope was armed); redone with `--auto`, then
  fixed in `bemf_capture.py` (6b93cb0, not tried on the scope yet). Captures: `data/2026-12-23/phoque2_kv/`.

## 2026-12-23 08:28-08:33: #124 Phoque2 motor 2, USB-only flash, first run of session.py (12 V, owner at the bench, typed go)
- USB only (12 V off, Vbus read 3.1 V): `EB` + dfu_cycle.py flash of `phoque2_enc` (build 51005374761, 4db1d68) OK without buttons, encoder
  followed 128.8 deg by hand with 0 error, 30.5 C, DRV8323 fault 1 (no 12 V: expected).
- Session (go 08:31): flash, status, align OK (0.60 V, zero 3.838, CCW, est. pp 8.19). `rotate +` turned, then the tool stopped, `ME0`:
  the board log arrived cut at row ~421 of 800 (no `EL_END` in 30 s). Same log read again: complete in 0.07 s, 10 more reads with
  the tool's timing complete too: cause not reproduced. No protection tripped.
- The log read afterwards: 2 rad/s P1/I20 at 0.55 V limit, mean speed 1.93-2.03 rad/s per second, iq mean ~0.6 A (-1.4..+2.4).
- Second fault found in session.py: raw encoder positions, reversed against the motor (direction -1) -> the next step `kv` would
  have given a negative KV and stopped. Fixed: direction from EA / EZ, dump asked again (up to 4 times), wrong-way check in `ripple`.
  Mock board: reversed encoder + one dump in three cut; full sequence passes, the old tool stops at `kv` on it.

## 2026-12-23 08:43-08:51: #124 Phoque2 motor 2, full session.py sequence (12 V, owner at the bench, typed go), all steps passed
- Build 51005374761 (4db1d68), session.py 9966256, `--steps full` with `align` instead of `zero`; align 0.60, foc 0.55, vectors 0.45 V, no voltage
  raise, no protection. One board log cut again (`rotate +`), read at the second try. Files: `data/2026-12-23/phoque2_session2/`. One run of each.
- align: CCW, zero 3.755 (3.838 at 08:32, 3.737 on 21/12), est. pp 8.11 (7 proved on 21/12). Peaks <= 2.4 A in closed loop.
- 2 rad/s, P1/I20, compensation 0: speed sd 0.59 / 0.60 rad/s. Tuned P 0.364 / I 5.72: sd 1.36 / 1.30, **worse; keep P1/I20**.
- **KV from the board, compensation 0: not valid.** Tool fit KV 220 with R -0.34 Ohm (R and U0 not separable: Iq hardly changes). With R fixed 0.095:
  KV 226. With the scope psi 2.675 mWb and R 0.095, Uq - psi we - R Iq = 0.20..0.26 V on the 8 plateaus, i.e. about the 0.248 V
  dead time (compensation off): compatible with the scope value, which is kept (294). To do: `kv` after `deadtime`, faster.
- **Inertia not valid** (J 2.18e-4, relative residual 0.81, Kt from the wrong KV): the drive covers 19 deg, less than one cogging period (25.7 deg), and
  the coast ends trapped and swinging in the cogging (6-7 deg). Needs several turns.
- Cogging at 1 rad/s: 14/turn 0.47 A, 28/turn 0.32 A, 12/turn 0.12 A, 2.3 A pp, friction 0.52 A (the mN.m printed by the tool use the wrong Kt).
- Dead time `DC2` 0.2478 V (0.2492 on 21/12). From the dividers 0.286 V, but their calibration residual is 40-46 mV rms: not a contradiction.
- Current noise, our firmware (24.5 cycles), sd: V 14.8, W 20.5 mA transistors off; 14.5 / 18.8 mA at 50 % PWM. Start-up offsets V -15.9, W -3.0 mV.
- **Designer's current sense, unchanged class (no motor object):**

  | | 6.5 cycles (his) | 24.5 cycles |
  |---|---|---|
  | offsets U V W [mV from 1.65 V] | -50.0 -13.5 -19.4 | +1.2 -15.8 -2.7 |
  | sd U V W, transistors off [mA] | 16.0 21.0 19.5 | 16.5 14.5 19.9 |
  | sd U V W, 50 % PWM [mA] | 18.7 20.8 20.2 | 17.5 14.4 19.6 |
  | vector V 0.45 V: I U V W [A] | -0.631 +1.277 -0.478 | -0.649 +1.292 -0.668 |
  | same: W / (-IV/2), sum | **0.749**, +168 mA | 1.033, -24 mA |
  | vectors U and W: worst ratio error | 2.8 % | 2.1 % |
  | temperature, his table | 119 C | 104 C |

  W, sampled right after V on ADC2, keeps part of V at 6.5 cycles; 24.5 cycles fix it. His temperature reads 104-119 C on a board our firmware
  gives at 30.5 C (NTC to 3.3 V): his 100 C cut would trip cold. The same formula gives 17-26 C on his raw values: his ADC reading of
  the NTC differs too (sampling time suspected). Vbus 11.99 V (factor 23) against 12.62 V (24.2): no multimeter reading, not decided.
- Left on the board: `phoque2_enc`, motor disabled, rest currents < 10 mA; alignment, compensation and gains lost by the last flash.

## 2026-12-23 08:54: #124 Phoque2 bus voltage against the multimeter
- Multimeter (owner) 12.05 V. Designer's firmware with his factor 23: 11.99 V (-0.5 %), **right**. Bench firmware with its factor 24.2: 12.12 V at
  start-up (+0.6 %), right too. The 12.62 V printed by `dstatus` applies the bench factor to his ADC reading: not a valid number, to remove.
- So the two firmwares read the same pin ~4 % apart (0.521 against 0.501 V): real supply of the ADC taken into account by one only, or sampling
  time; not checked. If it is the ADC supply, our current gain is concerned too.

## 2026-12-23 09:02-09:06: #124 Phoque2 motor 2, KV to 30 rad/s and inertia (12 V, owner at the bench, typed go), all steps passed
- Build 51281574733 (174a391), `phoque2_enc_fast` (VELOCITY_LIMIT 30, overspeed 40), `session.py --vlim 30 --speeds 10,20,30 --hold 5 --ej-amps 1.5
  --ej-vmax 25 --ej-period 800 --ej-ms 1000 --steps flash:phoque2_enc_fast,status,zero,deadtime,kv,inertia,flash:phoque2_enc`. foc limit 0.95 V, not
  raised. One board log cut twice in a row, read at the third try. Data: `data/2026-12-23/phoque2_session3/`.
- `DC2`: 0.2515 V (0.2492, 0.2478 before), on for the KV.
- KV from the board: tool fit 335 (psi 2.352 mWb, U0 +0.089 V), **not valid**: the voltage error is not constant with the speed. "Error" = Uq - psi we -
  R Iq with the scope psi 2.675 mWb and R 0.030; KV from each single point:

  | w [rad/s] | +10 | +20 | +30 | -10 | -20 | -30 |
  |---|---|---|---|---|---|---|
  | Uq [V] | .2674 | .4372 | .5888 | -.2669 | -.4440 | -.6063 |
  | Iq mean [A] | .563 | .591 | .603 | -.547 | -.566 | -.579 |
  | Iq sd [A] | .57 | .46 | .15 | .56 | .45 | .20 |
  | error [mV] | +63 | +45 | +9 | -63 | -52 | -27 |
  | KV, R 0.030 | 220 | 263 | **290** | 220 | 258 | **281** |

  At 30 rad/s the board gives 281-290 (300-311 with R 0.095): around the scope value 294, which stays the reference. The error falls with the Iq
  ripple: dead-time compensation imperfect while the current swings (hypothesis, not tested).
- **Inertia**: 12 runs of 1.5 A to 25-28 rad/s then coast (~100 deg each part, ~4 cogging periods). Tool fit J 8.76e-5 kg.m2, Tc 0.0161 N.m, residual 0.35.
  Separate momentum balance (`check_kv_inertia.py`): **J 8.2e-5 +- 0.3e-5 (sd of the 12 runs), Tc 0.0162 +- 0.0009 N.m = 0.58 A**, same as the
  steady Iq. J good to ~10 %; both use Kt 0.0281 from the scope KV. Replaces 2.18e-4 of 08:46.
- Board back on `phoque2_enc`, motor disabled, 30.5 C, no fault.

## 2026-12-23 09:20-09:21: #124 Phoque2 currents against the AMC1301 module, 3 phases, 1 and 2 A (12 V, owner at the bench, typed go)
- `phoque2_enc` (build 51281574733), 24.5-cycle sampling. `static_vector.py --serial --port COM7 --pole-pairs 7 --umax 0.55 --u-start 0.30 --imax 2.6
  --targets 1 2 --hold 4 --off 1.5 --phase a|b|c --scope 169.254.58.172`. Module U = CH3, V = CH2, W = CH1 (scope CH1 back to x1), gain nominal 0.41 V/A.
  0.43 V for 1 A, 0.52-0.53 V for 2 A. No fault, no cut. Log: `data/2026-12-23/phoque2_module/`.

  | vector | target | board U / V / W [A] | module U / V / W [A] |
  |---|---|---|---|
  | U | 1 | +1.014 / -0.512 / -0.502 | +0.966 / -0.505 / -0.493 |
  | U | 2 | +2.084 / -1.053 / -1.031 | +1.978 / -1.021 / -1.006 |
  | V | 1 | -0.523 / +1.051 / -0.528 | -0.496 / +1.011 / -0.502 |
  | V | 2 | -1.007 / +2.028 / -1.021 | -0.956 / +1.968 / -0.980 |
  | W | 1 | -0.516 / -0.519 / +1.035 | -0.476 / -0.503 / +1.003 |
  | W | 2 | -0.999 / -1.010 / +2.009 | -0.930 / -0.991 / +1.962 |

- Fit board / module: V 1.030, W 1.028, U 1.057 (se 0.002-0.004), offsets <= 6 mA, residuals <= 10 mA. Signs right, no V left in W.
- U is computed on the board (-V-W); the module currents do not add up to 0 (-49..+41 mA, sign of U): module CH3 reads ~3 % low against CH1 / CH2. CH3 is also
  the noisy channel (20 mV sd against 5, motor off).
- Remaining ~3 % between board and module: module not calibrated, scope up to ~1 % low; the ~4 % Vbus gap (ADC supply?) has the same sign, not proved.
  To decide: multimeter in series with one phase.

## 2026-12-23 09:27: #124 Phoque2 phase resistance from the dividers, stopped by the overcurrent cut (12 V, owner at the bench, typed go)
- Motor rewired just before, straight to the board (AMC1301 module removed). `session.py --steps status,phasecal,rdiv`: phasecal OK (fit rms 30-43 mV), then at the
  direct jump to 0.45 V the board cut: `MOTOR DISABLED: overcurrent` (> 4 A on 11 loops running), DRV8323 no fault, 0 A after. Bell moved 0.2 deg only.
- 0.45 V gave ~1.25-1.45 A before (designer vectors 08:49, `deadtime_div` 08:48). First suspect: the new wiring
  (two motor wires touching), to be checked by the owner. No current value recorded at the cut.
- Owner, 09:29: the 08:43 session went THROUGH the module. So the vector line U = 0.33 + 0.091 I and those currents include it: without it less resistance, more
  current at the same voltage, enough to explain the cut without a short (to be confirmed by `rdiv`). **Alignment and `DC2` (0.60 V hold, no cut) must not be run
  without the module** until the line is measured again: `session.py` refuses them (`--wiring direct`, default).
- `rdiv` now ramps from 0.20 V by 0.01 V, reads the current at each step, points at 1 / 1.5 / 2 A, tool stop 2.5 A, ceiling 0.58 V, and stops if the current
  is far too high for the voltage. Mock only so far.

## 2026-12-23 09:33: #124 Phoque2 + motor 2 phase resistance without the AMC1301 module (12 V, owner at the bench, typed go)
- Owner checked the wires (no contact). `session.py --wiring direct --steps status,phasecal,rdiv`, ramp from 0.20 V. No cut, no fault. Vector between V and W (U ~0 A):

  | amplitude [V] | I U / V / W [A] | V - mean U / V / W [mV] |
  |---|---|---|
  | 0.34 | +0.04 / +1.29 / -1.32 | -9 / +54 / -45 |
  | 0.35 | +0.04 / +1.51 / -1.55 | -18 / +62 / -45 |
  | 0.37 | +0.05 / +2.11 / -2.16 | +20 / +53 / -73 |

- **Commanded voltage against current** (phase voltage 0.866 x amplitude): **R 0.031 Ohm per phase**, dead time 0.253 V per phase. 3 points only; LCR 0.030, `DC2` 0.248-0.252: agree.
- From the phase dividers: 0.017 +- 0.013 Ohm, too noisy (13-15 mV per point for ~65 mV of signal).
- So the 0.091-0.095 Ohm of all runs since 21/12 = motor + ~0.06 Ohm of AMC1301 module and its wires. The cut of 09:27 is explained: 0.45 V on this axis
  = 0.39 V per phase, minus 0.253, over 0.031 -> ~4.4 A. No short.
- `motor2.json` has the line without the module (`direct`: u0 0.337 V on a phase axis, 0.031 Ohm): alignment voltage 0.40 V (~2.0 A) instead of 0.60.

## 2026-12-23 09:39: #124 Phoque2 + motor 2 full session without the AMC1301 module (12 V, owner at the bench, typed go)
- `session.py --wiring direct`, fast bench firmware then the designer's code (6.5 and 24.5 cycles), voltages 0.38 / 0.95 / 0.38 V, no `align` (stored zero
  3.7368 used). All steps passed, no cut, no fault, 30.5 C, motor disabled at the end. Data: `data/2026-12-23/phoque2_session4/`.

  | | with the module (08:43, 09:02) | without (09:39) |
  |---|---|---|
  | dead time `DC2` [V] | 0.2478, 0.2515 | 0.2487 |
  | speed sd at 2 rad/s, P1/I20 [rad/s] | 0.60 (normal firmware) | 0.40 (fast firmware) |
  | speed sd, computed PI [rad/s] | 1.33 | 1.71 |
  | cogging 14 / 28 per turn [A] | 0.469 / 0.315 | 0.490 / 0.337 |
  | J, momentum balance on the `EJ` logs [kg.m2] | 8.2e-5 | 8.26e-5 (sd 0.08e-5, 12 runs) |
  | friction [A] | 0.58 | 0.59 |
  | noise V / W, transistors off [mA sd] | 14.8 / 20.5 | 18.0 / 21.5 |

- The rotate comparison mixes two changes (module and firmware): not a gain of the wiring alone.
- Board KV, one plateau at a time: 266 / 295 / 309 (+), 265 / 289 / 300 (-) at 10 / 20 / 30 rad/s; scope 294. Still drifts with speed without the module:
  the series resistance was not the cause. The scope value stays the reference. The tool's inertia fit (1.015e-4) is not used (residual 0.50).
- Dividers: gains moved 1.0 to 1.6 % between 09:33 and 09:44 with nothing changed: this calibration does not repeat well enough for a resistance of 30 mOhm.
- **Designer's code at 0.38 V gave 1.93 to 2.21 A (peak 2.39), not the ~1.3 A computed before the go**: below the 3 A limit and the 4 A cut. The line from `rdiv`
  (vector between two phases, our firmware) underestimates on a phase axis with his code. The hold of `DC2` uses the same 0.38 V and its current is not recorded: may also
  have been ~2 A. Without the module, do not go above 0.38 V on a fixed vector.
- Designer's code, vector V, 6.5 cycles: sum of the three currents +168 mA again (+168 with the module at 1.28 A, now at 2.16 A), W 12 % low; 24.5 cycles: 0 mA, W +4 %.
  Repeatable, but **the error did not grow with the current**: "W keeps part of the V sample" (a proportional error) does not explain it. Cause open.
- His temperature: 119 / 118 C for 30.5 C with our firmware.

## 2026-12-23 10:10: #124 Phoque2 + motor 2 at 24 V, stopped before any motor current (owner at the bench, typed go)
- Env `phoque2_enc_24v` (build 51291703213), `session.py --vbus 24 --steps full`, supply 24 V limited to 1 A, motor straight on the board. Bus read 24.06 V at start-up.
- A first start (10:07) was stopped by hand when the ramp began: the owner said the supply had still been at 12 V at the time of the go.
- Second start (10:10): status, vbus, zero OK; `hold` (new step, 0.01 V ramp on phase U): **0.02 A at 0.72 V, its maximum; > 2 A expected**. Tool stop, motor disabled.
  No overcurrent, no driver fault, 30.5 C, encoder still at 0. Nothing measured at 24 V.
- Cause open: phase U not connected (this vector gives 0 A everywhere if U is open), or a fault of the new step (never run on the board before). Next: bell turned by hand,
  motor disabled, back-EMF of the three phases. The step now logs the commanded phase voltages.
- 10:15, bell turned by hand (3.3 to 4.0 rad/s, motor disabled, dividers): flux x sqrt3 UV 4.76, VW 4.66, WU 4.62 mWb: **the three wires are connected** and the KV from
  the board's own dividers is ~291 (scope 294). So phase U is not open. The coordinator's virtual bench replays the step at 24 V with 2.7 A at 0.72 V.
  Left: a half bridge that does not put out the commanded voltage at 24 V, or a dead-time threshold well above twice the 12 V one. `hold` now also logs the measured phase voltages.
- 10:17, new go (ramp up to 0.80 V): stopped at `phasecal`, before any motor current. **The three outputs work at 24 V**: duty 0.1 to 0.9 read 2.4 to 21.6 V on the 3 phases,
  fit rms 120 / 37 / 144 mV. The 100 mV limit of the tool was set at 12 V; the log samples a square wave twice as high at 24 V. Limit now scaled with the bus, 5 logs averaged.
  Left: a dead-time threshold more than twice the 12 V one (above 0.72 V on phase U). To be tested: ramp ceiling 0.90 V.
- **Correction (coordinator's remark)**: "the three outputs work at 24 V" is not proven. With the motor connected, 0.03 Ohm links the phases: at equal duty a dead output follows the
  two others. At most two outputs could be told good. An output that does not drive at 24 V stays possible, next to a dead-time threshold above 0.72 V. `hold` tries the 4 axes to
  tell them apart (one run per axis, so that the 30 s run timeout does not end the test).

## 2026-12-23 11:45: #124 one Phoque2 firmware for every supply voltage, full session replayed on the PC model at 12 and 24 V (no hardware)
- Owner's request (10:25): no 12 / 24 V written in the firmware or the tool. Firmware `phoque2_enc_fast` (5a6946d, cloud build 51300501668 OK):
  the bus read at start-up is the supply value (`BENCH_SUPPLY_FROM_VBUS`, 9-30 V, outside = motor refused until restart), session ceiling 1.0 V up to
  18 V, 1.5 V above. `phoque2_enc_24v` removed. `session.py --vbus <V>`: ramp, dead-time and fixed-vector voltages computed from motor2.json and that value.
- The **real board firmware** (board_phoque2.cpp: EM/EJ/EL/EW/EC/EZ, DRV8323 and SC60228 stubs) now builds on the PC against the motor model
  (`build.sh ... phoque2`, `session.py --sim phoque2_enc_fast --sim-vbus V`). `--steps final` passes all 18 steps at 12 and 24 V, no cut:

  | | 12 V | 24 V |
  |---|---|---|
  | hold (1.5 A on phase U) [V] | 0.38 | 0.67 |
  | dead time DC2 [V] | 0.247 | 0.465 |
  | L from voltage steps [uH] | 11.8 / 12.8 | 11.7 / 12.6 |
  | current loop 0-1.5 A [us] | 830 | 830 |
  | rotate 2 rad/s sd | 0.30 | 0.29 |
  | J [kg.m2] / friction [A] | 7.8e-5 / 0.59 | 8.1e-5 / 0.58 |
  | cogging 14/turn [A] | 0.50 | 0.50 |
  | dead time from dividers [V] | 0.217 | 0.437 |
  | peak current [A] | 1.42 | 1.74 |

- Model vs board session4 (12 V, 09:40): Uq per rad/s 11 % lower on the board and offset higher (0.060 vs 0.026 V); speed ripple at 2 rad/s 0.40 vs 0.30;
  board has a 28/turn cogging line (0.34 A) the model lacks; board passes 0.09 A at 0.20 V below the dead-time knee, the model ~0. Model cogging set to
  the board's 0.49 A line. The 24 V session measures these again (hold, vstep, cstep and deadtime_div are new on the board).
- Not checkable on the PC: why the board gave 0.02 A at 0.72 V on 23/12 10:10 (model gives 1.5 A at 0.67 V). The session now tries the 4 axes and says
  whether it is the dead-time threshold (no axis) or one output (some axes).

## 2026-12-23 12:15: #124 Phoque2 PC model refitted on session4 (12 V), checked on measurements left out of the fit
- Fitted: dead-time shape on `deadtime_div` (tsw -0.07 us / coss 0 -> -0.03 us / 2 nF: currents at 0.20-0.37 V rms error 0.30 -> 0.07 A,
  the board's current below the knee now there) and the cogging profile (14/turn 0.49 A, 28/turn 0.34 A, 12/turn 0.12 A, relative phases;
  plant: two more cogging lines, Arduino-FOC-sim 006c6b2, default 0).
- Left out of the fit, `--steps final` at 12 V on the real firmware:

  | | board session4 | model before | model after |
  |---|---|---|---|
  | rotate 2 rad/s, speed sd | 0.40 | 0.30 | **0.39** |
  | cogging pp / 14 / 28 per turn [A] | 1.88 / 0.49 / 0.34 | 1.15 / 0.50 / - | 1.86 / 0.51 / 0.35 |
  | DC2 dead time [V] | 0.249 | 0.247 | 0.249 |
  | verify (tuned PI) sd | 1.71 (P .227 I 3.56) | 1.72 (P .175) | 1.93 (P .197 I 3.10) |
  | Uq at 10 / 20 / 30 rad/s [V] | 0.2245 / 0.3916 / 0.5536 | 0.211 / 0.397 / 0.582 | 0.212 / 0.409 / 0.590 |
  | J [kg.m2] | 8.3e-5 (09:05 runs) | 7.8e-5 | 8.8e-5 |

- Uq versus speed is NOT explained by the dead-time shape (board: slope 13 % lower, +0.035 V at zero speed). A zero-angle error of 0.3 rad el.
  in the model (MSE) gives 0.204 / 0.389 / 0.561 V: half of the slope gap, not the offset. Next session: log Ud on the kv plateaus (an angle
  error shows as Ud proportional to speed) and compare the stored zero with an alignment.

## 2026-12-23 10:47: #124 Phoque2 on the single firmware (USB only, supply off, motor disabled)
- Flashed `phoque2_enc_fast`, build 51300501668 (5a6946d). Start-up as expected without the supply: Vbus 3.36 V, "out of the supply range, the motor is refused until a restart
  with the supply on", supply value 12.00 (default), DRV8323 undervoltage. 0 A, encoder still. `dbg.magic` not checked: no SWD on this board.
- Before a session: set the supply first, then let `session.py` reflash (restart, bus read again). Changing the supply after the start-up would scale every voltage wrongly.
- Cogging profile, repeatability: session 2 (08:46, module) against session 4 (09:43, direct): same shape, correlation 0.97, once shifted by 181 deg: `enc_pos` starts at 0 at each
  restart. 14 / 28 / 12 per turn: 0.469 / 0.315 / 0.117 against 0.490 / 0.337 / 0.117 A. `cogging` now also records the absolute shaft angle, to tie the profile to the electrical angle.

## 2026-12-23 12:40: #124 Ud on the KV plateaus (EK), full session on the refitted model
- Firmware EK<period>: board log with Ud in place of the target; the kv step prints the Ud slope and the zero-angle error. Model with the
  zero moved by MSE 0 / +0.3 / -0.3 rad el.: +0.2 / +17.0 / -17.8 deg read. Build 51304584595 (phoque2_enc_fast, phoque2_enc), 483e7aa.
- `--steps final` on the refitted model passes at 12 and 24 V (rotate sd 0.39 / 0.40, cogging 1.86 / 1.85 A pp, Ud error +0.2 / -0.7 deg).
- With the soft dead-time knee the voltage-step L is biased on the rising step (12 V: up 7.9 uH / 53 mOhm, down 12.9 uH / 35 mOhm; 24 V: 9.5 / 10.8):
  read L on the falling step. Current-loop step 0-1.5 A: 971 us at 12 V, 1434 us at 24 V (model before the refit: 830).
- Lq from `cstep` (iq / uq / speed at ~94 us, calculation only, synthetic data, 5 draws each): not usable. True 16.5 uH reads 8.6 / 1.8 / 32.7 uH with 0 / 20 / 50 mV of residual dead
  time. The model keeps the LCR values of 21/12 (Ld ~11, Lq ~16.5 uH); `vstep` checks Ld only (rotor held on the vector).
- Correction: the firmware build of 483e7aa is run **51304584595**; 51304586645 is the PC simulation run and holds no board firmware (the rehearsal on the mock did not see it).
  `session.py` now refuses to start, rehearsals included, when a firmware of its list is missing.

## 2026-12-23 12:20: #124 two more measurement methods for the last session (PC model, no hardware)
- `kvrun`: applied phase voltage while turning (dividers, fitted at the electrical angle) against the commanded |Udq|, at
  10 / 20 / 30 rad/s each way: KV from the applied voltage and the inverter error in rotation. Model: 292 (12 V), 293 (24 V)
  at 30 rad/s for 294; the 10 rad/s plateaus scatter (+-10 %, divider steps of 17 mV on 0.2 V).
- `qstep`: Lq from a 2.9 deg el. angle jump of the held voltage vector (EN50 log). Model (Lq 16.5): 12.7 / 13.2 uH, 20 % low:
  board and model are compared through the same step. vstep Ld (falling step) 13.2 / 12.0 for 11.
- PC model dividers now read the plant node voltage averaged per PWM period (Arduino-FOC-sim 7ac831e): deadtime_div 12 V
  0.261 V (board session4 0.267; before 0.217).
- `--steps final` (now with qstep and kvrun) passes at 12 and 24 V on the model, peak 1.64 / 1.80 A, ~3.5 min each; mock passes.
  Firmware unchanged since build 51304584595 (483e7aa).

## 2026-12-23 12:20: #124 final session rehearsed on the simulated board (no hardware)
- 20 steps (qstep and kvrun included, b824140), build 51304584595: pass at 12 and 24 V. Six faults (one output dead, all outputs dead, current x6 at 12 and 24 V, wrong supply both ways)
  stop at `hold` or `vbus`, motor disabled.
- Fixed before the bench: a log read cut short over USB (seen 6 times on 23/12) was waited for 4 s; with the motor on (`kvrun`, `deadtime_div`) that is longer than the 2 s heartbeat, so the
  board switched the motor off and the session stopped. Reproduced (the simulated board now has the heartbeat), now asked again after 1.2 s: passes with one read in three cut.
- `session_check.py` knows qstep and kvrun.

## 2026-12-23 13:00: #124 24 V session revised (owner: understand 24 V, no fallback to 12 V), rehearsed on the simulated board (no hardware)
- Version aae6566 + this commit, build 51322793765 (7f8d9e0): `outputs` (each half bridge alone, no motor current) and a second hold ramp up to 1.21 V. 24 V then 12 V in one go,
  12 V only when 24 V went to its end. Pass; six faults stop with the motor disabled; threshold at 1.05 V: second ramp, session to its end.
- `deadtime_div` is skipped after a second ramp: the PC model reached the 4 A cut there; a step known to trip is not run. `MOCK_U0` sets the simulated threshold.
- The `hold` step never ran on the board at 12 V: a fault of the step itself is not excluded for the 24 V stop of 10:10. 0.72 V at 24 V is the duty of 0.36 V at 12 V (~1.4 A).

### 2026-12-23 13:12 - Phoque2, final sequence at 24 V, stopped at `hold`: negative open-loop angle (#124)
- env phoque2_enc_fast, build 51322793765 (7f8d9e0), tool 2d2a5ff, bus 24.05 V. Raw data: data/2026-12-23/final_1412.
- `phasecal` and `outputs` OK: each half bridge alone follows its duty (slopes 0.99-1.00), no driver fault.
- `hold`: no current on the 4 axes up to 1.21 V. The commanded phase voltages were 12.0244 V on U, V and W at every step.
- Shaft angle at the start: -4.332 rad (MMG6, open loop); voltage limit, torque and motion modes read back correct, Vq 1.210 V.
- Cause from the code: in open loop `_electricalAngle()` is not normalized (Arduino-FOC 479ff25, FOCMotor.cpp:610) and `_sin()`
  converts the angle to unsigned int. On the Cortex-M4 a negative float gives 0, so sin = cos = 0 and no phase voltage; on a PC
  it wraps, so the PC model passed. Same symptom at 10:11. The 12 V `deadtime_div` that worked was probably at a positive angle (not logged).
  Known bug: Candas1/simplefoc-work#9, docs/pitfalls.md; fix simplefoc/Arduino-FOC#524. Confirmed by the 13:48 run below.
- Tool fix: open-loop angle brought to a positive equivalent at 0 V before any voltage (hold, vstep, qstep, deadtime_div, rdiv), and
  a stop when the 3 commanded voltages are equal. Simulated board with this fault: the old tool stops as on the bench, the new one completes.

### 2026-12-23 13:46 to 14:46 - Phoque2, final session at 24 V and 12 V (#124)
Build 51322793765, motor 2, wires straight to the board. Data: data/2026-12-23/final_1346, final_1428 (24 V), final_1438 (12 V);
`*.serial.txt.gz` = every exchange with the board. Tool commits 7f6e360, 4c4b763, d0aef6a.

| | 24 V 13:46 | 24 V 14:28 | 12 V 14:38 |
|---|---|---|---|
| hold, phase U | 0.68 V, 1.42 A | 0.68 V, 1.44 A | 0.39 V, 1.33 A |
| dead time DC2 [V] | 0.4590 | 0.4594 | 0.2493 |
| dead time, dividers [V] | - | ~0.56 (0.51-0.64) | 0.219 |
| vstep L up / down [uH] | 12.5 (scattered) / 10.2 | 9.5 / 8.9 | 9.2 / 9.6 |
| qstep Lq [uH] | 15.4 | 16.2 | 15.0 |
| cstep time constant [us] | 1181 | 1135 | 1050 |
| KV at 30 rad/s | 296 | 297 | 300 |
| Ud slope -> zero error [deg el.] | 19.7 | 20.0 | 18.0 |
| J (raw) [kg.m2] / friction [A] | - | 9.57e-5 / 0.57 | 9.14e-5 / 0.57 |
| cogging 14 / 28 / 12 per turn [A] | - | 0.491 / 0.339 / 0.134 | 0.483 / 0.338 / 0.130 |
| speed sd at 2 rad/s, P1/I20 | 0.40 | 0.40 | 0.40 |

- 24 V hold agrees with the PC model (0.68 V): the earlier 24 V stop was the negative open-loop angle, not the board.
- 13:51 overcurrent cut in `kvrun`: ED was asked while turning; elDump() blocks the loop ~0.1 s, the vector stays still while the rotor
  turns ~6 rad el. Step removed from the sequence: a divider sample is 0 or 24 V, +-0.4 V on the fitted line amplitude (0.43 V expected).
- 14:34 overcurrent cut at the last level of `deadtime_div` (0.70 V, 3.57 A read at 0.68 V): between two phases the hold voltage gives
  more current. The step now stops at 2 A. The 24 V csv was rebuilt from the raw exchanges.
- 12 V: 20 steps, no cut, session_check complete.
- Encoder zero (3.7368 stored) probably off: rotor held on phase U reads +10 to +22 deg el. (vstep, qstep, both voltages), same sign and size
  as the Ud slope. Kt and the KV from Uq alone have to be computed again with it. Not explained: dividers against DC2, higher at 24 V, lower at 12 V.

## 2026-12-23 - Phoque2, filmed demo with the oscilloscope (Candas1/simplefoc-work#124)

12 V (12.13 V read), AMC1301 module in series, axis free, `tools/phoque/demo.py --go`, closed loop, 2 A target. Motor on
from about 15:05:16 to 15:05:39 UTC (23.4 s), normal end, no driver fault. Peak current: 1.77 A at 5 rad/s, 1.86 A at 10,
1.68 A at 20, 1.82 A during the ramp to -20 rad/s (full firmware model: 1.9 A at most).

Procedure deviation: the go used (15:04:25 UTC) said "at the bench" but not "axis free", which was taken from the
owner's message two minutes earlier. The go line must hold all the conditions itself: ask again when one is missing.

CH3 (phase U) showed about 0.4 A rms of fast noise with the motor off; the high resolution mode of the scope removes it.

English version of the same demo (`--en`), new complete go line: motor on from about 15:09:08 to 15:09:31 UTC (23.0 s), normal
end, no driver fault, peak 1.80 / 1.84 / 1.74 / 1.69 A at 5 / 10 / 20 / ramp to -20 rad/s.

## 2026-12-23 - Phoque2 board temperature: the "30.5 C" is not proven (Candas1/simplefoc-work#124)

The designer says the NTC is on the low side, with 22 k as the other resistor. Then PB12 should read about 2.70 V (raw ~3360) at 25 C.
Read: 0.73 V with the bench firmware (raw 901 to 917 over all the logs of 22-23/12, i.e. ~0.5 C in two days), raw 539 to 1173
with his code on the same board. So neither formula is checked, and a value this constant may not be the NTC at all.
Until a finger or heat test, or a multimeter on PB12, do not rely on either temperature for protection.

Same evening, USB only (motor supply off, uvlo set), builds 51322793765 and 51005374761: PB12 raw 900-916 with the bench firmware (95 s),
19-22 with the designer's code, drivers dev d559eb3 (50 s); this morning at 12 V his code gave 539-541 and once 1173. His table uses the 22 k
correctly (540 = 118 C). The reading follows the firmware and what is converted before it (U: 0 V on USB, 1.65 V at 12 V), not a divider:
PB12 probably not driven by the NTC (joint, missing part, routing). Not proven: multimeter on the NTC / 22 k node, USB only
(2.7 V expected at 25 C). It is not known whether a finger was on the board during the two watches.

Correction, 17:33 (build of 0e21e19, USB only): PB12 **is driven**. `E` biases the pin with the internal pull, then reads at once and 20 ms later:
after pull-down 830 then 896, after pull-up 1038 then 908 (four times, +-5), rest value 907 (0.73 V). An open pin would keep the bias, so the
"probably not driven" above is wrong. 0.73 V = 30.5 C with the NTC to 3.3 V, 97 C with the NTC to ground (designer's statement).
Open: why his code reads ~20 (USB) / ~540 (12 V) on the same pin (his Vbus, next in the same sequence, is right); why the
value moves so little (~0.5 C in two days). The flat readings during the two watches prove nothing: the shield covers the
MOSFETs, a finger could not be placed. Multimeter on the NTC / 22 k node after the holidays (shield off).

**Conclusion, 17:50 (12 V, 0.1 A limit, motor off, builds 51384921908 and of the control version of `H`): PB12 floats at the MCU.** The 17:33
"is driven" is wrong. In the designer's firmware, ADC1 set-up right (channel 11 in SQR1, analog mode, no pull), result unchanged from 2.5
to 640.5 cycles (533-549). Single conversions with the sequence stopped, PB0 (bus divider) as a control:

| | PB12 (NTC) | PB0 (Vbus) |
|---|---|---|
| after a pause of 1 / 20 / 200 ms | 347-725 / 232-338 / 576-578 | 645 / 645 / 644-646 |
| 1000 conversions back to back | 65-67 | 646 |
| right after U (~1.6 V) | 1048-1052 | 646 |
| 1 ms after pull-up / pull-down | 1033 / 832-834 | 645-646 / 644-645 |

The pull test on PB12 gives the same 1033 / 833 as the bench firmware: charge shared with the ADC sampling capacitor, not a divider. So neither
30.5 C nor 119 C is a temperature: **no over-temperature protection on this board**. One missing part alone would leave the pin
driven by the other: broken joint or track, both parts missing, or another pin on this board version. To look at with the shield off.
Lesson: test a pin against a known driven pin before concluding.

**Thermistor located and checked, 18:01-18:07 (board dismounted, USB only).** TH1 is on the back, behind the MOSFETs. Owner's multimeter: 18.5 kohm
across TH1 unpowered (100 k // 22 k = 18.0), 2.68 V on USB (2.7 V at 25 C): **the NTC and the 22 k are good, low side as the designer says**.
The chip still reads PB12 at 0.73 V (floating). `X` (designer env, internal pull low then high, one conversion 1 ms later) on the free analog pins:

| PB12 | PB11 | PA4 | PA6 | PA0 / PA1 / PA3 | PB2 | PB0 |
|---|---|---|---|---|---|---|
| 649/1015 | 1050/2040 | 806/1736 | 824/2183 | 2019 / 2013 / 2016 | 2102 | 178 |

2.68 V would be 3326: on none of them. PB12 keeps less charge than the other open pins, which have a track and a connector: it looks like a pin
with no track, so an open joint at the MCU (UFQFPN48 pin 25, first pin after the corner next to the motor wires, USB side) is
suspected, not proven. 95 s watch for a press on that corner: no contact (not known whether it was pressed).

## 2026-12-22 23:38: cost of CurrentSense::getABCurrents before / after the measured phases type (GD32F103 3946, no issue yet)
- Env zerocount_f103 (16b7fd1, build 51186399907), src/zerocount + tools/zero_count.py. Before = simplefoc dev ae7b3ad,
  after = candas-agent/Arduino-FOC 14ee0db (PR 13 of the fork: CurrentPhases). Board on the ST-Link 3.3 V, outputs off.
- Cycles at 64 MHz, call included, mean of 256 inputs (min):

  | sensors | before | after | after, Auto | gain |
  |---|---|---|---|---|
  | A B C | 562 (556) | 378 (372) | 555 (549) | 184 = 2.88 us |
  | A B | 272 (269) | 219 (216) | 275 (272) | 53 = 0.83 us |
  | A C | 461 (454) | 280 (273) | 463 (456) | 181 = 2.83 us |
  | B C | 398 (391) | 282 (275) | 401 (394) | 116 = 1.81 us |

  Library getFOCCurrents (A B): 2225 cycles, of which getPhaseCurrents 1029.
- Results bit for bit identical on 20000 inputs per wiring without an exact 0. Sensors A C, a = 0, c = 1 A: beta -0.577
  before, -1.155 after (right: -1.155).
- Exact zeros on the board, 23:41, Vbus read 25.0 V, outputs off (`zero_count.py --cals 10`): 0 of 640000 reads (320000 on
  A, 320000 on B). None of the 10 calibrations allowed one: an exact 0 needs the offset (mean of 2000 reads) to land on an
  ADC code. Offsets A 2443.8 .. 2446.0, B 2459.3 .. 2461.3 codes; noise sd 3.74 / 3.69 codes.
- Estimate (simulated calibrations, normal noise, sd 3.0 to 4.5 codes, true zero anywhere between two codes): 186 of 1.2
  million allow an exact 0, about 1 in 6500 per phase; then about 10 % of the reads at 0 A are exactly 0 until the next one.
- PWM active at 0 V, no motor, 26 V limit 1 A, owner at the bench (`--cals 2 --pwm`, then `--cals 150 --pwm`), about 23:55:
  0 of 9.6 million reads (4.8 million per phase), 0 of 150 calibrations allowed one (alone this only says < 2 %).
  Offsets A 2024.5 .. 2025.6, B 2053.8 .. 2054.5 codes; noise sd A 4.16, B 2.82 codes; most frequent code 28 % (A) and
  39 % (B) of the reads. Vbus 24.95 .. 26.18 V, 0 conversions skipped, no error, outputs off at the end (CCER 0x888).
  Simulated calibrations with this measured noise: A 1 of 20000 (then 28 % of the reads are 0), B 0 of 20000.
- Reproduced on purpose, 2026-12-23 after midnight, outputs off, 25 V (`--cals 5 --count 96000 --on-code`, 2709daa: the probe moves
  the offsets onto an ADC code after each calibration, A 2442.3 -> 2443, B 2457.3 -> 2457): 42.8 % of the reads of A and
  40.1 % of B are exactly 0 (480000 reads each). As if the sensors were on A C with 1 A added on C (computed on the PC from
  5000 pairs of codes read): before 44.5 % wrong results, up to 1.32 A; after 0.
- The ADC gave ONLY ODD codes in all the runs above (0 even codes in 5.8 million reads per phase). Cause: ADC clock at 32
  MHz (max 14 MHz, #64), because this env leaves out lib/testbench (clock_f103_adc.c). ADCPRE changed by the probe,
  outputs off, 4000 reads each: /2 = 32 MHz 100 % odd (3 times), /4, /6 and /8 43 to 57 % odd (A) and 46 to 48 % (B).
  Older captures of the STM32F103 6427 and of the ESC1 have even and odd codes. A first --on-code run had put A on 2442
  (even): 0 exact zeros. ADC at 10.7 MHz in this env from 3393cfc.
- Conclusion: the case is real but rare. Estimate: about 1 calibration in 6500 per phase with all
  the codes (ADC clock in its limit), 1 in 13000 with the odd ones only. It then lasts until the next calibration.
  This board (sensors A B) would not give a wrong result, only A C and B C do.
- Same measurements with getABCurrents of 6acc76b (PR 13 of the fork: switch, original formulas, `Auto` renamed
  `Unknown`) and the ADC at 10.7 MHz, 2026-12-23 about 00:40 (3393cfc, build 51197981597, outputs off, Vbus read 23.5 V):

  | sensors | before | after | after, Unknown | gain |
  |---|---|---|---|---|
  | A B C | 562 (556) | 384 (378) | 562 (556) | 178 = 2.78 us |
  | A B | 272 (269) | 221 (218) | 275 (272) | 51 = 0.80 us |
  | A C | 461 (454) | 281 (274) | 462 (455) | 180 = 2.81 us |
  | B C | 398 (391) | 283 (276) | 403 (396) | 115 = 1.80 us |

  1 to 6 cycles more than 14ee0db. 0 of 20000 results differ per wiring. `--on-code` (A on 2428, B on 2447, 480000 reads
  each): 28.1 % / 16.1 % exact zeros; as if on A C with 1 A on C: before 26.6 % wrong, up to 1.28 A, after 0. Odd codes
  53.6 % / 51.1 %. A probe access during the start-up stops the cycle counter (cycles at 0): leave the board alone then.
- Raw files on the bench computer: C:\Dev\notes\zerocount-fw (zero_off, zero_pwm_short, zero_pwm, zero_oncode, zero_oncode2: .json and .txt).
- The board did not stay on with the power contacts bridged by hand; with a push button on them it does.

## 2026-12-23 (night): calculations of the library, ESC1 against the simulator's ARM build (armbits)

- Question: do the simulator's suites, compiled as for an STM32 and run on 32-bit ARM machines, compute what a board computes?
- Envs armbits_esc1 (options of the STM32 core, fused multiply-add) and armbits_esc1_nofma (-ffp-contract=off, as the
  suites), library dev ae7b3ad, cloud build 51442464304. ESC1 on USB only (Vbus read 3.97 V), no driver in the firmware.
- 16 functions (_sin, _cos, also of negative angles, _atan2, _sqrt, _normalizeAngle, _electricalAngle, PIDController,
  LowPassFilter, getFOCCurrents, getDCCurrent, setPhaseVoltage in the 4 modulations), 76 559 results, one CRC per function.
- Result: all the CRCs are equal to the ones of tools/armbits_host.py (run with qemu-arm), for both envs. 7 blocks each, all
  the same. Fused multiply-add changes 7 functions: _atan2, PID, low-pass, getFOCCurrents, getDCCurrent, sine PWM, SVPWM.
- _sin / _cos of a negative angle: same wrong values on the board and in the ARM build (simplefoc PR 524).
- Not covered: timing, interrupts, peripherals, and the functions not listed.
- The ESC1 keeps armbits_esc1_nofma: flash an esc1* env before a motor test.

## 2026-12-24 - Simulated motor on the ESC1 through the internal DAC, proof of concept (no issue)
Envs `dacloop_esc1` (SimpleFOC dev ae7b3ad) and `dacloop_esc1_pr604` (simplefoc/Arduino-FOC#604, ddd124a), commit cf0d1ce,
build 51462743724. ESC1 on USB only (bus 3.9 V), gate pins never connected to TIM1. 3 runs each, reset between runs.
The library is not modified; DAC3 replaces the shunt of phase A at the input of OPAMP1 (linker `--wrap=HAL_OPAMP_Init`).

| | dev | PR 604 |
|---|---|---|
| Start-up offset - mean read after it, ADC steps (mA) | -1.30, -1.19, -1.06 (31..38 mA) | -0.20, -0.23, -0.34 (6..10 mA) |
| Gain read / programmed, 0..4095 | 16.02 / 16, worst residual 6 steps | 16.02 / 16 |
| Last DAC edge seen by the sample, after the middle of the low side | 0.26 µs | 0.25 µs |

- One zero read in 2000 gives -1.02 steps: the start-up bug of #94 is found on USB only, without a motor.
- Instant of the sample: the DAC and op-amp delay (edge ~0.2 µs wide) is included, not separated. At duty 0 only.
- Closed loop (velocity + foc_current, 20 kHz, model of the 6427 in an interrupt): initFOC passes, alignment and current sense
  included. iq read 0.434 / 0.394 / -0.437 A at 10 / 3 / -10 rad/s, 0.438 / 0.398 / -0.438 A expected from the model's
  friction; speed within 0.2 %.
- Time without the model: loopFOC + move 46.6 µs, 57.7 µs at most. The model takes 14 µs per PWM cycle (28 % of the CPU).
- Limits: only phase A goes through the ADC (on the STM32G431 the DAC reaches OPAMP1 only, RM0440 table 204; PA5 is at ground
  on this board). In closed loop phases B and C are written in the DMA buffer, and OPAMP1 has gain 2 instead of 16. Duty cycles are read
  in the timer's registers, not on the pins. No fault was injected on purpose besides the PR 604 comparison.

## 2026-12-26 - Known SimpleFOC bugs on two microcontrollers, USB only, no motor (no issue)
Envs `fixcheck_*` (src/fixcheck, tools/fixcheck.py), commit ef5d469, build 51913959138: the same firmware with SimpleFOC dev ae7b3ad and
with all the fixes together (candas-agent/Arduino-FOC test/all-known-fixes, 8d97862). ESC1 (bus 3.9 V) and GD32F103 3946 (bus 2.2 V).
The driver, the current sense and the angle sensor of the motor are fakes, no gate pin is used. Each firmware read twice, same text.

| | dev | all the fixes |
|---|---|---|
| ESC1 | 7 of 34 checks right | 34 |
| GD32F103 3946 | 7 | 33 |

- The last one on the 3946 (lowest speed of a PWM sensor, 50.8 for 100 rad/s) comes from the test: this MCU writes the next duty cycle too
  late 3 times in 1 s, the signal then really keeps its angle for two periods.
- PWM sensor at 920 Hz, dev / fixes: wrong readings 36-38 / 0 of 100, peak at each turn 191 / 113 rad/s for 100 (ESC1), angle jump when 4
  pulses are lost 3.77 / 0 rad. Cost: one reading can block 2.0 ms (1.2 before), 2.3 ms without a signal.
- Cycles, dev / fixes. ESC1 (170 MHz): sqrt 23 / 34, Hall interrupt 606 / 711, loopFOC voltage 2208 / 2307, foc_current 4367 / 4518.
  3946 (64 MHz): sqrt 59 / 270, Hall interrupt 230 / 310, loopFOC voltage 2908 / 2942, dc_current 7111 / 7388, foc_current 8814 / 8852.
  The three enable pins of a 3PWM driver written at each loop, not in these numbers: 112 cycles (3946), 108 (ESC1).
- 3946, tools/phase_sw61.py, envs init62_* and sw61_* (build 51910517533), bus 2.0 V: with dev the three low sides are on after init()
  (low pins 0 % high, active low) and, in software 6PWM, in PHASE_OFF and PHASE_HI. With the fixes they are off (100 %). PHASE_ON and
  PHASE_LO the same as dev. This is the GD32F103 check that was missing for #61 and #62.
- Two firmwares were wrong first: no timer for PB6 in the core's table of the ESC1, then a timer interrupt at the edge that pulseIn() measures.
- Both boards keep fixcheck_*_all: flash a motor firmware before any motor test.

## 2026-12-26 - #54: time of loopFOC() and move() apart on the G431, with and without the observer (ESC1, USB only)
Envs `dacloop_esc1_times` (-Os) and `dacloop_esc1_times_o2` (-O2), commit 58f382b, build 51905113013, 2 runs each. Library dev
ae7b3ad + voltage_delay (6c3fb52), drivers 0bec017. Bus 3.89 V, gate pins never connected to TIM1, simulated motor (10 rad/s).
loopFOC() called from an interrupt every 3 PWM cycles, SVPWM, time of the model's interrupt taken off. -Os, µs, mean / highest:

| Angle | voltage | estimated_current | foc_current |
|---|---|---|---|
| ideal sensor (no reading time) | 19.5 / 20.7 | 24.6 / 26.8 | 34.5 / 35.8 |
| smoothed halls | 24.2 / 26.7 | 29.3 / 31.9 | 39.8 / 43.7 |
| MXLEMMING observer | 34.1 / 36.9 | 39.8 / 42.5 | 49.5 / 53.8 |
| halls + observer (blend of the simulation) | 47.4 / 51.5 | 52.4 / 56.7 | 62.1 / 65.8 |

- voltage and estimated_current include the advance of the voltage angle. move() in velocity mode: 11 to 13 µs more (14.5 at most).
- Same means from loop() within 1 µs. -O2 gains 0 to 4 % on loopFOC().
- Parts, called alone (mean): observer update() 12 µs, smoothed halls 6.5, both mixed 30, setPhaseVoltage 10.6 (sine 9.6),
  getFOCCurrents 4.1, PID + filter of one current 2.8, driver.setPwm 3.1, _sincos 0.95, _micros 0.5.
- At 20 kHz (50 µs) foc_current fits with smoothed halls (6 µs left at worst), not with the observer.
- Every asked interrupt was served, at 6.7 kHz; one call per PWM cycle was not tried (the model takes 18 µs of each).
- Not covered: the interrupts of real hall edges, other speeds, a real sensor's reading time. Hall states are written by the model.
- Start-up offset of dev seen again: -0.93 to -1.45 ADC steps (27 to 43 mA, #94).
- Simulation with these times (Arduino-FOC-sim c87cc68, experiments/angle_delay_measured.py, 5065, 20 A), torque per ampere at
  3000 / 5000 / 6000 / 6450 rpm: foc_current + smoothed halls 99/99/99/99 % every 50 µs, 99/99/98/98 % every 100 µs;
  foc_current + halls + observer every 100 µs 99/96/91/68 %; estimated_current + smoothed halls every 100 µs 99/98/98/98 %.
  Dead stop in 2 ms, every 100 µs: 58 A peak with foc_current, 305 A with estimated_current.
- The ESC1 keeps dacloop_esc1_times_o2: flash an esc1* env before a motor test.

## 2026-12-26 - #54: sine and cosine by the CORDIC of the G431 in loopFOC() (ESC1, USB only)
Envs `dacloop_esc1_times`, `dacloop_esc1_times_cordic` (functions of SimpleFOCDrivers, utilities/stm32math), `dacloop_esc1_times_cordic2`
(src/dacloop/cordic.cpp: no fmod, interrupts masked, arc tangent too), commit e6f1c91, build 51937825708, 2 runs each, -Os.
Bus 3.90 to 3.92 V, gate pins never connected to TIM1, simulated motor. loopFOC() called from an interrupt, mean, µs:

| Mode, angle | library | drivers' CORDIC | cordic2 |
|---|---|---|---|
| foc_current, smoothed halls | 40.0 | 39.2 | 37.1 |
| foc_current, observer | 49.2 | 49.2 | 48.0 |
| foc_current, halls + observer | 61.9 | 61.0 | 61.1 |
| estimated_current, smoothed halls | 29.1 | 28.4 | 28.0 |
| _sincos alone | 0.93 | 1.07 | 0.49 |
| _atan2 alone | 0.47 | 0.47 | 0.93 |
| _sincos, highest error, 0..2pi | 1.4e-4 | 1.6e-6 | 1.6e-6 |
| _sincos, highest error, negative angles or several turns | 1 (wrong, #9) | 3e-6 at 10 turns | 5e-6 at 10 turns |
| _atan2, highest error | 0.012 deg | same function | 0.0001 deg |
| _atan2(0, 0) | NaN (#56) | NaN | 0 |
| _sincos in loop() while an interrupt calls it | 0 wrong | 1669 wrong of 1.57 million, error up to 1.34 | 0 wrong of 3.0 million |

- loopFOC() gains 0 to 1.3 µs with the drivers' functions, 0.4 µs lost to 2.9 µs gained with cordic2. Runs repeat within 0.2 µs, but two
  builds of the same code do not: getFOCCurrents alone reads 4.1 µs in the morning build and 5.8 here with the same library, probably the place
  of the code in flash. Gains of 1 to 2 µs are therefore not proven to come from the CORDIC. loopFOC() has 2 sine/cosine pairs: under 2 µs of 40.
- The arc tangent by the CORDIC is slower than the library's: the vector has to be scaled first (division).
- The drivers' functions must not be used in an interrupt and in loop() at the same time.
- Not tried: cordic2's sine with the library's arc tangent, DMA or reading the result later.
- The ESC1 keeps dacloop_esc1_times_cordic2: flash an esc1* env before a motor test.
- Added 2026-12-28: these two entries were measured with the 8 flash wait states of the core. With 4 (entries of #134 and focparts below)
  loopFOC() takes about 0.68 of the time: expect about 27 / 34 / 42 µs instead of 40 / 50 / 62 (estimate, not measured with the observer).

## 2026-12-26: #134 ESC1 bench firmware with 4 flash wait states instead of 8 (USB only, motor disabled)
`lib/testbench/src/clock_g431_esc1.c` (b1183f1): copy of the core variant clock with `FLASH_LATENCY_4` (RM0440: 4 wait states up to
170 MHz in range 1 boost mode; the variant has 8). Env `esc1_vbus`, REF = main 1322555 (cloud 51961445797), NEW = b1183f1 (cloud
51961204404). 12 V off, no motor command. Probe 0669FF485671664867233960, commands on COM8.

| | REF, 8 wait states | NEW, 4 wait states |
|---|---|---|
| FLASH_ACR (0x40022000, OpenOCD and pyOCD) | 0x00040608: latency 8, prefetch off, caches on | 0x00040604: latency 4, prefetch off, caches on |
| SystemCoreClock | 170000000 | 170000000 |
| `dbg.loop_us` (`motor.loopfoc_time_us`), 300 reads, motor disabled, 1 us steps | 30 us (300 x 30) | 18 us (300 x 18) |
| Vbus at start-up (USB only) | 3.93 V | 3.92 V |

- Start-up text identical (TIM1 resolution 3400, PI 300 Hz Pq 0.69 Iq 313.66, "Ready, motor DISABLED"); dbg.magic 0xF0CDB007, enabled 0,
  fault 0 on both.
- NEW left 125 s: nothing received on COM8 (no reset), then FLASH_ACR, magic and loop_us unchanged.
- No profile table: no esc1 env has `-D BENCH_PROFILE`, `XP` prints the `X` text. Not measured: motor running, 12 V on.
- Board left on NEW `esc1_vbus` (cloud 51961204404), motor disabled.
- `esc1_zigzag` does not build, on main either (cloud 51961419948: `pinmap.h:38` error from bench.cpp): not looked at.
## 2026-12-26 - Lighter calculations of the current loop without FPU (GD32F103 3946, no issue: exploration)
Env `fastmath_f103`, commit d75db96, build 51939755426, dev ae7b3ad, -Os, 64 MHz. No peripheral, motor impossible: formulas of the
library on variables in RAM. Not counted: registers, ADC channel look-up, interrupts, smoothing of the halls. All variants in the same
firmware. Two runs identical. The GD32F103 has no flash wait state: an STM32F103 was 1.5 x slower on loopFOC (2026-11: 199 / 293 us).

| loopFOC, foc_current + SVPWM, 2 currents, halls | cycles | us | compare values against dev, same inputs |
|---|---|---|---|
| dev | 10821 | 169.1 | |
| same formulas regrouped (one sincos, one dt, one filter coefficient, no derivative, one division, inverse Park + SVPWM merged) | 5769 | 90.1 | identical (6144 values) |
| + one table index for sin and cos, compare / limit on the float bits, SVPWM in integers | 3411 | 53.3 | 1 tick of 2000 at most |
| integers from ADC codes to ticks, float target and angle | 1108 | 17.3 | 1 tick at most |
| same, hall position in integers | 738 | 11.5 | 1 tick at most |

- Parts of dev [us]: hall update 4.8, electricalAngle 8.1, getPhaseCurrents 11.0, Clarke 4.1, Park 12.7 (sincos 7.6), filter 11.5 (x2), PID 21.6
  (x2), setPhaseVoltage 50.3 (sincos 7.6, setPwm + compare values 24.3), _micros 1.3; move() in velocity 56.1. Voltage mode loopFOC 70.4.
- The regrouped versions assume the same gains and filter on d and q, no D, no ramp, no user Ts: not a drop-in replacement of dev.

| function | us | error |
|---|---|---|
| sincos dev / one index / + bits | 7.6 / 4.3 / 3.6 | 0.008 deg |
| sincos polynomial / integers / sinf + cosf | 11.6 / 1.6 / 42.5 | 0.003 / 0.007 deg / - |
| incremental rotation | 11.9 | drifts d^3 / 6 per step: 0.0014 deg at d = 0.053 rad (10 rad/s, 354 us), 14 deg after 10000 steps |
| atan2 dev / dev + bits / order 2 + bits / integers / atan2f | 14.7 / 9.8 / 6.1 / 1.1 / 27.4 | 0.012 / 0.012 / 0.22 / 0.027 deg / - |
| _normalizeAngle dev / without fmodf | 5.1 / 3.3 | |
| sqrt dev / + one Newton step / sqrtf | 0.9 / 5.2 / 10.0 | 3.4 % / 0.17 % / - |
| limit dev / bits; a < b / bits; 0.5 x / exponent | 2.2 / 0.25; 1.3 / 0.45; 0.7 / 0.2 | exact (20 million random cases on the PC) |

- fabsf and the sign change are already done on the bits by the compiler (gcc, -Os, Cortex-M3); compare, 0.5 x are not.
- a + b 76, a x b 57, a / b 166 cycles.
- Tool trap: pyocd clears DEMCR when it disconnects, also after a flash: the cycle counter stopped during the first run (16777215
  everywhere). fastmath_read.py now resets the board while connected and refuses such values (this version not run on the board yet).
- Model (Arduino-FOC-sim d67644a, experiments/fastmath.py: hub motor, 26 V, ideal angle or raw halls, 12-bit ADC, with and without
  63 mA noise and 1 deg edge jitter, 1 to 40 rad/s): at the same loop time (440, 97 and 62.5 us) all the versions give the same
  current and torque per ampere (within 0.1 point). No cost in precision. At its own pace (estimated: 213 us dev, 62.5 us integers),
  10 rad/s, ideal angle: time to 90 % of a current step at 400 Hz bandwidth 1.3 -> 0.8 ms; at 800 Hz overshoot 30 -> 15 %. At the
  bench tuning (100 Hz): 3.3 -> 2.8 ms, speed ripple of the wheel unchanged at 2 and 5 rad/s.
- Integers: the scales limit the gains. The measured firmware refused the 800 Hz tuning in the model; time step limited to 1 ms
  instead of 4 since (constants only, not measured again).
- The board keeps fastmath_f103 (no motor console): reflash before any motor test.

## 2026-12-26 - loopFOC regrouped in the library itself: GD32F103 and ESC1, USB only (simplefoc-work #134)
Library candas-agent/Arduino-FOC `claude/project-thread-htsb29`, dev ae7b3ad + one commit per step. Motor impossible.

**GD32F103 3946**, envs `loopcost_*` (foc-testbench 88a5f16, build 51941529833), 64 MHz, -Os, `tools/loopcost.py`. Real library classes, the
three register functions replaced by RAM. Mean time [us]; dev run twice, same values within 1 cycle.

| step (cumulated) | foc_current | d and q different, D, ramp | dc_current | estimated_current | voltage | move velocity | flash |
|---|---|---|---|---|---|---|---|
| dev | 167.5 | 185.6 | 140.7 | 95.0 | 70.8 | 54.8 | |
| s1 sine and cosine once | 162.7 | 180.9 | 142.3 | 96.6 | 72.4 | 54.8 | +56 B |
| s2 one clock read (v2 of simplefoc#596) | 158.1 | 176.3 | 142.9 | 96.9 | 72.4 | 55.4 | +112 |
| s3 derivative skipped when D is 0 | 155.6 | 178.2 | 141.6 | 96.9 | 72.4 | 54.8 | +128 |
| s4 one division in setPwm | 149.8 | 172.4 | 135.8 | 91.0 | 66.4 | 54.8 | +88 |
| **s5 loop time average in integers** | **146.5 (-12.5 %)** | 169.1 (-8.9 %) | 132.5 (-5.8 %) | 87.8 (-7.6 %) | 63.2 (-10.7 %) | 51.6 (-5.9 %) | **+16** |
| s6 filter coefficient and dt shared by d and q | 143.3 (-14.4 %) | 171.7 | 134.7 | 89.3 | 63.2 | 53.8 | +336 |

- Compare values: 0 of 6144 differ from dev, in every step (fixed inputs and Ts).
- s6 reverted (733d86c = same code as s5): slower than s5 outside foc_current, move angle slower than dev, flash, ESC1.
- Far from the 90 us of the separate motor class (previous entry): that one also skipped the current conversion per pin, the loop time
  average, the duty in float between the motor and the timer, d / q settings, D, ramp and Ts.

**Bit for bit on the PC** (`test_native/loopfoc_equiv`): 16000 random scenarios (BLDC, stepper, hybrid; all torque and motion modes and
modulations; different d / q settings, D, ramp, Ts, pauses, mode changes, clock wrap, dt = 0, setPhaseVoltage at another angle, monitor()),
8000 of them in ARM soft float (qemu): voltages, currents and angles identical to dev with s4 and s6; loopfoc_time_us at most 1 us apart.
The clock stands still during a loop there. setPwm not covered (fake driver): at most 1 timer tick, entry of 2026-11.

**ESC1**, simulated motor `dacloop_*`, foc_current, ideal sensor [us]:

| | loopFOC | whole loop | rms speed error at 10 / 3 / -10 rad/s |
|---|---|---|---|
| dev (2 runs) | 46.6 | 73.0 | 0.015 / 0.009 / 0.020 |
| s5 (2 runs) | 42.1 (-10 %) | 66.9 | 0.047 / 0.015 / 0.039 |
| s5, loop lengthened (`_s5_slow`, build 51942947213) | 42.2 | 72.5 | 0.014 / 0.011 / 0.019 |
| s6 | 44.4 | 70.1 | 0.019 / 0.010 / 0.020 |

- The larger speed error of s5 comes from the duration of the loop, not from its calculations: gone when the loop lasts as long as with
  dev. Likely the beat with the 50 us steps of the simulated motor (a small model gives the same order: speed read 0.55 % low at 66.8 us,
  0.10 % at 72.9 us).
- Boards left with loopcost_dev (3946) and dacloop_esc1 (ESC1), no motor console: reflash before any motor test.

**Simulator** (Arduino-FOC-sim dev ff42af0, library 733d86c, ARM machines, built as for an STM32): targeted 673 cases, 0 failed (run
51942938833); examples full 877, 0 new failure (51942940673); phased 1837 runs, 1 new failure (51942942524):
`gimbal-magnetic_i2c-3pwm_cs-dc_current-nocascade-sine-adc_16bit`, iq ripple 9.4 mA instead of 6.9 (allowed 8.6). Replayed on the PC:
- it appears with the step "one clock read". The simulator charges 1 us of simulated time per clock read, so the loop is 4 us shorter in
  foc_current and beats differently with the 25 kHz PWM. dev alone, with a read cost of 0 / 0.5 / 1 / 2 us: ripple 0.15 / 11.3 / 6.9 /
  5.7 mA; with a cost of 0, dev and the step give the same 0.15 mA. A timing detail of the model, not a calculation change.
- with a cost of 0 the traces are equal until the change from foc_current to dc_current, then differ by 0.13 mA at most: the filters and
  controllers now get the time of the start of loopFOC instead of the time of their own call, so the first step after a mode change (and
  monitor()) sees a slightly different dt. Not seen by loopfoc_equiv nor equiv_foc, whose clocks stand still during a loop.

## 2026-12-26: #134 EFeru hoverboard controller, calculation time on the GD32F103 3946 (USB only, no peripheral)
Envs `eferucost_f103` (-Os, as the firmware's PlatformIO build), `_og` (its Makefile), `_o2`; commit 77cab2e, cloud 51977738645; EFeru
4f141cb (`BLDC_controller_step`, generated, integers; downloaded at build, not in this repository). Same board, core and options as
`fastmath_f103`, 64 MHz, cycle counter. No PWM, ADC or pin: the motor cannot move. The controller replays 10 moments of 512 steps
(32 ms) of simulated runs of the whole firmware on two 6427 motors (39 V, 1 Nm; `tools/eferu_traces.py`, Arduino-FOC-sim branch
claude/project-thread-2optoh): state and parameters, then the inputs of each step. Duty cycles identical to the simulation in all
30 runs. Second read of -Os: same cycles. Mean / max [us]; "both" = currents from ADC codes, level 2 limit, two steps, limits and
compare values (own code in RAM; not counted: registers, buzzer, battery filter, interrupt entry).

| moment (-Os) | one motor | both |
|---|---|---|
| motors disabled | 10.00 / 12.62 | 24.53 / 28.16 |
| FOC voltage, start against the load | 11.91 / 14.36 | 28.67 / 32.16 |
| FOC voltage (default), 323 rpm | 12.44 / 13.81 | 29.55 / 31.31 |
| FOC speed, 300 rpm | 12.17 / 15.25 | 29.03 / 33.94 |
| FOC torque, accelerating | 12.50 / 15.66 | 29.80 / 36.02 |
| FOC voltage, field weakening allowed, 145 rpm | 12.52 / 14.72 | 29.70 / 33.44 |
| FOC voltage, field weakening active, 640 rpm | 12.67 / 15.16 | 30.06 / 33.36 |
| sinusoidal, 349 rpm | 6.67 / 10.03 | 18.11 / 24.84 |
| sinusoidal, phase advance, 1108 rpm | 7.41 / 10.50 | 19.58 / 26.73 |
| commutation, 335 rpm | 6.62 / 10.02 | 18.02 / 24.78 |

- FOC voltage mode, one motor, mean: -Og 14.41, -Os 12.44, -O2 11.50; both: 35.34 / 29.55 / 28.17. Right motor alone: within 0.5 us.
- Same day, `fastmath_f103` (same build run): dev 169.08, regrouped 90.14, bits 53.30, integers 17.25, integers with integer hall
  angle 11.47 us (as on 2026-12-26 morning).
- Not the same content: the EFeru step also computes the wheel speed, the speed / current limits, the mode manager and the
  diagnostics, with a 6-step hall angle interpolated; our integer loopFOC has no speed calculation (move() is apart) but space
  vector modulation and a low-pass filter per axis.
- Both motors at 16 kHz: 29.6 us mean, 36 us max of the 62.5 us period (47 % / 58 %), at -Os, without the register accesses.
- Board found on `nettime_f103_shd` (cloud 51958658076), left on `eferucost_f103`: no motor console, reflash before any motor test.

## 2026-12-26: #134 integer loopFOC with the content of the EFeru FOC step (GD32F103 3946, USB only, no peripheral)
Env `fastmath_f103`, commit 56ad9b7, cloud 51982112050, 64 MHz, -Os. What the integer loops of the morning counted: currents from
the ADC codes and compare values in timer ticks, both in integers (as EFeru); the position was the float HallSensor (17.25 us) or
the bare hall sector, 60 degree steps (11.47 us); no speed; one clock read (1.3 us) and a division for the measured time step; one
float multiplication for the target. Added: `fast::HallEstimator` (position interpolated between edges and speed, integers,
counted in control periods; an edge every 16 calls), with the clock and with a fixed time step. Mean / max [us], two reads equal:

| loop | time |
|---|---|
| integers, float HallSensor | 17.47 / 18.77 |
| integers, hall sector | 11.70 / 12.94 |
| integers, hall estimator, clock | 12.28 / 13.53 |
| integers, hall estimator, fixed time step, no clock | 11.05 / 12.47 |
| EFeru, FOC voltage mode, one motor (`eferucost_f103`, same run) | 12.44 / 13.81 |

- The first two moved by 0.2 us against the morning (17.25, 11.47): same source, other placement of the code.
- Still only in EFeru: mode manager, current and speed limits, diagnostics, field weakening, input ramp. Still only in ours: the
  float multiplication of the target. The estimator is a first draft (5.8 degrees worst at constant speed on the PC, no filter).
- Board left on `eferucost_f103` (cloud 51982112050): no motor console, reflash before any motor test.

## 2026-12-27: #135 same tests on the bench and on the virtual bench, first three (simulation only)

`tools/common_tests.py` + `common_tests.yaml`: speed step +-5 rad/s, current limit 0.8 A, stop (target 0, then ME0). The
tool drives the bench firmware through the same commands on both sides. Not run on a board yet. Library bench/deadtime-compensation-dev
5cfdabf, drivers 624b912, model of the Arduino-FOC-sim submodule.

| virtual bench | speed step | current limit | stop |
|---|---|---|---|
| `simfw_f103`, two noise seeds | pass | pass (peak 0.80-0.84 A for 0.8 A) | pass (coast after ME0 0.10-0.12 s) |
| `simfw` (GD32F130) | pass (overshoot up to 2.6 rad/s) | pass (0.76-0.80 A) | pass (0.77-0.82 s) |

Faults made on purpose (library changed, F103 build):
- current limit command without effect: run stopped by the tool during the speed step (phase current over the limit);
- velocity read 10 % high: speed step fails (4.54 for 5 rad/s);
- `disable()` that leaves the PWM on: passed at first (the wheel stops, held by ~10 A); found since the `off_diff` criterion.

`--compare` of two seeds: alike. Against a model with 0.05 Nm of dry friction instead of 0.177: different (iq, coast).

## 2026-12-27: #135 the three common tests for the Phoque2 (simulation only, nothing run on the board)
`common_tests.py --file tools/common_tests_phoque2.yaml --vbus 12|24`: same tests and measures through the USB serial port
(`common_tests_usb.py`: board log EL / ED read motor off, EI currents). Firmware: `phoque2_enc_fast` built for the PC from
PR 44 (99f6e96), libraries 479ff25 / b64e0c6, sim model 7ac831e.
Limits: 2 A at most (the 23/12 speed steps), session voltage 0.75 V at 12 V, 1.00 V at 24 V, tool stop 3 A, firmware cut 4 A.
- 12 V and 24 V: all pass. Also with friction +30 % and with a 13.5 V supply (12 given would be refused above 6 %).
- With a 1.2 A limit the cogging held the bell in the reversal of one run in four (2 of 8), so that test uses 1.8 A.
- Library faults, all detected: current limit ignored (iq 2.8 A), speed read 10 % high (9.09 for 10 rad/s), `disable()`
  that leaves the PWM on (12 V: next test fails; 24 V: run stopped, 5.6 A after ME0).
- `--compare`: 12 V against 24 V alike; friction +30 % seen (iq +0.17 A).
- Refused: no `--go` on a board, supply other than the one given.
- F103 and GD32F130 models replayed after the change: same verdicts as before.

## 2026-12-27: #124 #135 Phoque2 firmware (PR 44) and claude/phoque2-evening-124 merged with main, checked on the virtual bench (no board)
Firmware 1dad601, libraries as pinned by the envs, sim model 7ac831e (main's 8a18943 + cogging lines and mean phase voltage; it is only
on branch claude/project-thread-s8ga1m of Arduino-FOC-sim: do not delete that branch).
- Common tests (`common_tests_phoque2.yaml`): pass at 12 and 24 V, alike with the results before the merge (`--compare`). The three
  library faults are still detected.
- Other boards, main against merged, same script (smoke.txt, then +-5 rad/s closed loop, then -3 rad/s open loop, ~27 s):
  F103, GD32F130, sim-encoder traces identical. ESC1 identical until its open-loop angle becomes negative, then no current:
  expected, the PC build now converts a negative angle as the Cortex-M does (#9).
- `E`: the PB12 / register diagnosis (80 ms, blocks the loop) is now skipped while the motor is on, and not in the PC build.

## 2026-12-28: time of each step of loopFOC on the ESC1 (STM32G431, 170 MHz), USB only, no motor (no issue)
Env `focparts_esc1` (src/focparts, branch claude/g4-focparts, build 52243819368), SimpleFOC dev ae7b3ad unmodified, -Os, core 2.12.
foc_current + SVPWM, 3 shunts through the real ADC / DMA, computed angle (no real sensor), 7 pole pairs, PWM 20 kHz. Gate pins never
connected to TIM1, MOE cleared, `enable()` never called. Interrupts masked during each call, 2000 calls. 2 runs, same cycle counts.
Steps = copy of loopFOC calling the same library functions, cycle counter read between them; % of the library's own loopFOC.

| step | us, 4 wait states | % | us, 8 (core default) | % |
|---|---|---|---|---|
| setPwm: limits, duty 1.21 / 1.82, timer registers 2.65 / 3.59 | 3.86 | 17 | 5.41 | 16 |
| two PIDs | 3.37 | 15 | 4.40 | 13 |
| _sincos, twice (Park, inverse Park) | 2.82 | 12 | 4.26 | 13 |
| two low-pass filters | 2.59 | 11 | 3.54 | 11 |
| electricalAngle (fmodf) | 2.38 | 11 | 3.74 | 11 |
| read of the 3 currents (DMA buffer to amps) | 1.97 | 9 | 2.96 | 9 |
| loop time measurement | 1.19 | 5 | 1.89 | 6 |
| Sensor::update, computed angle | 1.16 | 5 | 1.58 | 5 |
| Clarke 0.89 / 1.51, Park 0.18 / 0.30 | 1.08 | 5 | 1.81 | 5 |
| inverse Park and Clarke 0.35 / 0.58, midpoint 0.58 / 0.95 | 0.92 | 4 | 1.53 | 5 |
| setpoint limit, feed forward | 0.42 | 2 | 0.70 | 2 |
| not in the copy (library loopFOC - sum) | 0.82 | 4 | 1.32 | 4 |
| **loopFOC** | **22.59** | 100 | **33.13** | 100 |

- `_micros()` 0.49 us alone, called 6 times (loop time, sensor, 2 filters, 2 PIDs): about 2.9 us, 13 %, already inside these lines.
- Same function, 4 / 8 wait states: interrupts on 25.0 / 36.0 us (ADC DMA interrupts included), SinePWM 22.2 / 32.5, voltage mode 12.0 / 18.0;
  `move()` in velocity 6.5 / 9.8.
- Parts called in a loop on their own are up to 1.7 x faster (flash cache): use the steps, not the PART lines, for shares.
- Not measured: a real sensor (an SPI one adds its transfer), motor running.
- Raw text: bench computer, notes/focparts-fw. Board put back on `esc1_vbus` (cloud 51961204404), motor disabled, Vbus 3.9 V.

## 2026-12-28: #77 #99 Phoque2 + hoverboard wheel 6427 and its halls: rehearsal of the sequence (PC firmware, no board)

Env `phoque2_wheel`, `tools/phoque/wheel_halls.py --sim`, libraries of env phoque2_bench (Arduino-FOC 479ff25, drivers b64e0c6), simulator 7ac831e.
Speed ripple = 2nd harmonic of the mean speed per electrical angle, over the 4 runs at +-2 rad/s.

| model | speed 2x [rad/s] | hall zero found |
|---|---|---|
| halls of the F103 model | 0.024 to 0.029 | 120.5 deg, -1 |
| perfect halls | 0.001 to 0.006 | 119.8 deg, -1 |
| hall errors x1.5 | 0.041 to 0.045 | 120.4 deg, -1 |
| 4 other orders of the hall wires | 0.024 to 0.032 | on the 60 deg grid, within 0.6 deg |

F103 board: 0.037 to 0.039. The tool separates the cases; one run scatters by about +-0.003.

Stopped with the motor off: supply 14 V for 12, a hall wire stuck high (hall state 7) or low, before or during a run (2.5 A
stop, or wrong mean speed), wheel locked in a run. One false hall pulse during a run changes nothing.

Known library defect met in the rehearsal: `PIDController::reset()` keeps its time stamp, so enabling within 0.5 s of a
disable in current control integrates the whole pause and trips the 4 A cut. The tool waits 1 s.

## 2026-12-28: #139 the board measures its own motor (R, L, flux, dead time), virtual bench only (nothing run on a board)

`src/motorid` (C, integers except the final solve, no SimpleFOC): 1.2 s with the wheel held still by a DC current (R =
slope between half and full current, dead time = what is left at zero current), then 1.5 s free wheel with random current
steps (L, flux). 3.5 KB of flash, 4.4 KB of RAM (clang -Os, Cortex-M3, soft float functions not counted). Not timed on a
board. Bench: `test_native/motorid` on the motor model of Arduino-FOC-sim 7ac831e, board and motor of the F103 6427.

```
model: R 0.198 (motor 0.190 + transistor 0.008), Ld 0.358, Lq 0.430 mH, KV 17.17, dead time set 0.625 us
board, 3 A                 R 0.2060 ( +4.0 %)  L 0.374 mH (-13.1 %)  KV 17.18 ( +0.1 %)  dead time 0.813 us  left 141 mV  peak 3.3 A
board, 2 A (too little)    stopped: 3
board, 4 A                 R 0.2020 ( +2.0 %)  L 0.387 mH ( -9.9 %)  KV 17.22 ( +0.3 %)  dead time 0.832 us  left 171 mV  peak 4.6 A
start angle 3 deg          R 0.2065 ( +4.3 %)  L 0.380 mH (-11.7 %)  KV 17.19 ( +0.1 %)  dead time 0.811 us  left 128 mV  peak 3.4 A
start angle 115 deg        R 0.2056 ( +3.8 %)  L 0.400 mH ( -7.0 %)  KV 17.10 ( -0.4 %)  dead time 0.814 us  left 121 mV  peak 3.3 A
start angle 178 deg        R 0.2053 ( +3.7 %)  L 0.412 mH ( -4.3 %)  KV 17.08 ( -0.5 %)  dead time 0.814 us  left 138 mV  peak 3.3 A
start angle 258 deg        R 0.2056 ( +3.8 %)  L 0.391 mH ( -9.0 %)  KV 17.13 ( -0.3 %)  dead time 0.815 us  left 124 mV  peak 3.5 A
start angle 344 deg        R 0.2065 ( +4.3 %)  L 0.370 mH (-13.9 %)  KV 17.12 ( -0.3 %)  dead time 0.811 us  left 127 mV  peak 3.3 A
no noise                   R 0.2054 ( +3.8 %)  L 0.400 mH ( -7.0 %)  KV 17.16 ( -0.1 %)  dead time 0.816 us  left 83 mV  peak 3.4 A
no eddy currents           R 0.2060 ( +4.0 %)  L 0.418 mH ( -2.7 %)  KV 17.10 ( -0.4 %)  dead time 0.813 us  left 112 mV  peak 3.5 A
dead time 0.2 us longer    R 0.2059 ( +4.0 %)  L 0.407 mH ( -5.4 %)  KV 17.22 ( +0.3 %)  dead time 1.025 us  left 137 mV  peak 3.4 A
instant switching          R 0.1984 ( +0.2 %)  L 0.390 mH ( -9.4 %)  KV 17.24 ( +0.4 %)  dead time 0.662 us  left 145 mV  peak 3.3 A
no dead time               R 0.1986 ( +0.3 %)  L 0.380 mH (-11.5 %)  KV 17.24 ( +0.4 %)  dead time -0.001 us  left 128 mV  peak 3.5 A
phase B +0.3 us dead time  R 0.2060 ( +4.0 %)  L 0.381 mH (-11.3 %)  KV 17.04 ( -0.8 %)  dead time 0.891 us  left 142 mV  peak 3.3 A
motor R x2, L x0.6         R 0.3960 ( +2.1 %)  L 0.216 mH (-16.3 %)  KV 17.20 ( +0.2 %)  dead time 0.815 us  left 101 mV  peak 4.6 A
wheel held (must fail)     stopped: 3
all in limits
```

- R +4 % comes from the rounded dead time near zero current (slow commutation of the phase node): 0 % with instant switching.
- Dead time: td + tsw = 0.825 us in the model, 0.81 found.
- L is low by 3-14 %: part of it is the eddy currents of the model (the fast current steps see less inductance than an LCR
  meter at 100 Hz), part is the noise of the currents.
- 2 A is not enough on this wheel (friction): refused, no value given.
- "left" (rms voltage not explained) is mostly current noise: it does NOT show 0.3 us more dead time on one phase.
  `terms.py` (PC, one dead time per phase) does:

```
board, 2 A (too little)      dead time A 0.53  B 0.70  C 0.62 us (+-0.12)  left 69 mV
board, 3 A                   dead time A 0.80  B 0.87  C 0.87 us (+-0.05)  left 95 mV
board, 4 A                   dead time A 0.78  B 0.84  C 1.00 us (+-0.04)  left 110 mV
dead time 0.2 us longer      dead time A 0.95  B 1.02  C 1.05 us (+-0.06)  left 105 mV
instant switching            dead time A 0.55  B 0.70  C 0.68 us (+-0.04)  left 93 mV
motor R x2, L x0.6           dead time A 0.68  B 0.80  C 0.76 us (+-0.04)  left 71 mV
no dead time                 dead time A -0.10  B -0.03  C -0.02 us (+-0.04)  left 105 mV
no eddy currents             dead time A 0.71  B 0.75  C 0.87 us (+-0.05)  left 104 mV
no noise                     dead time A 0.72  B 0.78  C 0.84 us (+-0.02)  left 41 mV
phase B +0.3 us dead time    dead time A 0.82  B 1.16  C 0.89 us (+-0.05)  left 99 mV
start angle 115 deg          dead time A 0.81  B 0.91  C 0.94 us (+-0.04)  left 84 mV
start angle 178 deg          dead time A 0.69  B 0.79  C 0.83 us (+-0.05)  left 102 mV
start angle 258 deg          dead time A 0.83  B 0.87  C 0.95 us (+-0.04)  left 82 mV
start angle 3 deg            dead time A 0.73  B 0.76  C 0.87 us (+-0.05)  left 109 mV
start angle 344 deg          dead time A 0.82  B 0.85  C 0.92 us (+-0.05)  left 100 mV
```
- Not covered: learning the Hall order (the sector angles are given), current gain errors (go straight into R and L).

## 2026-12-28: #139 dead time of each phase and two current sensors, virtual bench only

`motor_id.c` now solves 9 terms: one dead time per phase and the placement of the Halls (needed: with Halls up to 3 deg
off, the dead time of a phase was wrong by up to +-0.5 us without it, +-0.12 us with it). 4.2 KB of flash, 4.6 KB of RAM.
The level of the dead time comes from the still test, the differences between phases from the free wheel test.
199 random motors (`./motors`), 3 A, ADC step 30 mA, median error (90 %):

| | R | L | flux | dead time | one phase (5..95 %) | Halls (5..95 %) |
|---|---|---|---|---|---|---|
| three currents | 1.1 (2.4) % | 4.7 (11.2) % | 0.5 (1.0) % | 0.3 (0.8) % | +-0.12 us | +-0.15 deg |
| two currents | 1.6 (2.9) % | 6.2 (12.7) % | 0.4 (1.0) % | 0.4 (1.1) % | +-0.13 us | +-0.16 deg |
| two, phase B +0.3 us | 1.6 (3.0) % | 5.9 (12.4) % | 0.5 (1.0) % | 0.3 (1.0) % | +-0.14 us | +-0.17 deg |
| two, B +0.3 us, zeros wrong by 0.1 A | 1.6 (3.0) % | 6.0 (12.4) % | 0.5 (1.0) % | 2.4 (6.7) % | -0.21..+0.13 us | +-0.18 deg |

`./bench` (two currents, F103 6427):

```
model: R 0.198 (motor 0.190 + transistor 0.008), Ld 0.358, Lq 0.430 mH, KV 17.17, dead time set 0.625 us
board, 3 A                 R 0.2060 ( +4.0 %)  L 0.379 mH (-11.8 %)  KV 17.20 ( +0.2 %)  dead time 0.81 us (A 0.87 B 0.77 C 0.74)  Halls +0.9 -0.6 -0.4 deg  left 128 mV  peak 3.3 A
board, 2 A (too little)    stopped: 3
board, 4 A                 R 0.2020 ( +2.0 %)  L 0.388 mH ( -9.7 %)  KV 17.21 ( +0.3 %)  dead time 0.83 us (A 0.80 B 0.79 C 0.92)  Halls +0.7 -0.3 -0.4 deg  left 150 mV  peak 4.6 A
start angle 3 deg          R 0.2065 ( +4.3 %)  L 0.384 mH (-10.7 %)  KV 17.20 ( +0.2 %)  dead time 0.81 us (A 0.74 B 0.88 C 0.88)  Halls +0.5 -0.5 -0.0 deg  left 117 mV  peak 3.4 A
start angle 115 deg        R 0.2056 ( +3.8 %)  L 0.401 mH ( -6.6 %)  KV 17.13 ( -0.2 %)  dead time 0.81 us (A 0.76 B 0.91 C 0.83)  Halls +0.6 -0.4 -0.2 deg  left 110 mV  peak 3.3 A
start angle 178 deg        R 0.2053 ( +3.7 %)  L 0.415 mH ( -3.4 %)  KV 17.10 ( -0.4 %)  dead time 0.81 us (A 0.82 B 0.79 C 0.82)  Halls +0.7 -0.1 -0.6 deg  left 127 mV  peak 3.3 A
start angle 258 deg        R 0.2056 ( +3.8 %)  L 0.395 mH ( -8.2 %)  KV 17.14 ( -0.2 %)  dead time 0.81 us (A 0.79 B 0.81 C 0.87)  Halls +0.8 -0.6 -0.3 deg  left 102 mV  peak 3.5 A
start angle 344 deg        R 0.2065 ( +4.3 %)  L 0.372 mH (-13.5 %)  KV 17.14 ( -0.2 %)  dead time 0.81 us (A 0.86 B 0.68 C 0.85)  Halls +0.8 -0.1 -0.8 deg  left 110 mV  peak 3.3 A
no noise                   R 0.2054 ( +3.8 %)  L 0.399 mH ( -7.3 %)  KV 17.20 ( +0.2 %)  dead time 0.82 us (A 0.83 B 0.78 C 0.83)  Halls +0.6 -0.2 -0.4 deg  left 71 mV  peak 3.4 A
no eddy currents           R 0.2060 ( +4.0 %)  L 0.422 mH ( -1.9 %)  KV 17.12 ( -0.3 %)  dead time 0.81 us (A 0.84 B 0.70 C 0.87)  Halls +0.6 -0.2 -0.4 deg  left 99 mV  peak 3.5 A
dead time 0.2 us longer    R 0.2059 ( +4.0 %)  L 0.405 mH ( -5.9 %)  KV 17.23 ( +0.4 %)  dead time 1.03 us (A 1.15 B 0.84 C 0.96)  Halls +1.0 +0.1 -1.1 deg  left 116 mV  peak 3.4 A
instant switching          R 0.1984 ( +0.2 %)  L 0.391 mH ( -9.0 %)  KV 17.24 ( +0.4 %)  dead time 0.66 us (A 0.58 B 0.84 C 0.65)  Halls +0.5 -0.1 -0.4 deg  left 131 mV  peak 3.3 A
no dead time               R 0.1986 ( +0.3 %)  L 0.381 mH (-11.4 %)  KV 17.25 ( +0.5 %)  dead time -0.00 us (A 0.00 B 0.03 C -0.05)  Halls +0.7 -0.5 -0.2 deg  left 119 mV  peak 3.5 A
phase A +0.3 us            R 0.2057 ( +3.9 %)  L 0.382 mH (-11.1 %)  KV 17.19 ( +0.1 %)  dead time 0.98 us (A 1.12 B 0.68 C 0.98)  Halls +0.1 +0.3 -0.5 deg  left 114 mV  peak 3.2 A
phase B +0.3 us            R 0.2060 ( +4.0 %)  L 0.384 mH (-10.8 %)  KV 17.07 ( -0.6 %)  dead time 0.89 us (A 0.91 B 0.97 C 0.78)  Halls +1.0 -0.3 -0.7 deg  left 118 mV  peak 3.3 A
phase C +0.3 us            R 0.2059 ( +4.0 %)  L 0.380 mH (-11.6 %)  KV 17.19 ( +0.1 %)  dead time 0.89 us (A 0.85 B 0.72 C 1.14)  Halls +1.0 -0.2 -0.8 deg  left 101 mV  peak 3.3 A
phase B +0.1 us            R 0.2060 ( +4.0 %)  L 0.380 mH (-11.7 %)  KV 17.17 ( -0.0 %)  dead time 0.84 us (A 0.84 B 0.90 C 0.77)  Halls +0.8 -0.5 -0.3 deg  left 119 mV  peak 3.3 A
motor R x2, L x0.6         R 0.3960 ( +2.1 %)  L 0.219 mH (-14.9 %)  KV 17.21 ( +0.2 %)  dead time 0.82 us (A 0.80 B 0.91 C 0.75)  Halls +0.5 -0.3 -0.2 deg  left 93 mV  peak 4.6 A
wheel held (must fail)     stopped: 3
all in limits
```

0.3 us on one phase shows, 0.1 us does not. A difference between the two dead times of the SAME leg (high side / low side)
cannot be seen if the three legs have it: it moves the three phases together.

## 2026-12-28: #139 does the bus current help? Scale of the current sensors found with it, virtual bench only

Same test and board model as above (3 A, two phase sensors), plus the mean bus current of each PWM period. PC study
(not in motor_id.c; scripts: project files, arbres-sindy/courant-bus). Bus current = sum of duty x phase current: fitting
it on the free wheel test gives the scale of each phase sensor against the bus sensor. Bus current up to 0.6-0.9 A in the
free wheel test. Four start angles per line; bus sensor with 60 mA noise, 20 mA step, 50 mA zero error, 0.5 ms filter.

| real scale A / B | found A | found B | R without (gap) | R corrected by the scale of A |
|---|---|---|---|---|
| 1.00 / 1.00 | 1.006-1.012 | 1.008-1.011 | +4 % | +5 % |
| 1.10 / 1.10 | 1.105-1.119 | 1.100-1.117 | -4 to -5 % | +5 to +7 % |
| 0.90 / 0.90 | 0.902-0.907 | 0.899-0.906 | +14 to +15 % | +3 to +4 % |
| 1.05 / 0.95 | 1.055-1.061 | 0.957-0.963 | -0 to -1 % | +5 to +6 % |

- The gap left (+4-5 %) is the one of the rounded dead time, the same with right sensors.
- The filter of the bus sensor must be known: ignored, the scales are 4 to 6 % high; assumed 0.3 ms instead of 0.5, 2 %.
  Without knowing it: means over 32 ms, same precision for the common scale, +-3 % for one phase.
- An error of the bus sensor goes straight into the result (+2 % on it: scales 2 % low). It replaces two (or three) sensor
  scales by one, it does not remove the need of one right reference.
- The still test alone is not enough (bus current too small, phase B carries half the current of A).
- Phase sensors 35-43 % high (F103 board before its calibration): the 3 A test is then really 2.2 A, refused (too little).
- To check on the board: what the F103 bus current input really reads (mean or a sample inside the period), its filter.

## 2026-12-28: #139 calculation time of the motor measurement on the F103

GD32F103 board 3946, USB only, no motor, 64 MHz, env `motorid_cost_f103` (371ae6a, cloud build 52283989713), tool
`tools/motorid_cost_read.py`. The board replays computed readings; two runs identical, same check sum as the PC build
(0x7651d4c3: every result bit for bit equal). One PWM period = 62.5 us.

| part | mean | longest |
|---|---|---|
| `mid_period`, still test (interrupt) | 6.20 us | 6.97 us |
| `mid_period`, free wheel (interrupt) | 7.09 us | 8.89 us |
| `mid_poll` (main loop), per period | 7.23 us | 2.87 ms in one call, for 387 periods (24.2 ms) |
| `mid_finish` (once, at the end) | 1.35 ms | |

- Free wheel: 14.3 us per period in all, 23 % of the period. Calculation only: ADC, PWM registers and interrupt entry not
  counted. STM32F103 not measured (slower flash, about 1.5 times longer in the 26/12 tests).
- Board left on this firmware, no motor console: reflash before any motor test.

## 2026-12-28: #139 bus current inputs of the F103 mainboard at rest (GD32F103 3946, USB only)

Env `bus_current_f103` (27bf2b0, cloud build 52285291716), tool `tools/bus_current_read.py`, reads only, no motor, no supply.
Two runs, same values. PC1 = right motor, PC0 = left motor (EFeru defines.h: so PC0, called "other phase, not verified" in
the 17/12 noise tests of #106, is the left bus current). mA with 50 steps per ampere (EFeru config.h), not measured here.

| input | zero (steps) | sd of one reading | sd of means of 16 | drift in 60 s (means of 10 s) |
|---|---|---|---|---|
| PC1 bus, right | 2021 | 0.3-0.9 (6-18 mA) | 0.08-0.14 (2-3 mA) | 0.02 |
| PC0 bus, left | 1994-1995 | 0.4-1.0 (8-19 mA) | 0.11-0.17 (2-3 mA) | 0.03 |
| PC4 / PC5 phases, right | 2453 / 2433 | 0.4-1.4 | 0.11-0.29 | 0.03 (PC4) |

- Zero near the middle: reads both signs. Sampling time (1.5 to 239.5 cycles) changes nothing.
- The pull-up / pull-down check says nothing: the ADC reads near 0 on the four inputs both ways (pins not in analog mode).
- VREFINT reads 1492 to 1503 with an sd up to 6: not usable as a reference with these settings.
- Still unknown, needs current: real scale, filter, noise while the transistors switch, mean or instant in the period.
- Board left on this firmware, no motor console: reflash before any motor test.

## 2026-12-28: #139 the motor measurement as a class of the library (HallMotorCharacteriser), simulation only

Arduino-FOC fork, branch claude/project-thread-5y0bt2, 99657d3 (on dev ae7b3ad): `src/characterisation/`. A class apart: it takes the
library's BLDCDriver, CurrentSense and HallSensor, no motor object. Real library on the simulated board of Arduino-FOC-sim (dev
dd4aef2), low-side current sense, 16 kHz. Run: `test_native/motorid/library/run.py --lib ../Arduino-FOC --sim ../arduino-foc-sim`.
Same integer calculation as src/motorid; new: it finds alone the gains of its current loop, the delay between a duty cycle and the
current, the order and the position of the halls (field turned slowly one turn, both ways). About 6 s on the wheel.

| case | R | L | KV | peak |
|---|---|---|---|---|
| hub wheel, perfect board | +0.2 % | -2.8 % | +0.1 % | 3.4 A |
| F103 board and its wheel, 3 A, 12 cases (start, wires swapped, 2 or 3 sensors, 45 us of calculation, noise x2, 2 A...) | -0.4 to +0.3 % | -8 to -1 % | -0.3 to +0.5 % | 2.3-4.2 A |
| same, sensor A reads +5 % | -4.8 % | -6 % | +0.4 % | 3.8 A |
| run(), one step per 1, 2, 4 PWM periods | -0.4 to -0.1 % | -7 to -2 % | +0.2 to +0.5 % | 4.2 A |
| run(), one step per 8 periods | +0.5 % | -27 % | +0.9 % | 4.4 A |
| run(), ADC times of an F103 | -0.4 % | -8 % | +0.2 % | 5.3 A |
| gimbal motor (5 ohm, 2 mH, KV 100), 0.3 A | -1.4 % | -5 and -15 % (light) | +0.2 and +2.7 % | 0.4 A |

- For comparison, characteriseMotor() of the library on the same perfect hub wheel: R +39 %, L -22 % (known bug of the simulator suite).
- Dead time 0.87-0.88 us for 0.625 set + 0.2 of switching. R is better than in bench.cpp (+4 %) only because this simulated board
  does not round the dead time near 0 A (coss 0): expect the +4 % on a real board.
- Refused with the driver off: wheel held, driver off, sensor not wired, inverted or swapped (3.4 A at most). Loaded gimbal motor:
  refused too, although nothing is wrong (it turns too slowly in 0.3 s).
- Not good: gimbal motor at 0.6-1 A (voltage at its limit): L up to 2 times too low, KV up to 13 % low, no warning.
- Size of the class alone: 6.2 KB flash (Cortex-M3, -Os), 1 KB RAM + 4 KB during the measurement. Time on a board not measured: the
  integer part is the one timed above, currents and voltages in float are added; one step per 2 or 4 PWM periods leaves the time.

## 2026-12-28: #139 calculation time of the class HallMotorCharacteriser on the F103

GD32F103 board 3946, USB only, no motor, 64 MHz, env `hallchar_cost_f103` (75927ff, cloud build 52287907555, class of the fork
Arduino-FOC pinned in the env), tool `tools/hallchar_cost_read.py`. Driver and current sense replaced by the same float
calculations written to memory; ADC and timer registers and interrupt entry not counted. Two runs identical, same check sum as
the PC (0x5b014f41). One PWM period = 62.5 us.

| part | mean | longest |
|---|---|---|
| `step()`, free wheel | 48.9 us | 67.7 us |
| `step()`, other phases | 42.9 to 50.2 us | 73.7 us (end of the rest) |
| of which currents in amperes, voltages (library, float) | 29.9 us | |
| `poll()`, free wheel, per step | 7.2 us | 2.97 ms in one call, for 374 steps |
| `poll()`, end of the voltage steps / halls / test | 91 / 0.02 / 1.3 ms | |

- 56 us per step in all in the free wheel, against 14.3 us for src/motorid (raw integers, no library): the float conversions of the
  library take 30 us. One step per PWM period does not fit at 16 kHz (longest steps above 62.5 us); one step per 2 periods does
  (45 % of the time). In simulation 2 periods give R -0.1 %, L -7 %, KV +0.3 %. STM32F103 not measured.
- Board left on this firmware, no motor console: reflash before any motor test.

## 2026-12-28: #138 second F103 power stage in the virtual bench (`circuit=1`): running and characterisation tests

Simulation only, nothing run on a board. simfw key `circuit=1` (off by default, F103 only), model Arduino-FOC-sim 9acd037.
Two unequal dead times per leg, 0.66 us before the high side and 1.27 us before the low side (reference: 0.825 us both),
and the bootstrap diode charge (0.09 uC). Motor side R 0.180 Ohm (reference 0.198). Without the key the traces are
identical to the byte (2 rad/s at id 0 and 0.5, 5 rad/s) and 400 random motors are bit identical.

**Caveat**: the values were chosen on the static vectors and on the +2 rad/s records (id 0 and -0.5). Only -2 rad/s,
id +0.5 and 5 rad/s are independent checks. The dead times come from a circuit simulation, not from the scope.

Running, compared with the board records of 16 and 17/12 (3 seeds):

| | board | reference | circuit=1 |
|---|---|---|---|
| gap to the board, current ripple h2-h8, +2 rad/s | (own scatter 13-15 mA) | 25-26 mA rms | 17-18 |
| same, -2 rad/s (not used for the choice) | | 26 | 18-19 |
| same, id +0.5 A (not used for the choice) | | 19-20 | 15-16 |
| 3rd harmonic across, +2 / -2 rad/s | 0.026 / 0.025 A | 0.006 / 0.005 | 0.027 / 0.028 |
| 6th harmonic across, +2 rad/s | 0.044 A | 0.024 | 0.033 |
| 6th harmonic at 5 rad/s, across / along (1.4 turn) | 0.051 / 0.043 A | 0.039 / 0.029 | 0.038 / 0.019 |
| 2x speed line, +2 rad/s | 0.039 rad/s | 0.026 | 0.027 |
| stalls per pass at +0.5 / -0.5 rad/s | 4-9 | 6.0 / 6.3 | 4.7 / 4.3 |

- Better: 3rd harmonic, about a third of the ripple gap at 2 rad/s. Not better: 6th harmonic at 5 rad/s (worse along),
  2x speed line, mean voltage (0.586 V board, 0.600 / 0.601). No stall at +-1 rad/s on both.
- Dead-time compensation 0 / 0.25 / 0.409 / 0.55 V, true current ripple in mA rms. 2 rad/s: reference
  26.1 / 20.4 / 20.6 / 23.8, circuit=1 30.9 / 31.0 / 32.4 / 34.5 (no gain: the 3rd harmonic stays). 5 rad/s: 42.4 / 33.7 / 34.2 / 41.7
  and 40.3 / 34.4 / 38.7 / 44.2. True speed ripple unchanged.

Characterisation (two seeds where two values are given):

| method | true ref / circuit=1 | reference | circuit=1 | board |
|---|---|---|---|---|
| charac_run R seen by the inverter | 0.198 / 0.180 Ohm | 0.196 / 0.197 | 0.202 / 0.201 (+12 %) | 0.197 |
| charac_run KV, wheel coasting | 17.17 | 17.20 / 17.29 | 17.20 / 17.23 | 17.14 |
| charac_run KV, open loop | 17.17 | 17.02 / 17.00 | 16.89 / 16.88 | 16.87 |
| charac_run L, open loop | 0.358-0.430 mH | 0.259 / 0.245 | 0.216 / 0.198 | 0.401 |
| charac_run dry friction | 0.177 Nm | 0.177 / 0.176 | 0.173 / 0.172 | 0.174 |
| charac_run inertia | 0.0057 kg m2 | 0.0058 | 0.0057 | 0.0056 |
| 8 current levels + zigzag (`XXC2,2`), R | 0.198 / 0.180 | 0.197-0.200 | 0.178-0.180 | |
| same, Ld / Lq | 0.358 / 0.430 mH | 0.353-0.369 / 0.408-0.438 | same range | |
| characteriseMotor(), library as pinned, 0.8 V, R | 0.198 / 0.180 | 0.61-0.65 | 0.66-0.70 | |
| same with the formula fix, 0.8 / 1.0 V | | 0.46 / 0.37 | 0.50 / 0.38 | |
| src/motorid 3 A / 4 A, R error | | +4.0 / +2.0 % | +9.7 / +5.1 % | |
| src/motorid, dead time | 0.825 / 0.965 us (mean) | 0.81-0.83 | 0.85-0.89 | |

- KV, friction and inertia hold on both. `XXC2,2` is the only one that gives R right on both. charac_run and motorid
  read R too high with circuit=1; for motorid it is the diode charge (without it +3.9 %).
- characteriseMotor() is wrong on both: the dead time dominates at these voltages.
- Unequal dead times shared by the three legs are not visible from the motor side (motorid: same result with equal ones).
  Only the scope can show them.
- Possible reason for the board reading R higher than motor + MOSFET, and KV lower in open loop: hypothesis only, the
  static vectors were used to choose the values. Open-loop L gets further from the board.

## 2026-12-28: #134 from the phase voltages to the compare registers, library against lighter ways (GD32F103 3946 and ESC1, USB only)
Envs `pwmcost_f103` (64 MHz) and `pwmcost_esc1` (170 MHz, 4 flash wait states), f21fc6f, build 52296728048, SimpleFOC dev ae7b3ad, -Os,
`tools/pwmcost.py`. Real registers of TIM1, no pin connected, main output off, counter stopped (checked after each call). Interrupts
masked. 512 voltage triples, some over the limits. 2 runs per board, same cycles. Each line adds to the one before.

| | F103, us | ESC1, us | compare values against dev |
|---|---|---|---|
| dev: setPwm + _writeDutyCycle6PWM | 28.80 | 2.81 | |
| one division (780c5fb) | 23.23 | 2.61 | same |
| + pointers to the three compare registers | 22.72 | 2.41 | same |
| + PWM period kept as a float (8.1 / 0.026 and converted) | 20.84 | 2.23 | same |
| + outputs of a phase switched only when its state changes | 18.52 | 1.29 | same |
| + volts to ticks in one product | 13.94 | 1.11 | same |
| + limits on the integers | 7.36 | 1.13 | same |
| with SVPWM centring, from alpha and beta: dev | 41.94 | 4.16 | |
| same, centring in float, one product | 27.12 | 1.39 | same |
| same, all in integers after two float products | 7.34 | 1.21 | 6 of 1536 differ, 1 tick of 2000 at most |

- Not counted: change of the supply voltage, of the limit or of a phase state (none during the test). The checks for them are counted.
- Not a library version: dc_a / dc_b / dc_c are not updated by the last four ways, and only the hardware 6PWM of the STM32 is covered.
- The 3946 keeps pwmcost_f103 (no motor console): reflash before any motor test. ESC1 back on esc1_vbus (51961204404).

## 2026-12-28: #134 lighter driver and current sense of the bench firmware, and #139 with them (GD32F103 3946 and ESC1, USB only, no motor)
`lib/testbench/src/fast_driver.h` (FastDriver6PWM) and `fast_current_sense.h` (FastLowsideCurrentSense): derived from the library's
classes, library not modified. Off by default in the bench firmware (`-D BENCH_FAST_PWM`, `-D BENCH_FAST_CS`; envs `perf_fastpwm_f103`,
`perf_fastio_f103` compile, not flashed). Every run done twice, same cycles.

Driver, `pwmcost_*` fdee0b3, build 52301284545, phase voltages to registers:

| | F103, us | ESC1, us | compare values against dev |
|---|---|---|---|
| library dev | 28.77 | 3.21 | |
| FastDriver6PWM, ticks per volt recalculated in each call | 10.12 | 1.20 | same |
| ticks per volt calculated once (`fixSupply()`) | 5.08 | 0.95 | same |
| with SVPWM centring: library dev | 41.91 | 4.15 | |
| centring of the motor in float, FastDriver6PWM | 23.16 | 1.44 | same |
| sine PWM in the motor, centring by the driver (`center_phases`) | 16.84 | 1.42 | 69 of 1536 differ, 1 tick at most |

- 20000 random supplies, limits, voltages, phase states: 708 of 60000 compare values differ, 1 tick at most; output enables always the same.
- dev on the ESC1 reads 2.81 us in the entry above, 3.21 here: same code, other build (cause not looked for).

Current sense, two phases, F103, `hallchar_fast_f103` 076eae5, build 52304420508:

| | us |
|---|---|
| library, ADC registers | 13.81 |
| library, values kept by the ADC interrupt | 15.41 |
| FastLowsideCurrentSense | 3.89 |
| same, `fixCalibration()` (no check of the zeros and gains) | 3.36 |
| `raw16()`, no float | 0.47 |

- Largest gap with the library over the 4096 ADC steps: 0.15 mA (1 step = 29.8 mA). First version 10.17 us: memcmp() was a real call.
- STM32F1 only; other families, the ESC1 included, keep the library's function.

HallMotorCharacteriser (#139), `step()` on its simulated wheel, 62.5 us per PWM period, `tools/hallchar_cost_read.py`:

| | mean, free wheel | longest | of which currents and voltages |
|---|---|---|---|
| calculations of the library in memory (entry above) | 48.94 | 73.70 | 29.91 |
| real library classes (`hallchar_lib_f103`, 3046c3c, build 52303334548) | 60.45 | 107.70 | 41.72 |
| lighter driver and current sense (076eae5) | 31.88 | 59.39 | 13.31 |
| same without float (`hallchar_raw_f103`, 3046c3c) | 14.75 | 46.64 | 2.00 |

- The library with its real classes is slower than the first measurement said: the search of the pin and the registers were missing there.
- `poll()` (main loop) adds 7.2 us per step. Longest steps are at the end of a phase (rest: means in float); the others stay under 34 us (lighter)
  and 17 us (no float) in the phases without such a step.
- Results: identical with the library and the lighter classes (check sum 0x5b014f41). Without float R 0.19758 / 0.19767, L 0.4088 / 0.4103 mH,
  KV 17.213 / 17.198. Not counted: interrupt entry, ADC registers.
- "Without float" needs the two virtual conversions added to the class: Arduino-FOC fork fef1d49 (claude/project-thread-htsb29), pinned by the env.
- The 3946 keeps hallchar_fast_f103 (52304420508), no motor console: reflash before any motor test. ESC1 on esc1_vbus (51961204404).

## 2026-12-28 (evening): #139 the board measures its own motor, variants of SINDy (model only, no board)
Motor model of the simulator (`plant.cpp`), F103 6427 board and wheel, 3 A. Error on R / L against the model.
- **Finite switching term**: the still test of `src/motorid` now has 5 currents (1, 2/3, 1/2, 1/3, 1/4 of the level) and fits
  v = R i + dead time - Q / i, as `fit_deadtime` of charac_run.py does above its knee. 0.64 s instead of 0.4 s.

  | R error | before: median, 90 % below | now: median, 90 % below |
  |---|---|---|
  | wheel + F103, 40 noise draws | +3.7 %, 4.3 | +0.2 %, 1.7 |
  | circuit board (`circuit`), 40 | +9.4 %, 9.9 | +0.1 %, 1.9 |
  | random motors and boards, 125 / 126 measured of 160 | +5.0 %, 13.4 | +0.1 %, 1.8 |
  | 199 motors, instant switching (`motors`), abs. error | 1.1 %, 2.4 | 1.3 %, 3.3 |
  | same, noise x3 | 1.2 %, 2.9 | 2.0 %, 5.5 |

  More noise when the term is not needed. The dead time found is 4-6 % above td + tsw on the model.
- **Margin** (`r_margin`, new output): 2 sigma from the scatter of the steps. R is inside for 90-95 % of the cases. Errors of the
  current gain are not in it.
- **Ensemble SINDy** (fits on random parts of the test): same margins as the plain formula within 10-25 %, same values. Not kept.
- **SINDYc writing** (change of current explained by the voltage) for L: median -2.9 % instead of -10.5 % on the wheel, -4.5 instead
  of -11.0 on the circuit board; random motors with a margin under 5 %: 90 % below 8.6 % instead of 16.4 %, but it leaves 81 motors
  of 114. Without that limit, up to 43 % off. Part of the gain is two errors that cancel (without eddy currents: +1.4 % / -4.3 %). Not in the board code.
- Limit: the model has the same 1 / i shape as the fit. On the real 6427 board the same shape gave R 0.186 on 16/12 for 0.155 with
  the LCR meter, so another error remains there. Calculation time on the F103 not measured again.

## 2026-12-28 (night): #139 new inductance test, and the measurement replayed on the ngspice circuit (simulation only)
- **Inductance**: 0.25 s of small pulses across (+-1/4 of the current, 1.25 ms each) while 3 A hold the wheel; L = (sum of voltage - R i)
  / change of current, signed by the pulse. Replaces the value of the free wheel fit, which was too low for three reasons: noise correction
  of a board with two current sensors (1.5, should be 2: about 2 %, fixed), eddy currents of the model (about 6 %), the rest not found (2-3 %).

  | L error | before: median, 90 % below | now: median, 90 % below |
  |---|---|---|
  | wheel + F103, 40 noise draws | -9.5 %, 12.5 | +0.6 %, 2.1 |
  | circuit board (`circuit`), 40 | -9.0 %, 11.6 | +2.7 %, 4.1 |
  | random motors and boards, 125 / 126 measured of 160 | -11.8 %, 18.0 | +1.5 %, 5.5 |
  | 199 motors, instant switching, abs. error | 4.7 %, 11.2 | 1.3 %, 2.5 |

- **ngspice** (3 legs, bus, sense amplifiers, motor without eddy currents; 3 sets of parts fitted on 28/12; `src/motorid` computes the duty
  cycles; shorter still test: 2 series of steps instead of 8, no 0.8 s wait):

  | error, sets 0 / 1 / 2 | before | now |
  |---|---|---|
  | R | +15.5 / +18.1 / +9.7 % | +6.4 / +8.4 / +1.3 % |
  | L | -15.3 % (set 0, 0.57 s of free wheel) | +1.6 / +3.7 / +1.4 % |

  R stays too high there: the loss of a leg still grows from 1.5 to 3 A (0.97 -> 1.03 us, set 0), which a resistance also does. The
  +0.2 % of the entry above comes from a model with the same 1 / i shape as the fit. Sense amplifiers: 0 to +3 % of the R error.
- Tried and dropped: only one leg switching (two stay low): R -9 % with a line, -38 % with 1 / i on the circuit; instrumental variable
  and eddy current term in the free wheel fit: L still 4-9 % low.
- `bench`: all in limits, L now checked (5 %). Whole measurement 3.2 s. Time on the F103 not measured again.

## 2026-12-28 (night, 2): #139 resistance without the switching loss, Ld and Lq (simulation only)
- **R**: at 3 A, the legs switch in one PWM period out of two (all low sides on in the other, twice the voltage in the first). Half the loss,
  same R: R i = 2 x V(half) - V(all), whatever the shape of the loss. No timer change. The 5 currents stay for the loss itself (`still`).
- **Ld**: same small pulses as for Lq, along the 3 A (1.5 to 3 A), 0.25 s more. Whole measurement 3.4 s. The loss that changes with the current
  is taken out of both; the pulses of both signs are now in equal number (one was counted only in the voltage: about 0.5 % too high).

  | error | wheel + F103, 40 draws: median, 90 % below | random, 125 of 160 | ngspice, sets 0 / 1 / 2 |
  |---|---|---|---|
  | R | +0.0 %, 0.6 | 0.0 %, 0.8 | +0.7 / +3.0 / +0.9 % (entry above: +6.4 / +8.4 / +1.3) |
  | Lq | -0.6 %, 1.6 | -0.2 %, 2.4 | +0.7 / +2.8 / +0.2 % |
  | Ld | -0.2 %, 1.1 | +0.1 %, 1.2 | +0.2 / +2.5 / +0.6 % |

- Set 1: about +2 % comes from the simulated sense amplifiers (with the true current R is +0.5 % there). A gain error of the current sensors goes straight into R, Ld, Lq.
- ngspice runs shortened (2 series of steps, 0.075 s per pulse test, reading noise 0.02 A instead of 0.063).
- The trick works only at high current: from one current alone, on the circuit, R is +0.5 % at 3 A, +0.4 to +2.5 at 2 A, +9 to +16 at 1 A
  (the loss of one switching is then not the same in both).
- A current zero wrong by 0.1 A gives about 3 % on R at 3 A: zeros at rest first.
- Margin of R 0.8 % (was 1.7 %), R inside for 91-92 % of the cases. Time on the F103 not measured again.

## 2026-12-28 (night, 3): #77 #99 SINDy on the ripple of the F103 6427: 2x speed line, 6th harmonic of the current (recorded data and simulation, no board run)
Sparse regression on a list of candidate terms. Board records: 16/12 (`trace_6427fix`, `cmp_grid`, `cmp_t16`), 17/12 (`xj_*`, `swab_*`), 13/12 for
+-5 rad/s. Scripts and figure: project files `ondulations-sindy/`.

**2x speed line.** Hall edge times against the measured iq integrated through the wheel inertia; candidates at 1x, 2x, 3x: hall placement, torque of the
angle only, torque proportional to iq / id, edge error that follows the direction. Phases: cos(2 theta - phase).

| term at 2x | board, +-2 and +-5 rad/s | nominal model (2 seeds) | defect added to the model -> found |
|---|---|---|---|
| hall placement | 0.69 deg @ 61, +-0.04 | 0.62-0.67 @ 66-73 (in the profile) | hea 2.0, hdb -1.5: edges within 0.1 deg (2 checked) |
| torque proportional to iq | 2.9 % @ -12, +-0.3 | 0.3-0.6 %, +-0.3 | A reads +5 %: 2.8 % @ 31 (theory 2.8 @ 30) |
| torque proportional to id | 1.7 % @ 84, +-0.4 | 0.2-0.3 % | same run: 2.4 % @ 124 |
| torque of the angle only | 6.5 mNm @ 111, +-1.2 | 1.4-1.8 mNm, +-1.2 | 6 mNm @ 50: 5 mNm @ 59 |

- The iq and id terms have the signature of a current read unequally on the phases. **It belongs to the board, not to the motor**: with motor wires A / B
  swapped it stays at the same place in the board's frame (3.1 % @ -5, +-0.5; a motor cause would move to -108). The hall term moves with the motor (0.77 @ -15,
  expected -14). Free coasts of 16/12: the 3 line back-EMFs are equal within 0.7 %.
- Size as an A / B gain difference: 3.8 % (A reads higher) plus a cross term of 1.9 %. Independent: static vectors with the AMC module 17/12 ~3.7 %,
  same module at 5 rad/s 5 % (+-2), at 10.9 rad/s 0 % (+-2: disagrees), multimeter 16/12 2.7 %. The cross term is NOT confirmed (static ~0).
- Put back in the model (gain 3.8 %, cross -0.0194, cog2 6.5 mNm ncog2 30 cogph2 -0.367; 3 seeds), velocity 2nd harmonic [rad/s], vector distance to the board in brackets:

| | board | model | + gain | + torque | + gain and torque | + all three |
|---|---|---|---|---|---|---|
| +2 | 0.039 | 0.026 (0.014) | 0.033 (0.008) | 0.034 (0.016) | 0.035 (0.012) | 0.035 (0.008) |
| -2 | 0.036 | 0.026 (0.016) | 0.022 (0.016) | 0.033 (0.009) | 0.033 (0.005) | 0.034 (0.003) |
| +2 swapped, not used in the fit | 0.038 | 0.026 (0.013) | 0.031 (0.011) | 0.032 (0.008) | 0.037 (0.002) | 0.038 (0.003) |
| -2 swapped, not used in the fit | 0.027 | 0.029 (0.003) | 0.023 (0.005) | 0.033 (0.010) | 0.029 (0.009) | 0.026 (0.006) |

- No single term does it: each one alone helps one direction only, which is why they were ruled out one by one on 17/12 (#77).
- Limits: hall placement and fixed torque are separated only by the +-5 rad/s runs of 13/12 (older firmware, larger zero error). iq torque and friction that
  varies with the angle look the same at constant speed. With 6 edges per electrical turn, 2x and 4x are mixed. The 1x of the swapped runs (0.12-0.13, model 0.04) is not touched
  by this. On 17/12 runs not used in the fit, the two torque terms lower the unexplained share of the edge scatter only from 0.560 to 0.546: most of it is jitter.

**6th harmonic of the current.** Mean over the electrical angle of command + compensation - motor voltage = loss of the 3 legs, regressed on functions of each
leg's current (6 conditions: +-2 rad/s, id 0 / +-0.5 A; board: 4 more runs at id 0).
- The part of the loss that does not change sign with the current: board +36 / +36 / +18 mV at 0.1 / 0.2 / 0.4 A (0 at 0.6), `circuit=1` +31 / +34 / +17, reference
  model -5 / -3 / -1. Unequal dead times and bootstrap charge, as in the ngspice leg, are needed (its values had been fitted on part of the same records).
  Distance to the board of the 3rd harmonic of the current: 14 -> 4 mA.
- 6th harmonic: 13 -> 12 mA only. Sharper knee (`circuit=1 coss=1.2e-9`): 14 -> 7 mA at id 0 but 10 -> 21 at id +-0.5 A. No loss that depends only on the
  leg's current does both. A difference between rising and falling current appears (57 mV at 0.1 A, model 36), about 2 sigma: a lead, not a result.
- Control: 2 % of 5th harmonic added to the back-EMF is found at 2.1 %; not selected on the board.
- Trap: the commanded voltage must not be a candidate, it already contains the loss and "explains" everything.

## 2026-12-28 (night, 4): #99 rehearsal of the A / B gain correction at +-2 rad/s (simulation only), and a correction of the entry "night, 3"
Model with the three causes of "night, 3" (T), and the same without any reading error (N, only the fixed torque), 6 seeds of 22 s per direction. Firmware as now, or
with CS_SHUNT 0.011005 / 0.011183 instead of 0.0108 / 0.0114 (takes out the 3.8 %), or the error doubled (0.010595 / 0.011617).

| | 2x line +2 / -2 [rad/s] | torque share proportional to iq at 2x (edges, 12 runs) |
|---|---|---|
| T, firmware now | 0.035 / 0.034 | 3.0 % @ -14, +-0.24 |
| T, corrected | 0.032 / 0.036 | 2.0 % @ -52 (the unconfirmed cross term stays) |
| T without the cross term: now -> corrected | 0.037 / 0.030 -> 0.033 / 0.033 | 2.1 % @ 26 -> 0.1 % |
| T, error doubled | 0.041 / 0.033 | 4.7 % @ 5 |
| N, now -> corrected | 0.033 / 0.032 -> 0.029 / 0.036 | 0.2 % -> 1.9 % @ -144 |

- Expected change of the line: -0.003 at +2, +0.002 at -2. Scatter of the line between two 20 s runs: 0.002 (model), 0.0003-0.0019 (board, 3 runs). **Not readable on one run**; the edge analysis sees
  it (board error of the share: +-0.4 % on 8 runs, +-0.5 % on 4).
- **The change of the line proves nothing on the cause**: it is about the same with N. Only the share left after the correction tells, and a fault with the same signature would pass too.
- Direct check, rehearsed on the model: open loop vector with the current in by A and out by B (wheel still, 1.26 A, both signs, target 0.2793 and 0.0698 rad): |A| / |B| read 1.0377 (put in: 1.0389),
  0.999 without the error. One sign alone is not enough: the zero error of the reading does not cancel.
- **Correction of "night, 3"**: the measured iq was averaged per hall sector, which hides part of its 2x ripple and lowers the share by about 1 %. With iq placed every 10 deg the model
  gives back what was put in (3.0 for 2.95, 0.2 for 0). Board, redone: share 3.9 % @ -6 +-0.3 (was 2.9 @ -12), swapped wires 3.1 % @ -1 +-0.5, fixed torque 4.9 mNm +-1.2 (was 6.5),
  hall placement unchanged. The A / B gain error is then about 5.7 % from the edges against 3.7 % static: say 4 to 6 %.

## 2026-12-28 (night, 5): #99 A / B current difference: gain or dead time? (simulation and recorded data) and two corrections of "night, 3" and "night, 4"
- A dead time gap between legs changes the real current, and the board reads that change. Only a reading error separates the torque from the measured current, which is what the edge fit sees.
- Model, no reading error, 6 seeds per direction at +-2 rad/s, share of the torque proportional to iq at 2x (+-0.23 %): no gap 0.2 %; A +0.2 us and B -0.2 us 0.3 %; opposite sign 0.3 %;
  the 3.8 % gain error (with the cross term) 3.0 %. Board 3.9 % +-0.3. **A dead time gap does not give the board's signature**, even at 0.4 us (19/12 rough bound: about 0.2 us).
- Board against the AMC1301 module (same current in both), fit gain + sign(current): static vectors 17/12, sign terms -21 and -19 mA +-4 on A and B: no A / B difference.
  5 rad/s: -13 +-12 / +8 +-9 mA, 10.9 rad/s: 0 +-13 / -3 +-9 mA: not significant.
- 5 % at 5 rad/s against 0 % at 10.9: +5.2 +-1.8 and -0.3 +-1.8 %, 2.2 sigma apart, peak currents close (0.48 and 0.60 A). Tells nothing about gain or dead time.
- **Correction 1: the "~3.7 % static" of "night, 3" does not hold.** A reads above B by 0.6 % with the module gains as they are (k 1.035 / 1.041, entry of 17/12) and by 2.4 % +-0.9 when the
  module channels are balanced with ia + ib + ic = 0. The direct measurements therefore give 1 to 3 %, the edges 4 to 6 %: the size is not settled.
- **Correction 2: the standstill check of "night, 4" needs phase C unplugged.** With C connected, part of the current goes through it and a dead time gap changes the ratio: gap of 0.2 us, no gain
  error: read 0.983 or 1.014 (true currents 0.985 / 1.016); 0.4 us: 0.968. With C unplugged A and B carry the same current.

## 2026-12-28 (night, 6): #99 do the causes of the ripple explain the F103 motor characterisation? (simulation only)
`tools/charac_run.py` (real time server, --imax 1.1 --dt-imax 1.5 --coast-id 0.74, open loop --imax 1.5) on `simfw_f103_cal`, one cause at a time. Two seeds for R and KV coasting, one for friction and
open loop. R = the tool's fit, shunt included (board 0.1966 = 0.1855 + 0.0111). `dt_f103_6427_cal` board values of 14 and 16/12.

| | R fit [Ohm] | KV coasting | KV open loop | dry friction [Nm] |
|---|---|---|---|---|
| board | 0.197 | 17.14 | 16.87 | 0.174-0.177 |
| reference model (true R 0.198, KV 17.17) | 0.196 / 0.194 | 17.10 / 17.13 | 17.00 | 0.176 |
| + A / B gain error 3.8 % | 0.203 / 0.203 | 17.18 / 17.19 | 17.03 | 0.177 |
| + gain error and cross term | 0.198 / 0.198 | 17.16 / 17.19 | 17.07 | 0.177 |
| + fixed torque 6.5 mNm at 2x | 0.197 / 0.195 | 17.14 / 17.15 | 17.01 | 0.177 |
| halls perfectly placed, no jitter | 0.195 / 0.196 | 17.17 / 17.11 | 17.02 | 0.177 |
| unequal dead times alone (tasym) | 0.195 / 0.193 | 17.34 / 17.17 | 17.04 | 0.174 |
| circuit=1 (true R 0.180) | 0.202 / 0.201 | 16.83 / 17.34 | 16.86 | 0.173 |
| circuit=1 + all | 0.199 / 0.199 | 17.23 / 16.76 | 16.88 | 0.173 |
| both gains 4 % low | 0.205 / 0.204 | | | |

The reference model has 0.035 Ohm added to fit the board, so R was also run with only motor + shunt (0.155 + 0.011 = 0.166):

| true R 0.166 | R fit |
|---|---|
| reference power stage | 0.164 / 0.164 |
| circuit=1 | 0.188 / 0.187 |
| circuit=1 + gain error | 0.191 / 0.190 |
| board | 0.197 |

- **R: of the 0.031 Ohm the board reads above motor + shunt, circuit=1 gives 0.022, the A / B gain error 0.003 (0.008 on the reference stage), 0.006 is left.** Halls and fixed torque: nothing within the seed
  scatter (0.002). The unequal dead times alone: nothing; the R error comes with the rest of circuit=1 (diode charge, knee, slower edges; not separated here).
- The 0.006 left is within what the unsettled scale of the currents allows (4 % on both gains = 0.009) or a real resistance (traces, connector): not separated.
- **Open loop KV 16.87: circuit=1 gives it (16.86-16.89 with the runs of the afternoon), the ripple causes do not.** Coasting KV, friction: unchanged by all of them. Open loop L (0.401 on the board): not explained,
  0.19-0.31 on the model.
- Not independent for R: the values of circuit=1 were chosen on the board's static vectors, the same kind of measurement. Open loop KV was not used for that choice, nor was the motor's own R. The fit of circuit=1 itself asked for R 0.180,
  not 0.166.
- Check for the bench: `XXC2,2` gives the true R on both power stages (0.178-0.180 / 0.197-0.200 this afternoon). On the board: about 0.17-0.18 if circuit=1 is right, about 0.197 if the resistance is real.

## 2026-12-28 (night, 7): #7 dead-time compensation with the leg's own loss curve instead of the current sign (simulation only)
Trial on a copy of Arduino-FOC 5cfdabf (one voltage per leg read in a curve against the phase current setpoint, instead of the ramp +-D over DT; not published). Two power stages, both F103 gen 1: `circuit=1`, and
the ngspice leg table put straight in the plant (best fit of the leg circuit, ideal switches). Curve = the loss of the stage, with its constant part removed (a voltage common to the three legs does nothing).
Wheel 6427, calibrated currents, PI 0.2 / 0.3, 3 seeds. Classic = D 0.367, DT 0.277 (what charac_run gives for the board). Files: project folder f103-carte-circuit/compensation-courbe.

True current ripple, harmonics 2-8 of the electrical turn [mA rms], `foc_current`:

| | circuit=1, 1 / 2 / 5 rad/s | ngspice leg, 1 / 2 / 5 rad/s |
|---|---|---|
| none | 29 / 32 / 39 | 32 / 37 / 43 |
| classic | 32 / 41 / 49 | 37 / 46 / 52 |
| curve | 19 / 14 / 30 | 20 / 9 / 21 |

- 2 rad/s, classic with D 0.33-0.41 and DT 0.1-0.7: 31 at best on circuit=1, 34 on the ngspice leg: never clearly under "none". -2 rad/s: same as +2 for every case.
- **Wheel speed ripple: no change** in `foc_current` (35-40 mrad/s at 2 rad/s in all cases).
- Which part of the curve helps, 2 rad/s: symmetrical part only (same loss for both current signs) 16 / 18; whole curve 14 / 9. So most of the gain is the shape against the current; the difference between the two signs
  adds the rest. One constant value per MOSFET cannot do it: its part common to both signs cancels between legs.
- Wrong curve (circuit=1, 2 rad/s): +15 % 19, -15 % 11, curve of the reference stage 19, currents read with the 3.8 % A / B error 18; measured current instead of the setpoint 15 (total ripple with the noise 69 instead of 44).
  Curve of circuit=1 used on the ngspice leg: 11. Curve cut to 11 points 14 / 10, to 7 points 17 / 14.

No current reading (`estimated_current`, R and KV exact, limit 1.5 A), 2 rad/s, true iq 0.380 A:

| | circuit=1: ripple, estimated iq | ngspice leg |
|---|---|---|
| none | wheel does not start | wheel does not start |
| classic D 0.367, DT 0.277 | 56 mA, -18 % | 66 mA, -13 % |
| classic DT 0.1 / 0.4 | 53 / 47 mA, -62 / +10 % | 54 / 59 mA, -58 / +14 % |
| curve | 18 mA, +10 % | 17 mA, 0 % |
| curve of the other stage | | 41 mA, +19 % |

Speed ripple harmonics there: 22 mrad/s classic, 9 curve.

Characterisation with the compensation on (charac_run fit, 2 seeds for R, one for KV):

| | circuit=1 (true R 0.180) | ngspice leg (true R 0.163) | KV open loop (true 17.17) |
|---|---|---|---|
| none, tool's own loss model | 0.202 / 0.199 | 0.201 / 0.201 | 16.89 / 17.00 |
| classic | 0.221 / 0.221 | 0.212 / 0.212 | 17.07 / 17.07 |
| curve | 0.177 / 0.178 | 0.162 / 0.162 | 16.86 / 17.06 |

- **R becomes right within 2 % with the curve.** Open loop KV: no clear gain.
- Limits: the curve is known exactly here, taken from the model itself. A curve measured by the board will be less exact (the +-15 % and "other stage" lines give the order of the loss). The ngspice leg is a different calculation but was fitted
  on the same board data. Same curve on the three legs. The curve depends on the bus voltage and slightly on the duty cycle: not tried. Calculation time on the F103: not measured. Nothing tried on a board.

## 2026-12-28 (night, 8): #7 a formula instead of the loss curve (simulation only)
Same runs as "night, 7" (2 rad/s, 3 seeds), the curve replaced by a formula fitted on it (-1.3 to 1.3 A, more weight under 0.45 A, constant common to the legs free). True current ripple h2-8 [mA], circuit=1 / ngspice leg.

| formula, i = phase current | fit rms [mV] | with current reading | `estimated_current`: ripple, iq error |
|---|---|---|---|
| classic ramp D 0.367, DT 0.277 | | 41 / 46 | 56 / 66, -18 / -13 % |
| U tanh(i / a) | 46 / 46 | 24 / 28 | 34 / 39, +1 / -9 % |
| **U i / (abs(i) + a)**, U 0.43 / 0.45 V, a 0.13 / 0.12 A | 42 / 40 | 17 / 20 | 32 / 29, +11 / 0 % |
| same, shifted by 0.034 A | 34 / 28 | 18 / 14 | 46 / 35, +7 / -4 % |
| same, another a for each sign | 21 / 19 | 17 / 14 | 37 / 34, +15 / +6 % |
| U (i - s) / sqrt((i - s)^2 + a^2) | 41 / 37 | 17 / 15 | 40 / 35, +1 / -11 % |
| i > 0: max(U - k / i, -m); i < 0: min(-U + q / abs(i), -m) | 13 / 16 | 12 / 10 | 22 / 30, +11 / 0 % |
| curve | 0 | 14 / 9 | 18 / 17, +10 / 0 % |

- The 2-value formula keeps most of the gain with the two settings the library already has (a voltage and a current), but not the same numbers. The 4-value one is as good as the curve with current reading.
- Calculation time not measured (one division per phase). Formulas fitted on the known curve; not tried on a board.

## 2026-12-28 (night, 9): #7 the formula in the library, lowest speed of the observer, and the 14/12 board test was void
**Library trial**: candas-agent/Arduino-FOC branch claude/project-thread-lou55e, 195329a, on 5cfdabf: the ramp of `setPhaseVoltage` becomes `deadtime_compensation * i / (abs(i) + deadtime_comp_threshold)`. No PR. `calibrateDeadtimeCompensation()` not adapted.
Checked with the simulator firmware built on it, 2 rad/s, 3 seeds: ripple h2-8 17.7 / 19.3 mA (circuit=1 / ngspice leg), 31 / 29 mA in `estimated_current`: same as "night, 8". Compensation off: output files byte-identical (6 of 6).
Size, cloud build 52388365371, envs `dtcost_*`: F103 26300 -> 26244 bytes, G431 25592 -> 25524 (-56 / -68). Calculation time NOT measured: flash `dtcost_ramp_*` / `dtcost_formula_*` and read with tools/dtcost_read.py (USB only, no motor).

**Lowest speed with the MXLEMMING observer driving the motor** (simulation, scratch command, not in the bench firmware): start on the halls at 3 rad/s, hand over to the observer, slow down in 2 s, then 15 s. True R and KV given to the observer, currents read, 2 seeds.
Observer error p95 [deg el.], "stops" = wheel does not hold the speed, circuit=1 / ngspice leg:

| rad/s | 2 | 1.5 | 1 | 0.8 | 0.65 | 0.5 | 0.4 | 0.3 |
|---|---|---|---|---|---|---|---|---|
| none | 45 / 47 | stops | stops | - | - | stops | - | stops |
| classic D 0.367, DT 0.277 | 18 / 13 | 18 / 15 | 21 / 17 | 24 / 20 | 27 / 21 | stops / 25 | stops | stops |
| classic, wider ramp DT 0.4 | 6 / 6 | 7 / 9 | 11 / 13 | 14 / 17 | 17 / 21 | 22 / 26 | 26 / stops | stops |
| **formula** | 4 / 7 | 5 / 7 | 6 / 10 | 8 / 12 | 9 / 13 | 12 / 18 | 17 / 22 | stops / 63, uneven |

- Lowest speed held on both stages: none 2, classic 0.65, classic with DT 0.4 0.5, formula 0.4 rad/s. Error about 3 times smaller than classic on circuit=1, 1.4 to 2 times on the ngspice leg.
- Backwards (1 seed): 0.5 held by the formula on both stages, by the classic on the ngspice leg only; 0.3 held by neither.
- Fragile: formula voltage 15 % too high or too low (circuit=1): 1 rad/s held (p95 21 / 19), 0.5 lost, so no better than the classic one. R 10 % high, 3 % / 3 % A / B gain changes or +-20 mA offsets: 0.5 still held (12 to 15).
- Light load 0.2 N.m: classic 0.5, formula 0.3.
- Limits: values fitted on the simulated stage itself; standstill start not tried; the wheel is slowed down from a running state; no board.

**The 14/12 board test of XV (observer voltage corrected) was void.** trace_run.py never sent `XV0`, and the firmware keeps XV until the next flash, so every "without" run after an XV run had it too. Evidence:
- loop time tells whether XV is on: 665 us in the only two "none" runs made first after a flash, 736 us in the later "none" runs and in all none + XV runs. Same for shape: 732 / 676 us first after the flash, 850 later. Ramp at 1, 2 and 5 rad/s: same times with and "without" (840 / 842 / 848).
- those two real "none" runs have the bias read then as "first run after a flash": +37.4 and +35.5 deg, against +7 with XV. The model gives +35 without compensation.
- replaying the order on the model (D0, 1 rad/s none, XV, then none at 1 / 2 / 5 rad/s): +36, +2.5, then +2.6 / +1.0 / -0.3 without `XV0`; +35 / +23 / +12 with `XV0`.
So on the board, at 1 rad/s, correcting the voltage removes about 30 deg of observer error (2 runs without, 4 with, same day; +7 left, hall frame included). At 2 and 5 rad/s there is no board run without XV. Ramp and formula alone: no valid board data on the observer.
Also: the two runs where the wheel kicked backward with the physical shape (simplefoc-work#75) are the only two shape runs without XV. The formula is close to that shape, so its first start on a board must keep the speed guard of trace_run.py.
trace_run.py now sends `XV0` before the `--sensor` commands.

## 2026-12-28 (night, 8): #139 the board compares its own legs: current gains, resistance and loss of each phase (simulation only, asked by Candas)
`src/motorid/leg_id` (new), `test_native/motorid/legs.cpp`. One phase open (both MOSFETs off), 3 A through the two others: both sensors see the same current. Six directions of 60 degrees, 3.6 s, wheel aligned by
the current; per direction 3 A, 3 A with one switching period out of two, 1.5 A. Two sensors are enough. Integer code in the PWM interrupt: 2.3 KB flash, 0.8 KB RAM (Cortex-M3, -Os).
- Gains: ratio of the two readings, both directions (the zero errors go out). Resistance and loss: a pair gives the sum of two legs, three pairs give each leg. The common part of the shifts and the common scale of the sensors
  cannot be seen.
- Motor model, 100 boards at random (gains +-15 %, dead times +-0.3 us, shifts +-0.15 us, zeros +-40 mA, half with two sensors): gain error 90 % below 0.1 % (max 0.12), loss below 0.04 us, shift below 0.03 us,
  resistance of a phase below 1.9 % (max 2.7).
- ngspice, whole F103 board, rotor held, no added noise, waits shortened; truth = currents and node voltages of the circuit:

| board | gains found (true) | rest |
|---|---|---|
| equal legs | 0.9999 1.0001 1.0000 (1 1 1) | loss 1.04 us on each leg |
| other MOSFETs on leg B (13 instead of 8 mOhm, other gate) | 0.785 1.215 (0.784 1.216) | loss of B +0.05 us, true about +0.06 |
| amplifier of A +5 % on a resistor (3.45 % on the gain), 20 mOhm more in phase C | 1.0156 0.9844 (1.0169 0.9831) | 21 mOhm more found in C |
| all legs different, three sensors | 0.768 0.921 1.311 (0.768 0.921 1.312) | |

- The F103 board reads its currents on the low side MOSFET: a replaced MOSFET changes the gain of its phase (B reads 1.55 times A here), much more than its dead time.
- Trap seen on the circuit only: the node of the open leg floats and its sensor reads full scale (55 A): its reading must be left out of the overcurrent test, and 4 periods more after the leg is closed again.
- Limits: a wheel with almost no friction (0.02 Nm) is still swinging after 0.4 s: resistance and loss wrong, gains right; `scatter` tells (10 us instead of 0.1). A MOSFET gains about 0.4 % of resistance per degree:
  the ratio holds only if A and B heat alike. The hardware must open one leg with the high side output held off and the low side output held at its off level (compare value 0, CCxE on, CCxNE off, OSSR on: `PHASE_HI`
  with duty 0 in SimpleFOC). `PHASE_OFF` releases both pins, and the low side input of this board is active low: not checked on a board.
- Independent way, wheel turning (free wheel test of motor_id, regression with one more term, R i + L di/dt of the current error, R and L given): 22 runs, half gap A / B 0, +-2, 5 %: right within +-1 % (one sigma), that is
  +-2 % between A and B; dead time per phase +-0.13 us. Agrees with the still test, 20 to 40 times less exact.
- What a correction brings (true angle, 0.46 Nm load, 2 rad/s, 16 kHz loop, torque ripple rms, speed ripple):

| board | nothing | gains corrected | gains and loss per leg |
|---|---|---|---|
| good | 1.0 %, 4 mrad/s | same | 0.8 %, 2 |
| A / B 4 % apart | 1.6 %, 24 | 1.0 %, 4 | 0.8 %, 2 |
| A / B 15 % apart | 4.9 %, 90 | 1.0 %, 4 | 0.8 %, 2 |
| leg B +0.3 us | 1.1 %, 6 | 1.1 %, 6 | 0.8 %, 2 |
| B 1.6 times A, +0.2 us (MOSFET replaced) | 14.6 %, 274 | 1.0 %, 5 | 0.8 %, 2 |

  With a 2 kHz loop: same order, floor 2.1 % / 12 mrad/s, 1.3 % / 6 with the loss of each leg. Hall errors left out: they stay whatever the correction.
- `motor_id`: a wheel starting just opposite to phase A could stay there and jump during the still test (seen once: R -14 %, margin announced 14 %). It now goes through another angle first: 0.2 s more, 3.6 s in all.

## 2026-12-29: how much torque ripple is left in the audible band, before and after each improvement (simulation only, asked by Candas, no issue)
F103 6427 model, `circuit=1`, A reads 4 % high, board noise 0.063 A real, `foc_current`, loop 505 us (536 with compensation), current PI 100 Hz with its 0.32 ms filter. Tool: test_native/benchfw/audible_ripple.py, 2 seeds, 4 s per run.
Libraries 5cfdabf, 195329a (formula, D 0.43 DT 0.13), drivers 1f67e02. Classic D 0.367 DT 0.277. 16 kHz = SimpleFOC run every period, move() 1000/s. Average = noise / 2.5.
Torque 100 Hz - 10 kHz [mNm rms] / A-weighted torque against the first line [dB]:

| | 0 (enabled) | 2 rad/s | 5 | 10 | 20 |
|---|---|---|---|---|---|
| today's firmware, no compensation | 2.3 | 5.7 | 7.4 | 14.8 | 21.5 |
| A / B gains corrected | 2.3 / 0 | 5.7 / 0 | 7.2 / 0 | 15.2 / 0 | 21.6 / 0 |
| classic compensation | 2.2 / 0 | 5.8 / 0 | 8.2 / +1 | 12.9 / 0 | 22.2 / 0 |
| formula | 2.2 / 0 | 5.5 / 0 | 6.8 / 0 | 9.7 / -2 | 21.4 / 0 |
| current filter 1 ms | 1.5 / -6 | 4.3 / -4 | 7.0 / -3 | 16.6 / 0 | 24.1 / 0 |
| 10 readings averaged | 1.0 / -7 | 2.5 / -7 | 5.2 / -5 | 13.7 / -1 | 20.7 / 0 |
| current loop at 16 kHz | 1.0 / -6 | 2.3 / -7 | 4.9 / -5 | 12.8 / -2 | 19.1 / -1 |
| 16 kHz + formula + gains | 1.0 / -6 | 2.2 / -7 | 3.8 / -6 | 5.9 / -6 | 15.5 / -3 |
| same + average | 0.4 / -14 | 1.1 / -14 | 3.2 / -10 | 5.6 / -7 | 15.6 / -3 |

- **Up to 5 rad/s the current reading noise dominates** (noise 0: -15 dB at 2 rad/s, -7 at 5, -2 at 10, 0 at 20). At 10 rad/s the dead time takes over, at 20 dead time and hall angle together (all three + perfect halls: -7 dB instead of -3).
- The formula alone brings nothing below 10 rad/s: its harmonics are then below 100 Hz. With a 0.4 Nm load at 10 rad/s: formula -5, all three -9.5 dB.
- Gains: only a line at twice the electrical frequency (under 100 Hz up to 20 rad/s). One MOSFET replaced (A x1.55): torque under 100 Hz 26-30 mNm instead of 11-20, audible band unchanged. Felt rather than heard.
- **The integer firmware (branch claude/project-thread-d4txu6, 61da1a7) has no current filter in its settings (`cur_filter_us` 0): against SimpleFOC at 500 us it gives +2.7 dB at rest, -1.6 at 2 rad/s, -1.2 at 5.** With 318 us: -6.0, -6.5, -4.9, -1.4 and +1.4 dB
  (0, 2, 5, 10, 20 rad/s), as SimpleFOC at 16 kHz up to 10 rad/s. At 20 it is a little worse. Set the filter before its first motor run.
- Same ranking on the reference power stage (`circuit=0`) and with back-EMF harmonics h5 0.6 %, h7 0.3 %: within 1.2 dB.
- Limits: torque, not sound. Cogging, radial forces and the resonances of the wheel are not in the model; the noise is taken white. The 1 ms filter takes phase margin from the 100 Hz current loop: its step response was not checked. The PWM line at 16 kHz does not improve.

## 2026-12-29: #77 6th harmonic of the current on the F103 6427: a small error of the leg loss plus the back-EMF shape (recorded data and simulation, no board run)
Scripts: project files `ondulations-sindy/harmonique-6`. Data: AMC1301 captures of 17/12 (`adc_sync_v5_173151`, `adc_sync_v15_173344`, 120 ms at 0.4 us, no dead-time compensation), +-2 rad/s records of 16 and 17/12, scope coasts of 16/12.

**1. Real switching instants of the legs, motor turning.** The phase current makes a step at each group of edges; the step gives the delay of a leg against the mean of the three (noise about 1 mA = 0.02 us).
Delay at the rising edge + delay at the falling edge does not depend on the commanded duty. Checked on the simulator: dead times 0.825 / 0.825 us and coss 3.0 nF found back at 0.83 / 0.83 / 3.0; `circuit=1` (0.66 / 1.27, 2.8 nF) at 0.57-0.68 / 1.16-1.28 / 2.6-3.3.

| | before the high side | before the low side | node capacitance | part of the delays not explained, 5 / 11 rad/s (of 0.42 us) |
|---|---|---|---|---|
| board, best fit | 0.42-0.55 us | 1.25-1.35 us | 1.7-1.9 nF | 0.09 / 0.11 us |
| reference stage | 0.825 | 0.825 | 3 | 0.42 / 0.41 |
| `circuit=1` | 0.66 | 1.27 | 2.8 | 0.12 / 0.21 |

- **The unequal dead times of a leg, so far only a circuit simulation (#138), are confirmed on the board**, without a scope on the gates. Equal dead times explain nothing of these delays.
- No difference between rising and falling current: the lead of 28/12 is dropped.

**2. Stage refitted on the +2 rad/s current records only** (id 0, +-0.5): dead times 0.52 / 1.0 us, coss 1.7 nF, qboot 0.1 uC, R 0.29 seen by the inverter. The same capacitance comes out of both data sets. These values, fitted without the AMC captures,
explain them better than `circuit=1` (0.09 / 0.14-0.16 us left). The high R is not the winding (0.155 Ohm by LCR): a turn-on that comes later as the current rises (about 0.2-0.3 us/A) looks the same and is weakly supported by the captures (#138).

**3. Back-EMF shape.** Scope coasts, 4 runs: h5 +0.55 %, h7 -0.14 % in the model's convention (sin + h5 sin 5 + h7 sin 7), same sign on the 3 line voltages and in both directions.

| 10.9 rad/s, voltage limit reached, true current [mA @ deg] | h3 across / along | h6 across / along | h6 distance to the board |
|---|---|---|---|
| board | 62 @ 85 / 23 @ -21 | 67 @ -97 / 84 @ 143 | |
| reference | 10 @ -151 / 6 @ -129 | 55 @ -91 / 25 @ 135 | 61 of 108 |
| refitted stage | 53 @ 81 / 21 @ -7 | 43 @ -79 / 15 @ 145 | 75 |
| reference + back-EMF shape | 4 / 3 | 68 @ -93 / 68 @ 117 | 37 |
| refitted stage + back-EMF shape | 55 @ 80 / 20 @ -3 | 53 @ -87 / 53 @ 124 | 42 |

The shape was measured on 16/12 and set aside on 21/12 because it changes little at 2 rad/s. At 11 rad/s the voltage limit is reached, the current loop can no longer correct it. The 3rd harmonic is given by the unequal dead times alone.
The 5 rad/s capture (1.4 electrical turn) cannot be compared: the model scatters by about 30 mA from run to run. The 5 rad/s h6 comparisons of 21 and 28/12 are therefore not conclusive.

**4. +-2 rad/s**, distance to the board of the 6th harmonic (board 28-32 mA, scatter 2), rms of 6 cases: reference 12.1, `circuit=1` 10.5, refitted stage + back-EMF shape about 8 (7.8 on the 3 cases at -2 rad/s not used in the fit, 8.5 on the fitted ones).
**What is left is small: 4-6 mV on a leg loss of about 365 mV.** The current loop is soft there (about 0.6 Ohm), so 6 mV of error make 10 mA. Not explained further. id +0.5 at +2 rad/s stays the worst case (12 mA).

**5. What lowers it.** True 6th harmonic [mA], back-EMF shape included, `circuit=1` / refitted stage, 2 seeds:

| dead-time compensation | 2 rad/s | 5 rad/s |
|---|---|---|
| none | 27 / 30 | 42 / 40 |
| ramp D 0.367, DT 0.277 | 37 / 41 | 53 / 51 |
| formula U 0.43, a 0.13 (simplefoc-work#7, chosen before) | 5 / 8 | 16 / 13 |
| formula U 0.38, a 0.09 | 3 / 4 | 11 / 8 |

- Limits: one motor, one board, one capture at 11 rad/s; identical legs assumed; several settings fit almost as well (dead times, R and capacitance compensate each other). The simulator profiles are unchanged. Nothing tried on a board.

## 2026-12-29: #138 `circuit=1` of the virtual bench: measured back-EMF shape added, refitted stage values rejected (simulation and recorded data, no board run)
Before putting the stage refitted for the 6th harmonic of the current (#77, entry above) into the simulator, it was checked on data not used for that fit: static vectors of the board (8 points, 0.24-1.29 A) and R / dead-time step of charac_run (board R 0.197 Ohm, Ud 0.367 V, i0 0.126 A).

| stage | static vectors, rms error | charac R | Ud | i0 |
|---|---|---|---|---|
| reference | 25 mV | 0.200 | 0.362 | 0.095 |
| `circuit=1` | 15 mV | 0.200 | 0.380 | 0.119 |
| refitted (R 0.29) | 34 mV | 0.349 | 0.277 | 0.086 |
| refitted, R 0.25 | 25 mV | 0.300 | 0.283 | 0.090 |
| refitted, R 0.21 | 51 mV | 0.252 | 0.288 | 0.093 |

- **The refitted values are rejected**: they describe the current while turning a little better but the board at standstill clearly worse, whatever R. `circuit=1` keeps its values.
- So the dead times read on the phase currents (0.42-0.55 / 1.25-1.35 us) confirm that they are unequal, not the exact values: the scope on the gates still decides.
- **Added to `circuit=1`: h5 +0.55 %, h7 -0.14 %.** Distance of the 6th harmonic to the board: 11 rad/s 67 -> 43 of 108 mA (4 runs, scatter 8-14); +-2 rad/s 10.5 -> 9.6 of 30 mA (within the scatter).
  Characterisation unchanged: R 0.201, Ud 0.379, KV 17.07 (16.83 and 17.34 without), tc 0.173, B 0.0031.
- Checks: 11 s run (2, 15, -2 rad/s), traces identical byte for byte between main and this change without `circuit=1`, and with `circuit=1 h5=0 h7=0`. `circuit=1 h5=0 h7=0` gives back the results logged before this entry.

## 2026-12-29: #102 three STM32 current sense defects found on the simulator, seen on real boards (USB alone, no motor, no supply)

Library dev ae7b3ad. Found by Arduino-FOC-sim PR 69 (the library's STM32 code on simulated registers), then checked on two boards.
- **ESC1, generic STM32G431 code, motor timer TIM2 (no repetition counter)**, 25 kHz, envs `adcusb_dev` / `adcusb_irq` (commit 76e6de5,
  build 52469493050), `tools/dacloop.py`. "Sensor" = the board's DAC3 through OPAMP1 on PA2: 0 V at the top of the count (low sides on), 2.5 V
  at 0 (high sides on). Controls good (0 and 1000 of 1000 readings high for a constant signal). 50000 readings per line:

| duty cycles written | without option, run 1 | run 2 | with SIMPLEFOC_STM32_ADC_INTERRUPT |
|---|---|---|---|
| never | 0 wrong, 0 changes of side | 0, 0 | 24795, 25032 |
| by the library, at any instant | 24614, **2942** | 24970, **2995** | 24951, 25065 |
| by the library, far from the ends of the count | 0, 0 | 50000, 0 (side left by the line above) | 25008, 25037 |
| in the registers at any instant, without UDIS | 0, 0 | 50000, 0 (same) | 25049, 25108 |

  Without the option, only the library's writes near an end of the count change the side (UDIS holds back the update that starts the
  ADC, the one-in-two sorting then keeps the wrong half): 5.9 % of the writes, 2.4 to 2.6 % on the simulator with the same
  source file (its time per instruction is only estimated). With the option, one reading out of two is wrong whatever is written (not sorted).
- **GD32F103 3946**, env `pa0check_f103` (build 52468688846), `tools/pa0_check.py`: `_getADCChannelFromPinMap(PA_1)` gives 1, `(PA_0)` never
  returns (state unchanged after 8 s, the clock of the processor runs). PA0 is ADC channel 0, taken for "unknown channel".
- Not tried on a board: TIM3, TIM4, the first two defects on an F103. TIM1 / TIM8 have a repetition counter: not concerned.
- Two attempts without a result before: floats not printed and a reset during the run (52467671415); PWM pins read as sensors, the ADC sees
  30 to 60 mV on a pin driven by the timer (52468688846, control wrong, so its zeros say nothing).
- Left on the boards: ESC1 `adcusb_irq`, 3946 `pa0check_f103` (no motor console: flash before any session).

## 2026-12-29: #102 the timer and the ADC of two chips measured by themselves, reference for the simulated STM32 (USB alone)

Envs `adcraw_esc1` (STM32G431, 170 MHz) and `adcraw_f103` (GD32F103 3946, 64 MHz), `src/adcraw`: registers only, no library, TIM1 with its
outputs off. Builds 52472099542, 52472764372, 52473484055 (commits cd11e7d, fcaff1c, b7df5ed). The same file runs on the simulator.
- **Same on both chips and on the simulator**: end of the count that starts the ADC for RCR 0 to 3; 18 cases of UDIS held during 0 to 5 ends
  with RCR 0 to 2 (the repetition counter goes on and starts again at an update held back); RCR used from the next update; UG;
  a trigger during a sequence is lost; an injected sequence makes the regular one start again. ESC1: identical in 10 runs out of 10.
- **Simulator wrong**: DIR of a stopped centre-aligned timer cannot be written on the chips. Corrected in the simulator.
- Conversions (end of three, cycles): ESC1 228 / 772 / 7886 measured, sampling times 2.5 / 47.5 / 640.5; each more conversion as in the manual
  within 10 cycles. The input is read 2568 to 2578 cycles after the start for 2562 of sampling (ESC1).
- First instruction of the interrupt after the start of a conversion of 240 / 246 cycles: ESC1 292, 3946 286, simulator 330.
- **GD32F103 only**: a count written at its top while stopped (or at 0 after counting down) makes this end of the count at once, not one slope later.
- Three duty cycles written between UDIS on and off: ESC1 93 to 98 cycles, 245 with the caches of the flash emptied; 3946 94; simulator 119 (all with
  the reading of the clock). Of a slope of 3400 cycles: 3 to 7 %, the 5.9 % of lost starts seen above is inside.
- Not measured: instant of the reading on the 3946 (PA3 is loaded by the board, its pull-up moves it by 87 steps only), a real STM32F103.
- Run 2 of the ESC1 stopped once and changed 3 lines of UDIS. Probable cause: interrupts of the serial port inside a measurement; since b7df5ed the text is
  flushed first, 10 runs out of 10 complete.
- F103: an interrupt that clears its flag as its last instruction is entered twice (400 for 200); reading the register again cures it.
- Left on the boards: ESC1 `adcraw_esc1`, 3946 `adcraw_f103` (no motor console: flash before any session).

## 2026-12-29: cost of the serial port on the F103 board (USB alone, no motor, no issue yet)

GD32F103 3946, 64 MHz, 115200 baud, `HardwareSerial` of the STM32 core 2.12.0, `src/serialcost`, read with `tools/fixcheck.py --elf`. Builds 52479101843
(163c4cb: `serialcost_f103`, `serialcost_int_f103`) and 52480061084 (a965877: `serialcost_sfoc_f103`). Two runs each, same numbers unless said. The
received bytes are made inside the chip (pull of PB11 switched by TIM6 + DMA2): 394 of 400 as expected, the 6 others come before the first end of line.
- **Core, read in the source**: one interrupt per byte, no DMA, buffers of 64 bytes (63 usable), `write` waits when the buffer is full; priority 1. The
  tail of the buffer moves only when the whole block being sent is finished, so the wait is that of the block, not of one byte.
- **Receiving without pause**: 411 cycles (6.4 us) per byte, 7.3 % of the processor, + 64 cycles per byte for `available()` + `read()`.
  **Sending without pause**: 166 cycles (2.6 us) on average, 455 at the end of a block, 2.6 %. Both: 10.0 %, longest hole 841 cycles (13 us).
- **Same bytes received by DMA** (circular, 64 bytes, half and full interrupts of the HAL as in EFeru): 122 cycles per 32 bytes, below 0.1 %.
  EFeru has one more interrupt per frame (idle line), not measured.
- **Blocking**, buffer empty: 63 bytes 1065 cycles (17 us); 64 bytes 319000 (5.0 ms); 100 bytes 5.6 ms; 190 bytes 15.4 ms; one byte just after 63: 5.4 ms.
  `print(float, 4)` 3742 cycles (58 us), `print(int)` 723.
- **Loop of SimpleFOC dev ae7b3ad** (loopFOC + move + monitor + Commander, foc_current, no PWM nor ADC registers), 13113 cycles (205 us) alone:

| case | mean | longest |
|---|---|---|
| 100 commands per second, no answer / with the answer | +1.0 % / +2.2 % | 257 / 323 us |
| commands without pause, no answer (1439 per second) | +15 % | 259 us |
| `monitor()`, 7 values (82 characters), every 100 loops | +2.6 % | 624 us |
| same, every 10 loops | x 2.6 | 5.3 ms |
| same, at each loop | x 27 | 7.5 ms |

- **`Commander::run()` may not return**: it reads as long as bytes are available. Commands `T0.800\r\n` without pause and the default verbose mode: each
  `\r` prints a warning, the answers are longer than the commands, `write` waits, new bytes arrive meanwhile. `run()` came back only when the bytes were
  stopped (after 500 and 1500 ms; about 0.56 and 1.56 s missing from the table of the tool, because it falls in the 32 loops it does not count), and three commands out of
  four were lost (192 of about 720). With `\n` alone: longest loop 0.24 and 0.37 s. Without answers (`verbose` nothing) or at 100 commands per second: nothing.
- **All-integer firmware** (PR 71, 61da1a7), outputs off, controller disabled (interrupt of 274 cycles instead of 476): start of the PWM interrupt after the ADC 153 cycles
  in every case, longest 157 alone, 161 receiving, 160 sending, 304 both (+2.3 us, cause not looked for). Lines of 100 bytes without pause: the
  interrupt does not move (max 161), the main loop takes 9.5 ms.
- Not measured: a real STM32F103, a cable with noise, the motor running.
- Left on the board: 3946 `serialcost_sfoc_f103` (no motor console: flash before any session).

## 2026-12-29: #139 #7 all the compensations together, on boards that measure themselves (simulation only, asked by Candas)
`test_native/benchfw/compensate_all.py`, `test_native/motorid/selfcal.cpp`. Each board measures itself (leg_id, then motor_id with the gains just found), then the bench firmware runs with those values, not the true ones.
Library 195329a (formula) + patches/deadtime-per-leg.patch (one voltage and one constant offset per leg, trial), drivers 1f67e02, wheel 6427, loop 505 us (536 with compensation), current PI 100 Hz. Off: simulator output byte-identical to main (6 of 6).
Boards: 12 at random on `circuit=1`, 8 on the ngspice leg table. Assumed defects, not measured: common current scale +-5 %, A / B +-3 % each, dead time +-0.2 us and edge shift +-0.1 us per leg, halls 1 deg sd, zeros left +-15 mA,
R -10 / +20 mOhm; every 4th board one MOSFET replaced under A or B (reads x1.55). Median (worst) below.

**What the board finds** (ordinary boards, circuit=1 / ngspice leg): A / B ratio 0.07 (0.12) / 0.10 (0.13) %; R 2.9 (5.5) / 2.7 (5.2) %, nearly all from the common scale it cannot see: without it 0.3 (1.0) / 0.4 (0.9) %; KV 0.7 (1.0) / 0.6 (0.7) %;
halls 0.3 (0.7) / 0.2 (0.3) deg; formula voltage 7 (11) / 2 (5) % from the best fit. Voltage lost by the legs, 0.38 A: 357 -> 53 (86) / 393 -> 48 (58) mV left. One MOSFET replaced: ratio still 0.1 %, but the board cannot tell which sensor
is wrong and takes the mean: both read ~25 % high, R -23 %, real current and torque about 20 % low.

**Ordinary boards, circuit=1** (9). Current: true ripple, harmonics 1-8 [mA]; speed: harmonics 1-12 [mrad/s]; sound: A-weighted torque against "nothing" [dB]; floor: lowest speed held with the observer driving, ladder 2 / 1.5 / 1 / .8 / .65 / .5 / .4 / .3 rad/s.

| | current 2 / 5 / 10 rad/s | speed 2 / 5 / 10 | sound 2 / 5 / 10 | floor |
|---|---|---|---|---|
| nothing (true R, KV) | 53 / 65 / 96 | 57 / 23 / 15 | 0 | 2 (2) |
| gains | 51 / 64 / 94 | 57 / 24 / 15 | 0 / 0 / 0 | 2 (2) |
| formula | 47 / 58 / 89 | 57 / 23 / 14 | 0 / -1 / -3 | 0.65 (0.65) |
| hall table | 52 / 60 / 86 | 54 / 24 / 15 | 0 / 0 / 0 | 2 (2) |
| filter 1 ms | 55 / 71 / 106 | 56 / 23 / 16 | -4 / -2 / +1 | 2 (2) |
| **all, 0.32 ms** | 30 / 31 / 53 | 40 / 15 / 7 | 0 / -1 / -3 | 0.4 (0.65) |
| **all, 1 ms** | 32 / 33 / 58 | 40 / 15 / 8 | -4 / -4 / -3 | 0.4 (0.65) |
| all but the difference between legs | 37 / 49 / 72 | 59 / 24 / 14 | 0 / -1 / -3 | 0.65 (0.8) |
| all but the hall table | 33 / 38 / 61 | 42 / 14 / 8 | 0 / -1 / -2 | 0.4 (0.65) |
| all, defects known exactly | 31 / 32 / 52 | 42 / 15 / 8 | 0 / 0 / -2 | 0.4 (0.5) |

- ngspice leg (6): nothing -> all: current 50 / 59 / 73 -> 31 / 32 / 40, speed 49 / 19 / 12 -> 44 / 15 / 7, floor 2 (2) -> 0.5 (0.65), 1 ms -4 / -3 / -4 dB. Same order, except the speed ripple at 2 rad/s, which hardly moves.
- MOSFET replaced (3 + 2 boards): current at 2 rad/s 113 -> 30 / 111 -> 22, speed 96 -> 42 / 96 -> 11; here the gains do nearly everything (45 and 34 alone on circuit=1). Two of these 5 boards cannot hold 2 rad/s with the observer without compensation; with all, 0.3 to 0.65.
- **Is the measurement exact enough? Yes**: measured values do as well as the exact defects. The formula voltage stays under the 15 % that lost the gain on 28/12.
- **The difference between legs matters with the slow loop**: one voltage for the three legs leaves the speed ripple as it was. Correcting only the constant offsets gives 48 / 19 mrad/s at 2 / 5 rad/s, so both parts count. ("Little" in the 28/12
  entry was with a 16 kHz loop and the true angle.) The size of these differences on a real board is not known: the gain depends on it.
- Hall table: small and useful at 10 rad/s mostly (worst board 119 -> 69 mA).
- **Filter 1 ms, stability**: step of 0.7 A on d, overshoot 5 (7) % -> 8 (11) %, ngspice leg 5 (7) -> 11 (15). With the calculation time between reading and writing (`calc_us=350`, assumed; the simulator has none otherwise): 5 (6) -> 12 (14) %, 20 % on the
  board with a replaced MOSFET; with L 30 % lower too: 8 (10), 17 %. Always settles, in 8 ms at most. Phase margin by hand calculation, that delay in: 57 -> 45 deg; loop 1.5 times too strong: 33. A 2 ms filter: 35.
- **What is left with everything on**, 8 boards, one cause removed at a time, 2 / 5 rad/s, speed harmonics 41 / 15 mrad/s: zeros of the current sensors gone 24 / 11; reading noise 33 / 14; hall jitter 39 / 14; wheel bump 41 / 14; back-EMF shape 41 / 14;
  all these gone (only the error of the formula left) 13 / 7. Current 31 / 31 mA: zeros 24 / 29, all gone 21 / 25. So the zeros of the sensors come first, then the shape of the formula.
- Resistance seen by the running current loop (0.5 to 1.2 A): nothing +48 (51) %, all +1 (8) %.
- Limits: model only; same bus voltage (26 V) and temperature for the measurement and the run; the per-leg part is not in any published library; start from standstill without halls not tried; the full ngspice circuit was not run in closed loop, only its leg table.
  Raw results: project folder compensations-ensemble.

## 2026-12-29: #98 zero of the current sensors measured again before each start (simulation only, asked by Candas)
`test_native/benchfw/start_zero.py`, firmware command `XZS`. Boards, library and self measurement of the #139 entry above (`compensate_all.py`, seeds 0-11, so 3 of 12 have a MOSFET replaced);
sensor zeros assumed wrong by up to +-15 mA after the start-up calibration. `XZS` off: output and trace identical to main (3 of 3). Real mA everywhere.

**Error left after the new zero**, 12 boards x 2, rms of the mean per board (worst board) | scatter from one zero to the next:

| | 0.1 s | 0.2 s | 1 s |
|---|---|---|---|
| three phases at 50 %, driver enabled (as our F103 firmware at start-up) | 8.5 (17) / 6.4 | 8.2 (21) / 4.2 | 7.2 (19) / 2.4 |
| low sides always on | - | 3.0 (7.6) / 4.4 | 0.9 (1.9) / 2.4 |
| 50 % + measured leg offsets | - | 4.9 (14) / 4.5 | 4.0 (9.3) / 2.4 |

- **At 50 % the zero hides a real current**: edges that shift by up to +-0.1 us from leg to leg (assumed size) make a small DC voltage, so up to ~20 mA really flows while the firmware believes it is 0. Longer averaging does not help.
  Our F103 start-up calibration does the same. Corrected the same day (Candas' question): this is the choice of the bench firmware, not of the library. `LowsideCurrentSense::init()` sets 50 % but never
  enables the driver: after `driver.init()` alone the 6PWM phases are off (B-G431B-ESC1 example, our ESC1: no current, no such error); if `motor.init()` came before (DRV8302, Odrive examples), it has enabled the driver and the
  phases switch. The F103 / GD32 boards read the current on the low side MOSFET (~0.2 V off with the MOSFETs off), so bench.cpp enables the driver first. The numbers here are all for that case. Checked apart from the simulated firmware, by solving the three legs with their loss curves: same sign and size on the boards where it is large (board 1: 25 / -15 mA expected, 18 / -8 found;
  board 6: 8 / -14, 6 / -11), not on those under ~8 mA.

**Ripple of the speed** (harmonics 1-12) [mrad/s] / of the current [mA], median (worst):

| | 2 rad/s, 12 boards | 5 rad/s, 8 | 10 rad/s, 8 | ngspice leg table, 2 rad/s, 8 |
|---|---|---|---|---|
| nothing | 66 (109) / 56 | 28 / 69 | 18 / 97 | 57 (97) / 53 |
| nothing + new zero 1 s, 50 % | 38 (98) / 49 | | | |
| all the compensations | 41 (60) / 30 | 15 / 31 | 7.2 / 49 | 36 (54) / 27 |
| all + 0.2 s, 50 % | 34 (67) / 29 | | | |
| all + 1 s, 50 % | 24 (49) / 26 | 12 / 28 | 6.4 / 49 | 21 (47) / 21 |
| all + 1 s, 50 % + leg offsets | 15 (27) / 22 | 7.6 / 28 | 5.1 / 49 | 16 (34) / 23 |
| all + 1 s, low sides on | 14.5 (21) / 21 | | | 13 (23) / 20 |
| all, no drift at all but the start-up zero at 50 % | 22 (41) / 23 | | | |

- The 24 mrad/s of the #139 entry ("zeros gone") still held the error of the start-up calibration itself: a cleaner zero goes lower.
- Per board at 2 rad/s, all -> all + 1 s at 50 %: better on 9 of 12 boards, the same on 2, worse on one (13 -> 36: its zeros happened to be good). With the leg offsets or the low sides on: 13 -> 13 and 9.
- What an error costs, all compensations, zero otherwise exact, 6 boards, 2 rad/s: 0 / 3 / 5 / 10 / 15 / 20 mA the same way on both sensors: 13 / 18 / 28 / 51 / 77 / 104 mrad/s; opposite: 5 / 10 / 15 mA 20 / 32 / 46.
  About 5 mrad/s per mA. The same way is worse because the third current is computed from the two others (by hand: 2 against 1.15 times the error, same ratio). The drift seen on the F103 (-13 / -9 mA in 15 min, 2026-12-16) is of that kind.
- No gain on the audible band. Lowest speed held with the observer driving, 8 boards, all -> all + new zero (50 % + leg offsets): 0.45 (0.65) -> 0.3 (0.65) rad/s; 0.3 is the end of the ladder.
- **Wheel turned by hand meanwhile** (speed imposed, 1 s): at 50 % a real current of 3 mA at 0.02 rad/s, 15-22 at 0.3 to 1, 26-50 at 3 (the dead time blocks most of it); low sides on: 35 mA at 0.02 rad/s, 120-200 at 0.3 to 1. Refused by the hall test
  from 0.05 rad/s; slower, only the 50 mA limit remains. So the low sides on need a wheel really stopped.
- Limits: model only. The size of the edge shifts between legs is assumed; the gain of modes 1 and 2 depends on it. Not modelled: a zero of the amplifier that differs with and without switching (mode 1), warm-up while running (not corrected
  until the next start), the slow noise of the real sensors (F103 ~3 mA over 1 s, 2026-12-17). To measure on a board first: zero with 50 % against low sides on, motor stopped, then unplugged.
  Raw results: project folder zero-au-demarrage.

## 2026-12-29: current ripple, each improvement added to the previous ones (simulation only, asked by Candas, no issue)
Boards, self measurement and libraries of the #139 / #98 entries above (`compensate_all.py`), ordinary boards only. New here: the state before the #94 fix (both sensor zeros 29 mA low, as read on the board on 16/12, on top of the
assumed +-15 mA) and the old ramp (library 5cfdabf, D 0.367, DT 0.277). Each line adds to the one above. Median (worst): true current ripple, harmonics 1-8 [mA] / speed, harmonics 1-12 [mrad/s].

| | `circuit=1`, 2 rad/s, 12 boards | `circuit=1`, 5 rad/s, 12 | ngspice leg table, 2 rad/s, 8 |
|---|---|---|---|
| ramp, before the #94 fix | 82 (114) / 127 | 83 (108) / 40 | 84 (108) / 137 |
| + #94 fix | 57 (69) / 52 | 72 (93) / 23 | 58 (62) / 56 |
| + formula instead of the ramp | 43 (61) / 51 | 55 (92) / 22 | 39 (52) / 54 |
| + per leg values, gains, hall table | 29 (37) / 40 | 31 (48) / 15 | 30 (34) / 40 |
| + zero 1 s before the start, 50 % | 28 (31) / 32 | 29 (46) / 11 | 21 (38) / 19 |
| or zero with the low sides on | 21 (31) / 15 | 28 (48) / 8 | 20 (29) / 13 |

- #94, formula and per leg values help on every board at 2 rad/s (12 of 12 and 8 of 8). The new zero acts mostly on the speed: current -6 / -9 mA with the low sides on, against the line before (11 of 12, 8 of 8); at 50 % 9 of 12, 5 of 8.
- No compensation instead of the ramp, #94 fix in: 51 / 65 / 50 mA, a little better than the ramp here (as on 28/12).
- **The current read by the firmware hides nearly all of this**: iq sd 55 -> 50 mA from the first to the last line at 2 rad/s. The board read 0.054 before and 0.052-0.055 A after #94 (16/12), its speed sd 0.162 -> 0.063-0.072 rad/s.
- Limits: model only, assumed defect sizes; only #94 has run on a board. Scripts, raw results, figure (with the board campaign of 20/11): project folder ondulation-historique.

## 2026-12-29: #139 dead time before the high side and before the low side, told apart by moving the current reading (simulation only, asked by Candas)
ngspice, one F103 leg (4 sets of parts of 28/12) + its current amplifier, constant phase current, 50 %. The amplifier of the board is not known: 0.7 / 1 / 3 / 6 MHz with 0.4 / 0.6 / 2 / 4 V/us and 5 to 20 pF at its input were tried.
Reading moved by one timer tick (15.6 ns), 4 readings per point, noise 3 LSB. Truth = shift of the node edge between the two current signs.

- **Same threshold on all the edges: no good.** Error +0.2 to +1.0 us before the high side, +0.15 to +0.6 us before the low side: slew rate, and input RC / clamp diode when the amplifier leaves its limit.
- **What works**: only the edge where the low side turns off. Current into the leg: the output starts to climb when the low side opens. Current out of the leg: the body diode makes the output dip, and it turns back when the high side closes.
  The two instants are both read outside the limits of the amplifier. Their difference = dead time before the high side. Dead time before the low side = loss of the leg (`leg_id`, +-0.02 us assumed) - that - 0.055 us of diode drop, / 1.035
  (these two constants were chosen on the same circuits).

| 3 A | true, before high / before low [us] | error sd (worst) before high | error sd (worst) before low |
|---|---|---|---|
| 0.625 us set, 4 sets x 4 amplifiers x 2 inputs | 0.51-0.72 / 1.20-1.30 | 0.04 (0.09) | 0.04 (0.08) |
| slow high gate (R5 x3) | 0.68-0.87 / 1.25-1.30 | 0.05 (0.08) | 0.04 (0.10) |
| slow low gate (R10 x3) | 0.54-0.68 / 1.39-1.57 | 0.03 (0.07) | 0.03 (0.04) |
| driver transistors slow / fast | 0.40-0.73 / 0.85-1.68 | 0.04 (0.06) | 0.03 (0.05) |
| MOSFET of 13 mOhm | 0.61-0.69 / 1.26-1.30 | 0.03 (0.04) | 0.03 (0.05) |
| 0.4 us set | 0.27-0.41 / 1.03-1.08 | 0.02 (0.06) | 0.02 (0.04) |
| 1 us set | 0.88-1.03 / 1.63-1.68 | 0.08 (0.13) | 0.07 (0.16) |

- 0.5 to 4 A: worst 0.08 us. 1 us set: the dip reaches 0 V with the 3 and 6 MHz amplifiers and its bottom goes flat.
- ADC clock (the reading waits for its next clock): divider 6, worst 0.08 us, also with 10 LSB of noise; divider 8, always the same phase at 16 kHz: worst 0.21 us. So use 6.
- **What it is worth** (by hand): `leg_id` already sees the high / low difference of each leg against the two others. Only the part common to the three legs is new, and a voltage common to the three legs does nothing to the motor: no gain
  expected for the compensation. It gives the real margin before both MOSFETs conduct (smallest here: before the high side), and finds a slow gate drive.
- Limits: no ringing nor coupling from the printed circuit, one-pole amplifier, constant current, one leg alone. Leg C has no current sensor. Needs the injected conversions started by TIM1 CC4 instead of TRGO (not written, not tried);
  about 0.3 s per leg if one period out of two keeps the normal reading for the current loop (calculated). First check on a board: is there a dip.
  Scripts: project folder arbres-sindy/bras/haut-bas.

## 2026-12-29: #139 compensation, the cases left: start without halls, other bus voltages, whole loss curve of each leg (simulation only, asked by Candas)
`test_native/benchfw/start.py`, `compensate_all.py` (`--vbus --vmeas --vfw --scale`, cases all_curve / true_curve), `leg_vbus.py`, `motorid/selfcal curve=`. Boards 0-6 of the entry "all the compensations together" (6 ordinary, 1 with a MOSFET
replaced), circuit=1 unless said, library 195329a + patches/deadtime-per-leg.patch (now also takes a curve per leg). Motor model: Arduino-FOC-sim `dev` 78a71c5 + the start angle fix below, so the numbers differ a little from that entry.

**Start from standstill, no halls, MXLEMMING observer, limit 1.1 A.** Held = right speed for the last 2 s.

| | no compensation | all compensations |
|---|---|---|
| observer in charge from the first instant, 1 rad/s (18 starts) | 0 | 5 |
| same, 3 rad/s (18) | 10 | 10 |
| wheel turned open loop, then the observer takes over at 0.65 / 1 rad/s (18 each) | 0 / 0 | 6 / 10 |
| same at 2 rad/s (28) | 10 | 21 |
| **same at 3 rad/s (28)** | **28** | **28** |

- So: open loop up to 3 rad/s, then the observer, then slow down (0.4 rad/s reached that way in the earlier entry). Below, the wheel often stops at the handover (probably because the velocity PI starts from 0 while the friction stops the wheel; not checked).
- Without compensation the wheel goes back by up to 150 electrical degrees at the handover, 0 with it (3 rad/s).
- **Safety**: observer in charge at standstill without compensation: the true current reaches 9 to 10 A with a limit of 1.1 A, and the overcurrent cut (2.96 A, more than 10 loops in a row) tripped in 1 of these runs only. The estimated angle
  jumps, the current changes sign all the time: at most 5 trace rows of 0.5 ms in a row above the threshold in the run looked at. Do not try this start on a board.

**Other bus voltages.** Median of the 6 ordinary boards; current harmonics 1-8 [mA] / speed harmonics 1-12 [mrad/s].

| | 20 V, 2 rad/s | 20 V, 10 | 36 V, 2 | 36 V, 10 | 42 V, 2 | 42 V, 10 |
|---|---|---|---|---|---|---|
| nothing | 53 / 57 | 86 / 15 | 55 / 66 | 93 / 20 | 59 / 67 | 93 / 21 |
| all, measured at this voltage | 32 / 46 | 51 / 7 | 36 / 46 | 45 / 8 | 39 / 45 | 46 / 8 |
| all, measured at 26 V, values x V / 26 | 33 / 43 | 50 / 8 | 34 / 44 | 39 / 7 | 38 / 46 | 36 / 7 |
| all, measured at 26 V, values unchanged | 29 / 42 | 47 / 6 | 37 / 49 | 53 / 10 | 45 / 51 | 56 / 12 |
| all, firmware still believes 26 V | 26 / 38 | 53 / 7 | 37 / 50 | 37 / 7 | 41 / 53 | 35 / 8 |

- With halls: measure once, then scale by the bus voltage. Even a firmware that ignores the voltage keeps the ripple (the loss is a time, so a duty correction stays right), but its loop gain follows: sound +3 dB at 36 V, +4 dB at 42 V, 2 rad/s.
- **Without halls the firmware must read the bus voltage.** Lowest speed held, observer driving, taking over at 3 rad/s: 42 V, all: 0.9 (1.5) rad/s, against 0.4 (0.65) at 26 V; 42 V, nothing: not even 2 rad/s, 7 boards of 7.
  Firmware believing 26 V: at 42 V nothing holds even with all the compensations (7 of 7); at 20 V 0.65. The voltage that the observer integrates is then wrong by the ratio.

**Whole loss curve of each leg, measured by the board**: 11 currents 0.09 to 3 A, both signs; one phase open (six ways), then i in one leg and i / 2 out of the two others (six ways), which gives the part common to the legs that the first six cannot see.
About 20 s of model time with 0.1 s per current; four times shorter averages gave the same error on one board. Error 3-13 mV rms above 0.2 A, 24-26 mV below (worst point 64); ngspice leg table 3-20 / 16-33 (107). Not in src/motorid.

| ripple, median | formula | curve measured | exact curve |
|---|---|---|---|
| 2 rad/s: current / speed | 31 / 43 | 26 / 40 | 26 / 46 |
| 5 rad/s | 30 / 15 | 27 / 13 | 33 / 14 |
| 10 rad/s | 46 / 7 | 48 / 7 | 57 / 7 |
| ngspice leg table, 2 / 5 rad/s | 29 / 41, 33 / 14 | 26 / 36, 28 / 13 | |
| sensor zeros perfect, 2 / 5 rad/s | 25 / 22, 27 / 10 | 16 / 24, 22 / 9 | 16 / 22, 30 / 9 |

- Worth 10 to 15 % of the current ripple up to 5 rad/s, nothing at 10 rad/s, nothing on the lowest speed without halls (0.5 against 0.4 rad/s, within the spread). The zeros of the sensors come first. The formula is enough.
- The exact curve is no better, and worse from 5 rad/s: the steep step near 0 A is applied late by the slow loop (likely, not isolated).
- Same runs with one loop of shift differ by up to ~5 %: smaller differences mean nothing.

**The simulator in these cases**
- **Defect, fixed (Arduino-FOC-sim PR 72)**: with cogging the rotor was always put in the nearest detent at the start, even when the friction holds it. The F103 profile has one bump per turn, so all its runs started at the same angle and `th0` did nothing.
  The direct start showed it: 0 of 24 held at 3 rad/s with all compensations before the fix, 10 of 18 after.
- **Gap, closed (same PR)**: the energy check at the end of the runs was off as soon as the node capacitance is used, so never on for the F103. It now holds it: under 0.1 % missing, the model was right.
- **Checked, no defect**: loss of a leg at 20 / 26 / 36 / 42 V and duty 0.3 to 0.85 against the ngspice leg (2 sets of parts): the part that follows the current sign is 5 to 11 % lower in the model, same dependence on voltage and duty.
- Limits: loss of the ngspice leg at a constant current; MOSFET capacitance constant with the voltage in the model; battery voltage constant during a run.
Raw results: project folder compensations-cas-restants.

## 2026-12-29: virtual bench on the latest simulator model, before / after (no board, asked by Candas before the simulator release)

Submodule `ext/arduino-foc-sim`: 9acd037 -> 6cf74fa. All comparisons below: 9acd037 against 78a71c5, same firmware, libraries (d0f4aa3, 5cfdabf, ae7b3ad, b691018,
d0f4aa3 + b691018, 195329a) and seeds, 64-bit builds.

**Defects found**
- **Virtual bench: the simulated board ignored `fw_vsup`** (its supply voltage) since 29c498d (2026-12-23): bench.cpp copied the 26 V default before `main()`. A 12 V
  motor got 46 % of the voltage asked: the rehearsal of the Phoque2 session failed at the alignment. Fixed. Runs of `sim-hall`, `sim-encoder`, `sim-sensorless` made
  since 2026-12-23 with `fw_vsup` other than 26 are wrong; the other builds are not concerned.
- **Simulator: strong saturation gave NaN.** With `lsat` / `isat`, above ~3 x `isat`, the inductance of the model fell to zero and the current became infinite (F103
  profile, `lsat=0.3 isat=0.5`: NaN after 49 ms). Arduino-FOC-sim PR 73: 10 % of the inductance is left; 0.5 % from ngspice at 8 x `isat`.

**Same results before and after** (differences inside the scatter of the seeds)
- 10 board builds in closed loop, open loop, static vector, coast, reversal, current step (up to 12 seeds); F103 `circuit=1` too;
- characterisation: motorid (bench and per leg), `charac_check` (GD32, F103), `noise_check`, benchsim `compare`;
- low speed: `lowspeed_compare` (total error against the board 319.5 -> 317.1), `ideal_check`, `obs_floor`, `audible_ripple` (base, fast), `compensate_all` (stages cir and ng,
  tests 2 and 5 rad/s, still);
- edge cases: battery, vbus_sag, abrupt, saturation, supply_limit, hall_faults, startup_load, startup_hall on 3 motors x 3 sensors; `fuzz_campaign` 300 sequences: 20 with an
  anomaly before, 20 after, 19 of them the same (29 and 121 change sides: both after a stuck hall sensor).

**Expected changes**
- `coss=0` (simulated board): the old model made a current ripple of 0.03 A and raised the bus from 12.00 to 12.24 V at zero current; now 0 A and 12.00 V.
- Unstable cases (sensorless restart at speed, lost hall edges) fail at another moment.
- `dc_current` on the drone motor, halls, 500 rad/s: 1 disturbed run in 40 (0 before). Cause: the sign of the current estimate jumps (library, Candas1/simplefoc-work#123).
- Start angle: `th0` is now kept when the friction is stronger than the cogging (Arduino-FOC-sim PR 72). The F103 profile used to start in the nearest cogging detent
  whatever `th0`: runs from rest are no longer identical to the older ones (static vector 0.6 V: iq has the other sign; steps and coasts differ by 1-5 %), running
  averages are the same. Checked with 78a71c5 against 6cf74fa on 8 board builds, 4 seeds: only F103 and hoverboard wheel runs from rest move.
- About 1.6 x slower, still faster than real time.

New keys: `esr` (series resistance of the bus capacitor; 0.04 on the F103: lowest bus voltage 25.989 -> 25.923 V, motor unchanged) and `adc_shunt` (ESC1: no
difference in normal running), both 0 by default. `lsat` / `isat` follow the new definition (benchsim README). Not replayed: `dt_shape.py` (its experimental library build).

## 2026-12-29: the 30 known SimpleFOC bugs not yet tried on a board, on two boards (USB alone, no motor, no issue)

`src/fixcheck2`, envs `fixcheck2_*`, library dev ae7b3ad and all the fixes 8d97862 (candas-agent/Arduino-FOC), drivers library 1f67e02. Builds 52549227956
(03161bd) and 52552634639 (f0e6e05, `_pins`: two tests corrected). ESC1 (STM32G431) and GD32F103 3946. List: docs/known-bugs.yaml of Arduino-FOC-sim
(66 bugs): 30 already seen on a board, 30 tried here, 6 impossible (STM32 L4, F7, H7: no such board).
Motors, currents and rotors are equations inside the chip; SPI and one I2C answer are given in place of the transfer. Real: processor, clock, interrupts,
timer, pins, the I2C peripheral without a sensor. dev read twice on each board: same text (except the PWM speed below).

**29 of 30 seen on both boards, 1 differs** (`MST`). dev -> all the fixes, "not fixed" = the fix is not in 8d97862:

| Bug | dev | with the fixes |
|---|---|---|
| `dc_current`, q from 0.02 to -0.02 A with 1 A on d: jump | 1.93 A | not fixed (measuring iq is another branch) |
| Phase C reads exactly 0 A, two sensors: beta current for -0.577 A | +0.577 | -0.577 |
| BLDC, sensors A and B swapped: 1 A read after the alignment | -1.00 A | 1.00 |
| Stepper, sensors swapped: same | -1.00 A | 1.00 |
| Hybrid stepper, sensors swapped: same, success announced | 0.005 A | 1.00 |
| Stepper, low side sensing, 0.5 A asked: current | 4.24 A | 0.50 |
| Offsets, 1000 equal readings: error | 0.052 ADC step | not fixed |
| `characteriseMotor()`, 1 ohm and 1 mH (ESC1 / 3946) | 1.35, 0.76 / 0.78 | 1.00, 1.00 / 1.01 |
| Stepper, `MFP` against its own function | 0.67 | 1.00 |
| `Trapezoid_150`: angle of the alignment | 30 deg off | 0 |
| Second calibration (`MFR`): torque asked at rest, target 0 | 6 V (the limit) | not fixed; 0 after `ME0`, `ME1` |
| `MFR` that fails answers `done` | yes | not fixed |
| Open loop, 5 to 6 turns backward, then `MC2`: way to the target | 6 turns | not fixed |
| Hybrid stepper: volts asked above a supply of 12 V | 2.49 | 0 |
| PID and low-pass filter after one NaN | NaN for good | not fixed |
| Reading that fails at power-up: position, first speed | 1 turn low, 111 / 119 rad/s | not fixed |
| 21st command: of 3 first commands, answered | 1 | not fixed (PR 576) |
| Example `open_loop_position`: `V9` | voltage limit 9, speed unchanged | right |
| Observer, KV given after its constructor | no angle | not fixed (drivers PR 109) |
| Observer, 90 degrees between two calls: speed for 680 rad/s | down to -2039 | not fixed |
| Observer, 10 min at 7000 rpm, 7 pole pairs: drift | 5.7 deg | not fixed |
| I2C sensor by its own values: angle 5481 | 5449 | 5481 |
| I2C, nothing answers (real bus): jump of the angle | 1.25 rad | 0 |
| SPI, 14-bit sensor after a 12-bit one: 0.75 turn | 0 | 0.75 |
| Steps, interrupt at both edges (as PciManager on an Uno): 100 steps | 200 | not fixed |
| Hall, 6 positions at power-up: one electrical turn off | 2 | 0 |
| Hall, speed after 36 min at rest (**real wait**, and clock moved) | 6.98 rad/s | 0 (clock moved) |
| PWM sensor at 115 Hz: wrong readings of 100 | 100 | 0 |
| PWM sensor by interrupt, frequency within 0.1 %, at rest: worst mean speed of 30 situations | ESC1 1.87, 3946 10.8 and 10.2 rad/s | 0.07, 0.24 |

- `MST` without a sensor (30th): **no stop on these chips**, with a read and with `MST0.01`. The null pointer falls near the address 0, which exists on an STM32: it
  answers 0.000 and the value is lost. The stop seen on a PC does not happen here.
- PWM sensor at rest: much more than the 0.1 rad/s of the simulator. The signal comes from the timer of the same chip, so its phase against the clock hardly
  moves: a worst case; a sensor with its own clock was not tried. The rest with the fixes is above the threshold chosen (0.02) too, cause not looked for.
- First build, two wrong tests: on the 3946 each change of a pin between output and pull-up made one more edge (200 steps for 100), and
  enableInterrupt() had cut the PWM signal (speed 0, "ok"). The `_pins` results replace them.
- Time of a reading of the I2C bus without a sensor: 0.2 ms (ESC1), 201 ms (3946, bus without pull-ups); 0.1 and 100 ms with the fixes.
- Left on the boards: ESC1 `fixcheck2_esc1_dev_pins`, 3946 `fixcheck2_f103_dev_pins` (no motor console: flash before any session).

## 2026-12-29: #139 the board also measures inertia and friction; inputs missing, faults, size, current limit

Simulation only (`test_native/motorid`: `./bench`, `./motors`, `./inputs`, `./faults`), no board, no motor. Commits a563f0d, ca01034. Wheel = 6427 on the F103
board model: current noise 0.063 A, steps 0.03 A, Halls ~1 deg off with 1 deg of jitter, real transistor edges, bump once per turn. Usage: docs/motorid.md.

**Inertia and friction.** Same free test (momentum summed between direction changes), one turn at least each way: whole measurement 3.4 s, wheel turning ~1.2 s,
up to ~23 rad/s.

| Error | inertia | dry friction | viscous |
|---|---|---|---|
| wheel, 8 runs | < 1 % | ~1 % | ~5 % |
| 199 random motors, 90 % under | 2 % | 3 % | 10 % (longest 4.9 s) |
| PC tool `charac_run.py`, simulator 14/12 (> 1 min) | 0.4 % | 0.5 % | 1-6 % |
| only 0.3 s each way | - | - | 54 % |
| current noise x2 | 1-2 % | 1-2 % | 7 % |
| back-EMF with 3 % of 5th harmonic | - | - | 17 % |

**Inputs missing** (error in %, 8 runs)

| Case | Result |
|---|---|
| all measured | R 0.3, Lq 0.6, Ld 0.5, KV 0.2, dead time 0.9, J 0.3, dry 0.8, viscous 4 |
| bus voltage typed by hand, 4 % wrong | everything ~4 % wrong, dead time 1 |
| no bus voltage | all per volt, dead time in seconds; with KV known: all, and the bus voltage 26.04 V for 26 |
| no Halls | R, Ld, Lq, dead time (2.1 s) |
| R, L and dead time known | 1.2 s: KV 0.2, J 0.3, dry 0.6, viscous 3.7 |
| no phase current | KV only, 0.5; peak 3.2 A, no overcurrent protection |
| bus current only | R 4, dead time 6, KV 0.6 |
| no current, no Halls | nothing |

**Faults** (24 cases, 8 runs each). "Alone": seen by the checks of one measurement; "past": seen against the values of the same motor when good.

| Fault | What comes out | alone | past |
|---|---|---|---|
| none | - | 0/8 | 0/8 |
| 1 coil of 27 shorted | viscous x10, KV +4 % | 8 | 8 |
| magnets -10 % | KV +11 % | 0 | 8 |
| 1 magnet of 30 lost | KV +3.4 % | 0 | 8 |
| friction x2 | dry x2 | 0 | 8 |
| tight spot 0.1 N m | bump x3, uneven 7 deg | 8 | 6 |
| +0.1 ohm on A | R 0.265 for 0.198 | 4 | 8 |
| +0.1 ohm on B, C | R +9 % only | 4, 2 | 0 |
| phase open from the start | stopped in 0.02 s, under 1 A | stopped | |
| phase opened while turning | plausible values, `used` 0.45 -> 0.10, peak 6.6 A | 8 | 0 |
| leg C stuck low | stopped at once, 6.2 A | stopped | |
| Hall cut / two Halls swapped | no result, after 2.2-2.5 s / 5.1 s | refused | |
| Hall 10 deg off | found, 10.3 deg | 8 | 0 |
| one current sensor -20 % | R +25 %, J -12 % | 7 | 8 |
| both current sensors -20 % | R +25 %, J -20 % | 0 | 8 |
| current sensor dead | stopped in 0.02 s, real peak 10-17 A | stopped | |

- The leftover error of the fit is **not** an alarm: 171 mV healthy, 139 to 218 mV with the faults.
- **Danger**: with a dead current sensor and without the limit on the voltage (`volt_held`), 68 A real; refused only at the end, after 3.1 s.
- Not modelled: loose magnet, iron losses, heating, switching noise in the Halls.

**Current limit** (jumps at 60 % of it, stop above it); real peak always under the limit.

| Limit | wheel | 199 motors: refused, highest peak |
|---|---|---|
| 1.5 A | refused | 142, 1.4 A |
| 2.5 A | J 1.8, dry 1.7, viscous 7 %, peak 1.9 A | 39, 2.4 A |
| 3 A | viscous 13 %, peak 2.4 A | 19, 2.9 A |
| 5 A | peak 3.9 A | 0, 4.6 A |
| 7 A | peak 5.5 A | 0, 6.1 A |

**Size**: compiled by GCC for the F103 (build 52573308416), motor_id.c alone:

| Build | flash | RAM |
|---|---|---|
| default | 11.0 KB | 2.9 KB |
| `MID_REAL=float` | 10.6 KB | 2.5 KB |
| `MID_MECHANICS=0` (R, L, flux, dead time, Halls) | 7.1 KB | 2.0 KB |

Plus the compiler's arithmetic routines: `float` ones are already there with SimpleFOC; the default also brings the `double` ones, 2.4 KB more in the whole program
than with `float`. The RAM is only needed during the measurement. One sample kept for 4 periods: RAM halved (5.97 KB, clang, with every period)
without loss of accuracy. Time per period on a real F103 not measured since.


## 2026-12-29: #139 angle sensor error, automatic gains, cogging, saturation, reading delay

Simulation only (`test_native/motorid`: `./angles`, `./angles random t`, `./cogging`, `./pulses`; `test_native/benchfw/autotune.py`), no board, no motor.
Motor models: 5065 as measured on the Phoque2 (pole pairs 7, R 0.031, J 8.2e-5, cogging 14 per turn) and wheel 6427. Usage: docs/motorid.md.

**Angle sensor** (`angle_id`, one slow turn each way, the second at half the current). 200 random motors (R 0.03 to 6 ohm, 4 to 20 pole pairs, sensor 12 or 14 bits,
late by up to 0.3 ms, cogging up to 12 % of the test torque), turn chosen from a flux and an inertia known within +-40 %:

| | median | 90 % under | max |
|---|---|---|---|
| largest error of the sensor, before [deg] | 2.06 | 3.19 | 3.68 |
| after correction [deg] | 0.15 | 0.35 | 1.06 |
| electrical zero, error [electrical deg] | 0.57 | 1.75 | 5.2 |
| time [s] | 2.4 | 4.2 | 8.3 |

- 199 measured, 12 of them at the second try (half the speed), 1 refused; direction and pole pairs right on all 199 (pole pairs not given on half of them).
- With a turn of 0.5 s for everybody: 90 % under 1.0 deg, max 11: heavy rotors swing around the vector.
- 5065, 3 A, 8 runs, worst: 1.43 deg -> 0.18; 6.5 deg -> 0.39; encoder 4096 steps 0.40 -> 0.07; sensor late by 0.5 ms: zero 1.0 electrical deg off.
- Free wheel test on Halls made from the sensor (6.5 deg off), as is -> corrected: KV 11 -> 0.3 %, inertia 31 -> 1.4 %, dry friction 36 -> 0.8 %.
- Dead current sensor: stopped in 0.03 s, real peak 7.5 A for 3 A asked. At 2 A half of the 5065 runs are refused.

**Gains** (`tune`), F103 bench firmware (loop 536 us), wheel 6427, true values given, mean of 2 seeds. Hand: current 100 Hz with a 2 ms filter, speed P 0.2 I 0.3.

| | hand | calculated | calculated + 70 % of the friction in advance (XF) |
|---|---|---|---|
| current step: overshoot, settling | 41 %, 13.4 ms | 5 %, 4.4 ms | |
| load step at 2 rad/s: dip, back within 10 % | 1.02, 0.89 s | 1.01, 0.36 s | 0.97, 0.36 s |
| start 0 to 1 rad/s: time, overshoot | 1.52 s, 0.30 | 0.51 s, 0.41 | 0.19 s, 0.43 |
| reversal +2 to -2 | 1.89 s | 0.39 s | 0.15 s |
| ripple at 2, 5 rad/s [mrad/s] | 57, 44 | 48, 46 | 48, 41 |
| inertia x4: start, overshoot; reversal | 1.42 s, 0.08; 1.66 s | 0.12 s, 0.47; 0.10 s | 0.08 s, 0.68; 0.09 s |
| inertia x0.3: start, overshoot; ripple | 1.23 s, 0.62; 243, 77 | 2.16 s, 2.25; 103, 167 | 0.89 s, 1.49; 114, 156 |

- Constants wrong by 15 %: stable; dip 0.94 and 1.36, back in 0.29 and 0.78 s.
- `slowest` (lowest speed to hold with Halls): 4 rad/s is the best compromise here; 1 rad/s makes the loop too soft to beat the dry friction (no start).
- Light rotor on Halls: bad both ways, too few edges. Not tried: magnetic sensor, fast loop.

**Cogging** (`angle_id`, 8 waves), 5065, true 14 mN m, 8 runs, error of the wave (amplitude and phase): 5 A, turn 4.1 s: 1.9 mN m (14 s in all); 8.2 s: 0.7 (26 s);
3 A: 5.5 and 3.1. Turn of 2 s: 60 % wrong. Not possible with Halls (90 edges per turn, cogging of the wheel 270 per turn).

**Saturation and delay** (`pulse_id`, 1.1 s, 8 runs): inductance within 0.8 % (2.4 % for one point with a 20 us current filter); fall of Ld found 4.6 % for 5.0 true
(wheel, 3 A, inductance halved at 10 A), 6.0 for 6.1 (5065, 10 A). At 3 A a usual motor shows nothing: needs a current near the largest one used.
Delay between duty cycle and reading: within 0.25 us, from 8 to 82 us.

**Bus voltage scale**: nothing new; `motor_id` gives it when R or KV is known from outside (26.04 V for 26, entry above). Alone the board cannot.

## 2026-12-29: trial of mathematical proof (CBMC) on the calculation functions (PC only, no board, no issue, asked by Candas)

CBMC 5.95.1 (Ubuntu package), `test_native/proofs`. Library dev ae7b3add against test/all-known-fixes 8d97862; all-integer firmware 61da1a7 (PR 71).

| claim | dev | with the fixes |
|---|---|---|
| `_sin`, `_cos`, angle in one turn: table respected, result in -1..1 | proved | proved |
| same, angle -200000 to 200000 rad | fails (negative angle to unsigned) | proved |
| `_sin`, any finite angle | fails | fails beyond about 205887 rad (32 bit integer full) |
| `_atan2`, any finite x, y: no division by zero, no NaN, result in -pi..pi | fails at (0, 0) | proved |
| trapezoid 120 and 150, any finite angle: table respected, voltages in 0..limit | fails at -0.523599 rad | proved |
| same, angle NaN or infinite | fails | table and voltages respected; the conversion of NaN to an integer is left to the chip by the language |

2 to 3 s for the 12 claims of one version. The other way, all the 4 billion floats one by one (`all_floats.cpp`, 25 s): exactly 3 angles read outside
the trapezoid table; the sine is within 1.61e-4 over one turn.

**All-integer firmware**, any valid internal state, one step (so any length of run), any ADC code and hall code, any settings within the documented ranges:
no overflow in the fast step (103 s next to another proof), hall step (17-29 s), slow step (78-91 s), space vector; duty in 0..100 %; the over-current cut counts each period
and turns off at the last one (12-19 s). A limit removed on purpose (current B) is found.
Three small defects found, none reachable in normal use, not fixed:
- `bad_run_` overflows after 37 h with a hall wire off (the fault is already set);
- `setSpeed_mrad_s()` above about 857000 rad/s gives a negative target;
- `configure()` accepts any `angle_lead_x16` (seen by reading while writing the ranges, checked by a run; the proof of `configure()` itself gave no answer in 100 s).

## 2026-12-30: #141 Current sensor on PA0: master, dev and dev with the fix, on the GD32F103 3946

USB only, no motor, nothing driven. Envs `pa0check_f103_master` (b3d8f39), `pa0check_f103` (dev ae7b3ad), `pa0check_f103_fix`
(candas-agent df85614, one line), commit da7f99c, build 52695123525, `tools/pa0_check.py`, read 1, 3 and 8 s after the reset.

| order | library | channel of PA1 | channel of PA0 |
|---|---|---|---|
| 1 | master | 1 | 0 |
| 2, 4 | dev | 1 | never returns |
| 3, 5 | dev with the fix | 1 | 0 |

`dev` broke it, the fix cures it. Only the search of the channel is tested, not a current reading (right on the simulator).
Left on the 3946: `pa0check_f103_fix` (no motor console: flash before any session).

## 2026-12-30: #139 Ld and Lq apart in the 3.4 s measurement (simulation only)
`motor_id.c` of main (8181a60), wheel held at 3 A: small pulses across the magnets (Lq) then along them (Ld), 0.25 s each. Question: precise enough, more time needed?

- Wheel 6427 (true 0.358 / 0.430 mH), `./bench`, 22 cases (noise, dead times, start angle, 2 to 4 A, eddy currents): Ld -0.6..+0.8 %, Lq -2.3..+0.8 %.
- 199 random motors, `./motors motors.bin 1 .02 3 .02 - 0 0` (true Lq/Ld 1.11 to 1.28): Ld median 1.2 %, 90 % under 2.7, max 3.8; Lq 1.3, 2.8, 4.0; ratio Lq/Ld 1.3, 3.2, 4.4.
- Same with the ratio forced to 1, 1.03, 1.67, 2.5: same errors. At 1.03 the larger one is wrong on 11 of 184 motors.
- Time of the pulses, `PULSE` in periods per axis (maximum error Ld / Lq on the 199 motors): 1000: 5.0 / 4.9 %; 2000: 4.9 / 4.6; 4000 (default): 3.8 / 4.0; 8000: 4.0 / 3.9. More time gives nothing.
- Current and voltage scale errors of the board are not included: they go straight into both values. To compare with the DE-5000 on the real wheel.

## 2026-12-30: #139 the motor measured without any angle sensor, and with the sensor classes of SimpleFOC (simulation only)

**Without any angle sensor** (`test_native/motorid/openloop.cpp`, study in floating point). Wheel held as before (R, L, dead time); then the current vector turns by
itself, faster and faster. The voltage left once R, L and the dead time are removed is the back-EMF: size = flux x speed, angle = position of the rotor.

| | first version: open loop all along | second version |
|---|---|---|
| idea | up to speed, plateau, slower plateau, stop; the vector moves against the swing of the rotor | once the back-EMF is seen, the vector is placed 75 deg ahead of / behind the rotor: no slipping possible, 3 pushes and brakes |
| wheel 6427, 3 A, 6 runs, worst | KV 0.2 %, J 2.9 %, total friction 2.9 %; 3.7 s in all | KV 0.3 %, J 0.6 %, total friction 1.9 %; 7.1 s (4 s of it waiting for the rotor to stand still) |
| inertia x3, worst | KV 8 %, J 37 %, no warning | KV 0.1 %, J 1.2 %, friction 5 %; 13 s |
| random motors (pp 4-20, R 0.03-3 ohm) | 70 measured of 90; KV 0.28 % median, 2.0 at 90 %, 11 max; J 3.9, 27, 79 | 79 measured of 100; KV 0.09, 0.48, 1.8; J 0.5, 1.7, 5.7; time 5.5 s median, 33 max |

- The first half and the second half of the test are calculated apart; J more than 8 % apart or KV more than 2.5 %: refused. It caught the 2 wrong results of the 100 (J 22 and 53 % off).
- Not measured, second version: 2 disagreeing halves, 6 rotor not followed, 2 overcurrent cut (2.7 x the test current), 6 already refused by the held test, 5 stopped by the 25 s time limit of the script.
- Dry and viscous friction are not told apart (viscous up to 105 % off on the wheel), only their sum. Motors with little friction: the sum can still be up to 39 % off, not detected.
- Sensor B reading 3 % more: J +5 %, friction -6 %. Bus voltage read 2 % high: KV 2 % off, J +3 %.
- Pole pairs must be given for J and friction (not for the flux).

**With the sensor classes** (`library/SensorMotorCharacteriser.h`, `sensors.py --lib <Arduino-FOC>`, library 0edb85c): only `BLDCDriver`, `CurrentSense`, `Sensor` of the BLDCMotor.
The sensor gives an angle, `angle_id` finds direction, zero and error, then the free wheel test of `motor_id`. Wheel 6427, 3 A, 3 start angles, worst error in %:

| sensor | step | R | Lq, Ld | KV | J | dry friction | time |
|---|---|---|---|---|---|---|---|
| HallSensor | 62.5 us | 0.5 | 0.4 | 0.2 | 0.5 | 0.3 | 9.6 s |
| HallSensor | 125 us | 0.3 | 0.2 | 0.6 | 0.7 | 0.7 | 17 s |
| Encoder 8192 counts, MagneticSensorSPI 1 deg off | 62.5 us | 0.5 | 0.4 | 0.4 | 0.3 | 0.7 | 5.6 s |
| same | 125 us | 0.3 | 0.2 | 0.7 | 1.3 | 5.6 | 6.9 s |
| same | 250 us | 0.1 | 0.6 | 1.1 | 1.5 | 2.7 | 14 s |
| MagneticSensorI2C 400 kHz 1 deg off | 125 us | 0.3 | 6 | 0.7 | 1.6 | 7.4 | 6.9 s |
| same | 250 us | 0.1 | 7 | 0.9 | 1.3 | 1.1 | 14 s |

- Refused: HallSensor at 250 us, HallSensor and Encoder at 500 us (I2C at 62.5 us too: the reading does not fit). HallMotorCharacteriser (28/12, Halls only, fixed rate) still works at 500 us: L -10 %, KV +1.7 %.
- The error comes from the time between two steps and from a late reading (I2C), not from the class of the sensor: a lighter Hall class gives the same angle, only faster.
- F103: `loopFOC()` (about 500 us) does not run during the test. The Hall class took 49 us per step on the GD32F103 (28/12): 125 us should fit with the normal
  library classes. This class itself is not timed on a board.
- `angle_id`: no damping for a sensor with large steps (Halls), and a wider test of one turn; 200 random motors unchanged. `motor_id`: `MID_STEP` shortens the waits of a slow loop, 1 by default (same code).
- Limits of the trial: rough R and L must be given for the current loop (HallMotorCharacteriser finds its gains alone); the delay between duty cycle and current is assumed.

## 2026-12-30: #139 one object with the parts of SimpleFOC, sensor or not, a margin for each value (simulation only)

`test_native/motorid/library/MotorCharacteriser.h` (trial, float): `MotorCharacteriser meter(motor); meter.run();` after `initFOC()`. Pole pairs, limits, driver, current sense and sensor are read
in the motor; no sensor (`velocity_openloop`): a vector that turns slowly faster, then the back-EMF. Test current 60 % of `motor.current_limit`, stop above the limit; `run(5)` for another limit.
No board and no real motor. Library: Arduino-FOC 0edb85c + `_sqrt` fix of `fix/sqrt-accuracy` (0274c5a). Simulator: the F103 board of Arduino-FOC-sim, without eddy currents.

- From the library: sensor classes and `electricalAngle`, readings, Clarke and Park, `PID_current_d/q` with `tuneCurrentController`, `setPhaseVoltage`, `initFOC`, `_sin/_cos/_sqrt`.
  Only in the object: which voltages to apply and when, the dead time loss, the back-EMF tracking, the sums and the fits. One work area for all the steps, object of about 2 KB (64 bit PC).
- `_sqrt` as it is in dev (up to 3.4 % off): KV -1.4 %. With the fix: +0.2 % / 0.0 %.

**Wheel 6427**, limit 5 A (test at 3 A), 3 start angles, worst error in % (`one_object.py`). Total 4.4 to 5.1 s, first try, peak 3.1 to 4.5 A:

| angle from | time per step | R | Lq | Ld | KV | J | friction at 7 rad/s |
|---|---|---|---|---|---|---|---|
| no sensor | 62.5 to 500 us | 0.2 | 4.2 | 1.6 | 0.1 | 0.9 | 4.9 |
| HallSensor | 62.5 to 500 us | 0.2 | 4.2 | 1.6 | 0.1 | 0.9 | 3.2 |
| Encoder 8192 counts, MagneticSensorSPI 1 deg off | 62.5 to 500 us | 0.2 | 4.2 | 1.6 | 0.1 | 0.9 | 11.1 |
| MagneticSensorI2C 400 kHz, 1 deg off | 125 to 500 us | 0.2 | 4.2 | 1.6 | 0.4 | 2.2 | 29 |

- I2C at 62.5 us does not fit: KV came out twice too high, with a small margin. Now refused (`TOO_SLOW`: real time compared with the time announced). `run()` chooses its own rhythm.
- Limit 2 A (SimpleFOC default, test at 1.2 A): refused, `OVERCURRENT`, the swing of the rotor while held goes over the limit. Limit 3 A: measured (KV checked without the `_sqrt` fix, -2 %).

**60 random motors** never used for the settings (500 to 559), encoder or no sensor, 62.5 and 250 us (`one_object_random.py`): 10 are refused by `initFOC` itself (all under 0.09 ohm; cause not looked at,
perhaps the alignment voltage of this test). Of the 50 that start, 43 to 46 are measured in about 4.6 s; the others are refused (overcurrent, no current, bad fit, halves that differ).
177 measurements in all:

| value | median error | worst | typical margin given | right within the margin |
|---|---|---|---|---|
| R | 0.2 to 0.3 % | 0.7 % | 0.5 to 1 % | 175 of 177 |
| Ld | 0.4 to 1.2 % | 2.9 % | 3 % | 177 of 177 |
| Lq | 0.8 to 1.2 % | 5.5 % | 3.5 to 3.8 % | 169 of 177 |
| KV | 0.1 % | 3.5 % | 0.9 % | 166 of 177 |
| inertia | 0.5 to 0.9 % | 6.3 % | 2.6 to 3 % | 174 of 177 |
| dry friction | 7 to 10 % | 171 % | 18 to 28 % | 169 of 177 |

- The margin is the spread between parts of the test plus a floor set on this simulator (R 0.4 %, Ld and Lq 2.5 %, KV 0.4 % + 5 % of the dead time loss over the back-EMF, J 1.2 % + 1.5 x KV). It does not see a wrong
  gain of the current sensors, a wrong bus voltage, or what the simulator does not have. To check again on a board.
- Dry and viscous friction are hardly told apart: use the total at the working speed.
- Light rotors were the main cause of the refusals: a run up lasted 5 ms. Now each run uses more voltage, the current falls if that is not enough, and the acceleration per ampere is learnt on the way.
- Not done: time per step and flash size on the F103, eddy currents in the simulated motor, any board.
- **Correction, same day (asked by Candas: why is the friction worse with an encoder?)**: the table above was taken before it. With an encoder the total friction was 7 to 11 % too low for every noise and start angle
  (3 to 12 of each). Cause: the first 60 ms of turning were in the sums, while the back-EMF is weak and its angle uncertain. Left out, friction at 7 rad/s on the wheel, worst of 3 starts, 62.5 to 500 us: encoder 2.7 %, SPI 2.8 %,
  Halls 2.7 %, no sensor 4.2 %, I2C 20 % (cause not proven, probably its late reading). Halls suffered less: supposed, they start the tracking later. The other values are the same.
  The 60 motors again (no longer unseen): 178 measurements, margin right for dry friction 164, KV 165, J 173, R 176, Ld 178, Lq 170.
- **Zero of the angle sensor, slow sensors, lag of the sensor (same day, asked by Candas)**, wheel, 125 us, `one_object_zero.py`. Error of the electrical zero against the simulator, mean on one turn, frictions x 0.3 / x 1 / x 2:
  encoder, SPI and I2C (magnet 1 deg off centre) 2.6 / 8.4 / 16.9 deg at worst with `initFOC` aligned at 1 V, 0.2 / 0.1 / 0.5 deg after the measurement. Halls: about 1 deg before, no better after.
  `motor.zero_electric_angle` is corrected when the difference is over 2 deg. (The `zero_shift` printed in the runs above was 6 deg off: half a block of time.)
- Lag of the sensor found by the same fit (error against the back-EMF = zero - speed x lag + once per turn): 250 us added: 238 to 254 us found; 1000 us: 989 to 1010 us. Halls: within 80 us only. Given in `sensor_lag`, not used by SimpleFOC.
- I2C: the friction error did not come from a late angle but from the reading itself, which made the new voltage late. Sensor read after the voltage: 20 % -> 0.3 % at 125 and 250 us, 3.7 % at 500 us; 62.5 us still refused.
  Other sensors 2.9 % at worst, no sensor 4.2 %. The 60 motors at 250 us: encoder 42 and no sensor 44 measured, same precision.
- **With the new `_sqrt` of the fork** (PR 19, 02b267b on top of 0edb85c, asked by Candas), wheel with Halls, encoder and no sensor at 62.5 / 125 / 250 us, worst of 3 starts, then the same 60 motors at 250 us (encoder / no sensor):

| `_sqrt` | KV, wheel | J, wheel | KV, 60 motors, median | margin of KV right |
|---|---|---|---|---|
| dev (up to 3.4 % off) | 2.0 % | 3.0 % | 1.53 / 1.63 % | 27 of 85 |
| one Newton step (0274c5a) | 0.1 % | 1.0 % | 0.14 / 0.14 % | 79 of 86 |
| PR 19, integers (no FPU, F1) | 0.1 % | 1.1 % | 0.18 / 0.20 % | 80 of 89 |
| PR 19, exact (`sqrtf` on the PC in place of the FPU instruction) | 0.1 % | 1.0 % | 0.16 / 0.19 % | 81 of 89 |

  R, Ld, Lq the same, friction 4.2 % at worst. PR 19 is enough, `fix/sqrt-accuracy` no longer needed. `src/motorid` (integers) does not use `_sqrt`. Time and size on a board not measured.

## 2026-12-30: do eddy currents bring the F103 6427 model closer to the board? (recorded data and simulation, no board run, asked by Candas, no issue)

Model: Arduino-FOC-sim 6cf74fa, `simfw_f103_cal`. Second eddy branch added in a local copy only (not pushed, no default changed): project files `foucault-6427` (patches, scripts, figure).

**Values from the DE-5000** (per phase; L wheel locked; R at 1 and 10 kHz from the extrema found by hand on 21/12):

- One branch per axis (the existing option, ESC1 values): L right at 100 Hz, 1 kHz and 10 kHz, but line to line resistance at 10 kHz 1.8 / 2.1 ohm, meter 9.5 / 12.4.
- Two branches: d 0.357 mH, 3.8 % at 628 Hz + 46.8 % at 17.3 kHz (exact: as many values as points); q 0.557 mH, 23.4 % at 101 Hz + 35.4 % at 13.9 kHz (L within 4 %, R(1 kHz) +11 %).

**Phase current within the PWM period**, AMC1301 captures of 17/12 (120 ms, 0.4 us). Main pattern of all the periods, same calculation on board and model. The captures were not used to choose the values:

| | 5 rad/s: rms / pk-pk mA | peak above the later straight line, at 0 / 2 / 4 / 6 us | 11 rad/s: rms / pk-pk mA |
|---|---|---|---|
| board | 32.8 / 129 | 42 / 19 / 9 / 5 | 57.1 / 200 |
| no eddy currents | 20.4 / 69 | -1 / 0 / 0 / 0 | 41.1 / 141 |
| one branch | 24.9 / 84 | 0 / 1 / 1 / 1 | 50.2 / 172 |
| two branches | 33.5 / 118 | 31 / 23 / 14 / 8 | 66.3 / 232 |

- **The real current jumps at each commutation and falls back within about 5 us. Constant inductance cannot do that, nor can one branch; two branches give it.** 16 % too much ripple is left at 11 rad/s.
- Same with `circuit=1`; four times finer steps change the rms by 1 %; two seeds: +-1 %. Not excluded by itself: an overshoot of the module. The LCR meter, another instrument, predicts the same size.

**Known gaps** (2 seeds; h6 of id in mA at +2 rad/s with id 0 / +0.5 / -0.5 A):

| | id h6 | 2x speed line, mrad/s, +2 / -2 | static vectors, rms | charac R, knee |
|---|---|---|---|---|
| board | 43 / 22 / 32 | 38 / 37 | | 0.197, 0.126 |
| reference | 24 / 18 / 29 | 24 / 27 | 24.6 mV | 0.200, 0.096 |
| + one branch | 25 / 17 / 28 | 26 / 26 | 24.6 mV | 0.199, 0.096 |
| + two branches | 34 / 14 / 22 | 27 / 26 | 24.5 mV | 0.200, 0.096 |
| `circuit=1` | 34 / 22 / 34 | 29 / 28 | 14.5 mV | 0.200, 0.120 |
| `circuit=1` + two | 38 / 17 / 29 | 26 / 30 | 15.0 mV | 0.196, 0.121 |

- Two branches: h6 closer at id 0, further away at id +-0.5 A. Speed ripple, static vectors, resistance: nothing. **They do not explain the known low speed gaps.**
- Friction: true iq at 5 and 10 rad/s the same with and without (0.398, 0.428 A). The model puts the branches in the rotor frame, so a steady rotation makes no loss there. The iron drag of the
  real motor is already in the measured viscous friction B.

**Check at the bench, motor alone, no power**: DE-5000 at 100 kHz, wheel locked, line to line. Two branches predict 0.36 (d) / 0.47 mH (q) and about 35 ohm; one branch 0.60 / 0.70 mH and 2 ohm.
Read R at 1 and 10 kHz again too, with the wheel locked. Above ~20 kHz the prediction is an extrapolation.

## 2026-12-30: more accurate _sqrtApprox and _invSqrtApprox, cost on F103 and ESC1 (simplefoc-work#11)
candas-agent/Arduino-FOC 2d251ca (one Newton step, 0 if x <= 0) against dev ae7b3ad. Envs sqrtcost_f103 / _esc1 and fixcheck_*_dev / _sqrt, build 52712547968.
GD32F103 3946 (64 MHz) and ESC1 (170 MHz, FPU), USB only, no motor. Mean cycles per call over 512 inputs (0.0001 to 100), measurement subtracted.

| | F103 | ESC1 |
|---|---|---|
| _sqrtApprox dev | 62 | 21 |
| _sqrtApprox new | 348 | 55 |
| sqrtf | 643 | 57 |
| _invSqrtApprox new | 295 | 31 |
| 1 / sqrtf | 804 | 77 |
| loopFOC dc_current, dev -> new | 7111 -> 7429 (+4.5 %, +5.0 us) | 4121 -> 4171 (other modes move by 13 to 23 cycles too: not significant) |
| size of the fixcheck program | 71596 -> 71660 bytes (+64) | 74876 -> 74932 (+56) |

- Error on both boards: dev -3.44 .. +3.40 %, new -0.18 .. 0 % (also over all normal floats on the PC). F103 other modes of loopFOC: same time within 0.1 cycle.
- Edge cases (PC): 0 gives 0, a negative number 0 (dev -1 -> 3e38), NaN stays NaN, +infinity gives -infinity (dev +infinity), denormals wrong as on dev.
- The 3946 keeps sqrtcost_f103 and the ESC1 fixcheck_esc1_sqrt: flash a motor firmware before any motor test.
- Arduino-FOC-sim (dev 82bd9e2) with 2d251ca: examples (878) and targeted (1189 cases) no new failure (runs 52712551083, 52712554202). End-to-end (run 52712557407, 1837): 120
  new failures, all in dc_current. 118 = overshoot of iq, 2.3 % at most: with dev the reading error keeps the current under the target (nema17, 0.3 A: 0.2939 A,
  new 0.3013 A), so the overshoot does not show. 1 = hub with sensor errors: dev's -3.4 % at 1 A cancels by chance the error of the sensors (dev 0.989 A, new 0.968 A,
  the same as 0.966 A in the tuning phase). 1 = gimbal_light, hall_smooth, a known bug of dc_current: unstable run, with 4 tiny changes of the start or inertia dev
  fails 3 times (another step) and the new one 2 times.

## 2026-12-30: #139 faults on purpose, cause of the refusals, and the version for the drivers repository (simulation only)

`test_native/motorid/library/MotorCharacteriser.h`, simulator Arduino-FOC-sim, library with the more accurate `_sqrt` (fork PR 19). No board, no motor.

**Faults** (`one_object_faults.py`, 45 faults x Halls / encoder / no sensor x 4 start angles, wheel 6427, limit 5 A, step of 125 us). Real current of the
motor, before the changes of the day and after:

| Fault | before | after |
|---|---|---|
| current sensor(s) dead while turning | 24-79 A, up to 813 ms over 6.5 A | refused, 8.2 A at most with a position sensor, 10.7 A without, 3 ms over 6.5 A |
| current sensor(s) dead while held | 37-52 A (B, at the start of the turn) | refused, 3.0 A |
| dead from power up, no check by `initFOC()` | 21.5 A for 117 ms | refused, 5.2 A |
| phase open while held / turning | 63 A (B, no sensor) | refused, 3.0 / 3.8 A |
| wheel held or stopped, no sensor | no end (over 4 min) | refused after about 45 s at most |
| supply falls from 26 to 18 V while turning | KV -32 %, J +54..60 %, nothing said | refused (halves differ) |
| sensor A 20 % low | refused | refused |
| program held up once by 5 ms while turning | overcurrent, refused | measured, but 20 A for 4 ms: nothing can react meanwhile |

Still **wrong without a word**: both current sensors 20 % low (R, L +25 %, J -20 %), one 5 % low (R +5 %, friction up to -12 %), offset of 0.3 A that
appears while turning (friction -21..-31 %), bad contact +0.1 ohm (R +6 %), supply told wrong (22 V for 26: R +18, KV -15 %; 36 V: KV +38 %), 14 pole pairs for 15
(KV +7, J -12 %), extra constant load (counted as friction). Not a problem: motor wires, Halls or encoder swapped, one Hall cut.

**Causes of the refusals**, found one by one. Of the program, corrected:

1. After an overcurrent the relaunch at half current never turned the vector without sensor (it waited for the full current): 5 of 100 motors never finished.
2. The rotor still turned when the driver came back on: with a low resistance its back-EMF alone made an overcurrent. Now waits longer and tries again.
3. The angle between sensor and back-EMF was learnt from the current that sets in, rotor stopped: vector up to 100 degrees off.
4. Halls give no speed before their second step: the vector jumped by 60 degrees, overcurrent under 0.06 ohm. The back-EMF gives the speed meanwhile.
5. The voltage of a quarter of the test current, used for the levels, was taken while the rotor swung.

Of SimpleFOC: the current sensor check in `initFOC()` applies `voltage_sensor_align` on one phase; under about 0.1 ohm the dead time takes nearly all
of it ("Err too low current"). `skip_align = true` avoids it; the measurement does its own ramp and its own check of the sensors (dead or inverted).
More alignment voltage recovered 2 of 8 such motors only, with up to 7.1 A for 3.6 wanted.

Of the motor, left refused: inductance of about 0.02 mH (261, 31: passes with a step of 62.5 us for 31), L x current about 5 times the flux (10, 230: the inductance takes all the
voltage before the back-EMF is seen), resistance high for the voltage limit (221), 0.03-0.045 ohm (356, 34: overcurrent).

**100 motors never used for the changes** (`one_object_random.py --motors 300,400 --periods 2`), `skip_align` on:

| | measured | R | Ld | Lq | KV | J | total friction |
|---|---|---|---|---|---|---|---|
| Halls | 95 | .17 / .36 | .5 / 1.5 | .9 / 2.8 | .26 / 1.0 | 1.0 / 2.5 | 1.5 / 7.3 |
| encoder | 97 | .18 / .41 | .5 / 1.5 | .9 / 2.8 | .25 / 1.2 | 1.1 / 2.8 | 1.6 / 8.1 |
| magnetic SPI, 1 deg off | 96 | .18 / .41 | .5 / 1.5 | 1.0 / 2.8 | .27 / 1.2 | 1.1 / 2.7 | 1.6 / 9.6 |
| magnetic I2C, 1 deg off | 96 | .18 / .38 | .6 / 1.5 | .9 / 2.8 | .27 / 1.2 | 1.1 / 2.6 | 1.7 / 6.9 |
| no sensor | 94 | .18 / .38 | .5 / 1.7 | .9 / 2.3 | .26 / 1.0 | .9 / 2.3 | 1.4 / 7.8 |

Error in %, median / 90 % of the motors. Goal (KV 1, R 2, J 3, Ld and Lq 5, friction 5 %, at least 95 measured): reached for R, Ld, Lq, J; KV just over (1.0-1.2),
friction not (7-10), 94 instead of 95 without sensor. Margins right 84 to 100 % of the time (KV about 91 %, friction about 90 %).
Motors 200-299, used to find the causes: 88 to 95 of 100 before the corrections 1 to 4, 93 to 97 before the last one (4, Halls).

**Rough KV given at the start** (asked by Candas), motors 0-59, encoder, before the corrections 1 to 4: 49 of 60 measured with the exact KV, 49 with -20 %, 48 with +20 %, against 55
without: worse, removed (final version on the same 60: 55). KV, R, L typed in the motor object are not used, and replaced.

**Wheel 6427**, every sensor and none, 62.5 to 500 us: 4/4 starts each (I2C refused at 62.5 us, too slow), KV .2 %, J 1.3 % at worst up to 250 us, R .2 %, Lq -6.2 % at 250 us.

**Drivers repository**: the same file, laid out for reading (results identical digit for digit), README and example: branch `claude/project-thread-05r2np` of candas-agent/Arduino-FOC-drivers,
`src/utilities/motorcharacteriser` (b309630). No PR to SimpleFOC. Compiled with core 2.12 (run 52748058183, envs `motorchar_*`): 15.8 KB of flash and 2.1 KB of RAM more on the F103
(65.4 and 4.9 KB in all), 15.1 and 2.1 KB on the G431. The compilation test of the drivers repository itself fails on STM32 with its newer core, before and after, because of
`STM32HWEncoder.cpp:73` (not our file). Not done: time per step on the F103, any real board.

## 2026-12-30: faster square root, integers only or other constants (trials, simplefoc-work#11)
Same firmware, boards and method as the entry on `_sqrtApprox` of the same day, commit 5cdda61, build 52722743143. F103 read twice (two flashes, same text), ESC1 once.
Size: function alone, gcc -Os for Cortex-M3 / M4F on the PC. Not timed inside loopFOC, not tried on AVR, ESP32 or Cortex-M0.

| | F103, 64 MHz [cycles] | ESC1, 170 MHz [cycles] | error [%] | size [bytes] |
|---|---|---|---|---|
| dev | 62 | 21 | -3.44 .. +3.40 | |
| Arduino-FOC fork PR 19 (`_sqrtApprox` + `_invSqrtApprox`) | 348 | 55 | -0.18 .. 0 | 86 / 88 |
| sqrt, integers (sqrt_int.cpp) | 54 | 45 | -0.11 .. +0.12 | 104 / 116 |
| sqrt, float, one Newton step with other constants (sqrt_tuned.cpp) | 267 | 29 | -0.09 .. +0.09 | 64 / 60 |
| 1 / sqrt, PR 19 | 295 | 31 | -0.18 .. 0 | |
| 1 / sqrt, integers (inv_sqrt_int.cpp) | 59 | 50 | -0.09 .. +0.01 | 124 / 140 |

- The integers work on the bits of the float (exponent apart, mantissa in a polynomial): any normal float (one in 97 checked on the PC), NaN stays NaN, +infinity stays +infinity, 0 and negatives give 0.
- Both boards keep sqrtcost_*: flash a motor firmware before any motor test.

### Same day: square root of the FPU when the chip has one, integers otherwise (sqrt_auto.cpp)
Commit d4930a1, build 52726522644, ESC1 read twice (same text), F103 once. `#if __ARM_FP & 4`: instruction `vsqrt.f32`; else the integers above.

| cycles, mean | ESC1 (G431, FPU) | F103 |
|---|---|---|
| sqrt / 1 / sqrt, chosen by the compiler | 28 / 43 | 54 / 59 |
| `sqrtf` / `1 / sqrtf` | 57 / 77 | 643 / 804 |
| fork PR 19 | 55 / 31 | 348 / 295 |

- Error with the FPU 0.0000 %. Size with the FPU 28 + 36 bytes. `sqrtf` compiles to a call of the C library (errno), not to the instruction alone.

### Same day: final version of the library, 02b267b
Commit 05e21bf, build 52730315003, one reading per board, no motor. Integers without FPU, `vsqrt.f32` with an FPU, `sqrtf()` on AVR. AVR: `test_native/sqrt_avr/run.sh` (simavr, simulated ATmega328P, no board).

| Mean cycles | F103 (3946) | ESC1 | ATmega328P (simavr) |
|---|---|---|---|
| _sqrtApprox dev / new / sqrtf | 62 / 54 / 643 | 21 / 28 / 57 | 171 / 555 / 483 |
| _invSqrtApprox new / 1 / sqrtf | 59 / 804 | 43 / 77 | 1035 / 963 |
| error of _sqrtApprox new [%] | -0.112 .. +0.115 | 0.0000 | 0.0000 |
| error of _invSqrtApprox new [%] | -0.090 .. +0.005 | 0.0000 | 0.0000 |

- The integers on the ATmega328P: 1052 / 1346 cycles, slower than `sqrtf()` of avr-libc: hence the AVR branch.
- F103, fixcheck dev / new: loopFOC dc_current 7111 / 7086 cycles, other modes identical, firmware +80 bytes.
- Special values, dev -> new: -1: 3.3e38 -> 0; -infinity: +infinity -> 0; 0, +infinity and NaN: unchanged. Inverse of 0: 0. Denormals: right with FPU and on AVR, not with the integers (1e-40 -> 1e-40, inverse infinite).
- `__ARM_FP` alone is not enough: the old gcc of the Arduino Due defines it on a Cortex-M3, `__SOFTFP__` tells them apart.
- The 3946 keeps fixcheck_f103_sqrt and the ESC1 sqrtcost_esc1: flash a motor firmware before any motor test.

### Same day: shorter code of the library, 61ce8a1
Commit 20d8966, build 52741690716, one reading per board, no motor. No internal functions any more; with an FPU and on AVR the inverse is `1 / _sqrtApprox()`. Results identical to 02b267b bit for bit on a PC: all the floats for the integers, one in seven for the FPU (qemu).

| Mean cycles | F103 (3946) | ESC1 | ATmega328P (simavr) |
|---|---|---|---|
| _sqrtApprox new | 54 | 28 | 555 |
| _invSqrtApprox new | 55 | 61 | 1110 |

- F103: loopFOC dc_current 7086 cycles, firmware +88 bytes against dev. The other values are those of 02b267b.
- The 3946 keeps fixcheck_f103_sqrt and the ESC1 sqrtcost_esc1: flash a motor firmware before any motor test.

## 2026-12-30: #139 where the flash of the motor measurement goes (compilation only, asked by Candas)

Added to the same SimpleFOC program without it (envs `motorchar_*`, core 2.12, runs 52748058183 before and 52751612148 after):

| | F103 (no FPU) | G431 (FPU) |
|---|---|---|
| before | 15.8 KB | 15.1 KB |
| after | 15.0 KB | 14.1 KB |
| after, without `print()` | 14.1 KB | |

- The floating point done by software is a small part: the functions of the class take 12.0 KB on the F103 and 11.1 KB on the G431, so about 0.9 KB. Its routines are already in any SimpleFOC program.
- Largest: turning (`turn` 4.1, `save` 1.1, `finish` 0.9, `fit` 0.5), held (`step` 3.2, inductance 0.7, resistance 0.4), atan2 0.8.
- Saved: one linear solver instead of 3, one copy of the small repeated calculations, large tables at the end of the class. Results identical digit for digit
  (wheel with all sensors and rates, 20 random motors with encoder and without sensor, all the faults while turning).

### Same day: atan2 of SimpleFOC instead of the one of the compiler (Candas: "Ok on peut essayer le numéro 1")
`_atan2` (at most 0.0002 rad off), drivers 85ed7e1, run 52816819832. Before -> after, whole program in bytes: F103 64640 -> 63984, F103 without `print()` 63716 -> 63060,
G431 66060 -> 65376. Added by the measurement: 14.3 KB on the F103, 13.4 without `print()`, 13.4 on the G431 (1 KB = 1000 bytes).
- Simulator, no longer digit for digit but equivalent. 100 motors (300 to 399, 125 us) measured: Halls 95 -> 96, encoder 97 -> 97, SPI 96 -> 95, I2C 96 -> 96, no sensor 94 -> 94.
  KV, 90 % of the motors: 1.0-1.2 % -> 1.1-1.2 %; J 2.3-2.8 -> 2.3-2.7 %. All the faults: same verdicts, dead current sensor 10.6 A at most (10.7).
- `_atan2(0, 0)` can be NaN in SimpleFOC dev (#56): guarded in the class.
- The whole program fits in 65536 bytes, 1.5 KB left: an F103 with 64 KB of flash takes it only without anything else.

## 2026-12-30: #7 #139 one dead-time loss function for the compensation and the motor measurement (simulation only, asked by Candas)
Trial branch of the fork claude/project-thread-05r2np, 7608995 (on 195329a, the formula U i / (|i| + a)): `_deadTimeLoss()` in foc_utils, called by `setPhaseVoltage`. Trial copy of the
MotorCharacteriser in test_native/motorid/library/deadtime: calls it too, turns the compensation off while it measures, then sets its two values. The drivers branch does not depend on it.
`deadtime_after.py`: measurement, then encoder, foc_current 60 Hz, 250 us per step. True current ripple, harmonics 2-8 [mA], without -> with the measured values:

| power stage | measured U, a | 0.5 rad/s | 1 | 2 | 5 |
|---|---|---|---|---|---|
| ideal edges | 0.364 V, 0.009 A | 51 -> 11 | 76 -> 18 | 89 -> 26 | 97 -> 27 |
| circuit | 0.407 V, 0.089 A | 21 -> 13 | 33 -> 19 | 42 -> 22 | 45 -> 26 |

- Same as 195329a within 0.5 mA (2 rad/s, 6 cases), identical without compensation. -2 rad/s: same as +2. Values fitted by hand on the circuit stage (0.43 V, 0.13 A): 24 mA, no better.
- Measured U 15 % wrong either way: 22-23 mA instead of 22. Current loop at 200 Hz: 21 -> 11; at 20 Hz: 50 -> 30.
- Total speed ripple hardly moves (33 -> 35 mrad/s on the circuit stage at 2 rad/s, harmonics 1-8 11 -> 15; ideal edges 20 -> 4). With Halls the current ripple is that of their steps (124-199 mA), the compensation changes nothing there.
- Not done: calculation time, any board, `estimated_current` and the observer with the measured values.

Size, F103, whole program in bytes (runs 52821590387 and 52822141717):

| | with debug | SIMPLEFOC_DISABLE_DEBUG |
|---|---|---|
| without the measurement | 49644 | 44072 |
| with the measurement and its `print()` | 64000 | 57488 |
| without the measurement, `monitor()` called | 50248 | 45112, and 44108 with upstream PR 613 |

- The texts of SimpleFOC take 5.6 KB, 6.5 with those of the measurement. PR 613 (KY-google, SIMPLEFOC_DISABLE_MONITOR) removes 1.0 KB more, only when the program calls `monitor()`.
- `print()` of the measurement now writes through SimpleFOCDebug (drivers f390a1f): 63984 -> 64000, no gain by itself. Shared loss function: 64536 -> 64416.

## 2026-12-30: #139 velocity gains from the measured inertia and KV (simulation only, asked by Candas)
Trial branch of the fork claude/project-thread-05r2np: `tuneVelocityController(inertia, bandwidth)`, symmetrical optimum (a = 2.5) on the sum of the delays, bandwidth 0 = as fast as the delays allow.
`library/velocity/velocity_after.py`: the board measures the motor, then foc_current (200 Hz) and velocity, 125 us per step, target 20 % of the speed without load, reversal, load of 30 % of the torque.
Against the default gains of the library (P 0.5, I 10). Stable = back within 10 % after each of the three, ripple under 10 %. Wheel + random motors 300-313 (0 or 1 refused by the measurement):

| | random motors stable, default -> tuned | median time to the target | median dip under the load |
|---|---|---|---|
| Halls | 8 of 13 -> 12 of 13 | 0.16 -> 0.13 s | 17 -> 14 % |
| encoder | 13 of 14 -> 14 of 14 | 0.07 -> 0.11 s | 10 -> 12 % |
| magnetic SPI | 12 of 13 -> 13 of 13 | 0.08 -> 0.12 s | 10 -> 12 % |

- Wheel: P 0.79 I 21. Time to the target 0.14 -> 0.08 s with Halls (overshoot 61 -> 50 %), 0.13 -> 0.10 s with an encoder (28 -> 41 %).
- With a good sensor the default gains happen to suit most of these motors: the gain is not having to tune, not a better loop. With Halls it avoids an unstable loop on light motors.
- Halls: bandwidth = 6 pp x half of the target / 40. The one that fails (304) loses its speed when the load comes.
- Overshoot of 15 to 40 % (50 % and more on Halls): normal for a step with this method, a ramp on the target removes it. Not tried: slow loop, voltage mode, any board.
- **More unseen motors for the measurement itself**, encoder, 125 us: 89 of 100 measured on 400-499, against 97 of 100 on 300-399. So 93 % over 200 motors: the 94-97 given before was on a kinder draw.

## 2026-12-30: #139 the motor measurement made readable, motor.inertia (simulation only, asked by Candas)
`MotorCharacteriser` is now a header (what the program calls, the results) and a source (how it works: one commented function per stage with its formula, thresholds at the top, full names with units).
- Same results digit for digit: wheel with every sensor at 62.5 to 500 us, 24 random motors x 4 sensors (every value at full precision), all the faults.
- Size, whole program (runs 52827593613, then 52828340411 with the functions used once marked `inline`): F103 64000 -> 64752 -> 64496 bytes, without debug 57488 -> 58244 -> 57988, G431 65376 -> 66300 -> 65868.
  So 0.5 KB more, the compiler merges separate functions less well. Still under 65536.
- Trial branch of the fork, 52d04a9: `motor.inertia` next to KV and the resistance (of what turns, load included), `tuneVelocityController(bandwidth)` reads it. The trial copy in library/deadtime sets it. Wheel: same gains and same steps as before.
- **Load changed since the measurement** (`velocity_after.py --wrong`, inertia used / real, wheel + motors 300-306). Encoder: all stable from x 0.25 to x 4 (wheel: 0.32 s to the target at x 0.25, 0.10 at x 1, 0.06 at x 4).
  Halls, random motors stable: 6 of 7 at x 0.25, 7 at x 0.5, 6 at x 1, 5 at x 2, 2 at x 4 (the wheel shakes too, 26 % ripple). So with Halls, measure with the lightest load: too small a value is only slower.
- Trial branch of the fork, 6ea4912: the precise `_sqrt` of upstream PR 623 added (asked by Candas), so the bench gets the library of the simulations. Checked with that branch itself (integer path, the one of the F103): KV -0.1 % on the wheel with Halls, encoder and no sensor; same velocity gains.

## 2026-12-30: #139 cogging torque: how much of a turn is needed, waves chosen by SINDy (simulation only, asked by Candas)
`library/cogging/cogging_slow.py`: 5065 model with the three waves measured on the Phoque2 (14, 28 and 12 per turn: 14, 9.6, 3.4 mN m), noise and flaws of a real board. The motor turns with the usual velocity loop
of SimpleFOC (gains from tuneVelocityController()); torque = Kt iq - J acceleration - friction, fitted on 60 possible waves (12 on a part of a turn), the small ones dropped.
Error = cogging left once the found waves are taken out, rms; 8 rad/s; 2 starts:

| | time | encoder | magnetic, 1 deg off | waves kept (encoder) |
|---|---|---|---|---|
| whole turn, both ways | 1.5 s | 4 % | 14 % | 12 14 28 |
| whole turn, one way | 0.8 s | 4 % | 14 % | 12 14 28 |
| 1 electrical turn, both ways | 0.2 s | 25 % | 40 % | 14 28 |
| same, motor without the 12 per turn | 0.2 s | 4 % | | 14 28 |

- One electrical turn finds the 14 and 28 waves, never the 12 (not a whole number per electrical turn, 20 % by itself). A whole turn takes 0.8 s, so nothing to gain from less. At 2 and 4 rad/s: same errors.
- One way is enough. At 16 rad/s (first version of the fit) one way fails, both ways 6-10 %.
- Always the right waves: noise x3, current gain 4 % off, inertia 10 % off (error 7-10 %). No cogging: none found. Cogging 5 times weaker: 14 and 28 both ways (20 %), only 14 one way.
- Off-centre magnetic sensor: 27 and 29 appear beside 28, the image of its error; correcting the sensor first should remove them (not tried).
- The 14 to 26 s of 2026-12-29 came from dragging the rotor with a turning vector, which lets it swing. The velocity loop does not.
- Acceleration through a second difference of the smoothing bump: with the formula sampled, fits above 4 rad/s were absurd.
- Needs the configuration keys cogph, cog2, cog3 of Arduino-FOC-sim (PR of the same day). Not tried: compensation with the result, other motors, the calculation on the board (60 waves = 121 unknowns are too many for its memory), any board.

### Same day: light calculation for the board, and the compensation (Candas: "Ok")
`library/cogging/CoggingMeter.h` + `cogging_board.py`. One turn at 8 rad/s, mean torque in 128 parts of the turn, then each wave alone by a sum (over a whole turn they do not mix, no matrix), at most 6 kept;
used through `motor.feed_forward_current.q`. Added to a program on the F103: 1.9 KB of flash, 0.9 KB of RAM (runs 52834778123, 52835056777). Calculated in small pieces so that loopFOC() goes on (0.8 s here).
- Same waves as the full fit: 14, 28, 12, 4 % off (7 % with the default gains; encoder); same cases right (noise, gain, inertia, no 12). With no cogging a false wave of 0.8 mN m at 42 per turn (6 per electrical turn), harmless.
- True speed ripple, rms / speed, without -> with, one start each:

| | 0.5 rad/s | 1 | 2 | 4 |
|---|---|---|---|---|
| encoder, default speed gains | 99 -> 37 % | 73 -> 25 | 52 -> 19 | 34 -> 15 |
| encoder, tuneVelocityController() | 187 -> 44 % | 135 -> 37 | 97 -> 24 | 70 -> 10 |
| magnetic, 1 deg off, default gains | 98 -> 30 % | 72 -> 26 | 51 -> 20 | 33 -> 16 |

- What is left is mostly the delay of the current loop. At 2 rad/s, default gains, current loop at 200 / 400 / 800 Hz: 19 / 12 / 7 % left.
- **tuneVelocityController() is worse than the default gains against cogging** on this light motor (P 0.21 against 0.5): its delay counts the filters at full price, so the "fastest" bandwidth is careful. To review.
- Encoder without index: its zero changes at each power up, the waves must be measured again. A magnetic sensor keeps them.
- Not tried: holding a position, torque mode, other motors, light or heavy load, any board, calculation time.

## 2026-12-30: #139 tuneVelocityController() made firmer (simulation only, asked by Candas)
Trial branch of the fork 27268f7. Before, all the delays were added as if they were pure delays: too careful. Now each filter counts for its real phase, margin of 35 degrees, and the integral acts 7 times
below the bandwidth (2.5 before). Six variants tried (ratio 4 to 10, margin 25 to 46). `velocity_after.py`, wheel + motors 300-307 (encoder, magnetic, Halls), default / before / now:

| | encoder | magnetic | Halls |
|---|---|---|---|
| random motors stable | 8 / 8 / 8 of 8 | 7 / 7 / 7 of 7 | 4 / 6 / 6 of 7 |
| median time to the target [ms] | 105 / 138 / 75 | 139 / 123 / 69 | 219 / 138 / 125 |
| median overshoot [%] | 22 / 14 / 9 | 26 / 15 / 11 | 29 / 34 / 14 |
| wheel, overshoot [%] | 28 / 41 / 27 | 21 / 38 / 25 | 61 / 50 / 34 |

- (encoder and magnetic, now: from the variant with the same settings.)
- Load changed since the measurement, inertia used / real. Encoder, 5 motors + wheel: all stable from x 0.25 to x 4. Halls: 7 of 7 at x 0.5, 5 of 7 at x 2 (as before).
- Cogging of the 5065, encoder, speed ripple at 0.5 / 1 / 2 / 4 rad/s: 98 / 77 / 59 / 35 % (before 187 / 135 / 97 / 70, default gains 99 / 73 / 52 / 34); with the compensation 39 / 25 / 21 / 15 %.

## 2026-12-30: #139 fewer motors refused by the measurement (simulation only, asked by Candas)
MotorCharacteriser (drivers branch claude/project-thread-05r2np), 125 us, reference library = dev + precise _sqrt. Each refused motor of the sets 300-399 and 400-499 looked at one by one. Causes and corrections:

| Cause | Correction |
|---|---|
| lowest voltage level taken during the ramp, while the rotor still swings (very low resistance) | taken on the way down, rotor in place |
| launch at low speed: back-EMF given in advance = back-EMF constant x a speed not known well enough, wrong by 0.2 V = 4 A under 0.05 ohm | the back-EMF itself for the first 50 blocks |
| less and less current after each failure, until friction wins | x 0.6 after an overcurrent, x 1.3 if the rotor did not start; during the test, more again if it no longer speeds up |
| absurd speeds from Encoder::getVelocity() when it trembles on an edge | bounded by the back-EMF |
| test too short to separate inertia from friction | done again for 4 s if the halves or the margins are not good enough |
| flux = sum(emf x speed) / sum(speed squared): noise of the speed counted twice | two speeds with separate noises |
| Lq 5 to 19 % too low under 0.1 mH: the rotor trembles during the pulses | corrected with flux and inertia at the end |

| measured of 100 | before | now |
|---|---|---|
| 300-399 encoder / Halls / SPI / I2C / none (used for the settings) | 97 / 96 / 95 / 96 / 94 | 100 / 99 / 99 / 100 / 98 (version before the last safety changes) |
| 400-499 encoder (used for the settings) | 89 | 95 |
| **500-599, never used**: encoder / Halls / SPI / I2C / none | 93 / - / - / - / 95 | **98 / 97 / 97 / 98 / 99** |

- Errors on 500-599, encoder, median / 9 of 10: R 0.1 / 0.4 %, Ld 0.5 / 2.0, Lq 0.7 / 1.6, KV 0.2 / 0.9, inertia 0.9 / 2.0, total friction 1.3 / 7.9. At 62.5 us 40 of 40 motors, at 250 us 40 of 40 (39 before).
- One motor (572) has its inertia 14-17 % too high with every sensor, outside its margin (7 % before): not explained.
- Still refused: inductance x current more than twice the flux (402, 420, 541), light rotor with strong friction (401, 439), 449, 554 (very low resistance), 550 and 597 with some sensors.
- **Current sensor that dies while the motor turns: the "11 A at most" written before was one single moment.** 14 moments tried now (limit 5 A), old version: 94 A for 23 ms just before the launch, 31 A for 14 ms while turning.
  New: a check before each launch that the sensors still see the current (3 A then), 21 A / 6 ms at worst while turning. A first version of the corrections was much worse (84 A): only seen by moving the moment of the fault.
- Tried and dropped: tighter limit of the current loop output (hides the fault: 28 A for 66 ms), tighter "current not where asked" threshold (loses 5 motors of low resistance).
- Supply that falls to 18 V: seen before each new launch, the held voltage must give the same current as before.
- All faults: same answers as before on the 45 faults x 3 sensors. The wheel alone: 62.5 to 500 us, encoder / Halls / none, all measured (one version refused everything except at 125 us: check all the steps).
- Program on the F103: +0.8 KB (65288 bytes with SimpleFOC: 248 bytes left on 64 KB).

## 2026-12-30: #139 cogging on other motors, and while holding a position (simulation only, asked by Candas)
`library/cogging/cogging_motors.py`, CoggingMeter with 48 or 96 waves per turn (`COGGING_WAVES`). Cogging sizes assumed, waves = slots, poles and their common multiple. Speed ripple at 2 rad/s, encoder, without -> with, 2 starts:

| motor | waves put in | 48 waves | 96 waves |
|---|---|---|---|
| 5065 (12N14P) | 14, 28, 12 | 59 -> 24 % | 57 -> 22 % |
| gimbal, 5.6 ohm | 84, 14, 12 | 39 -> 39 % | 39 -> 8 % |
| small drone, 920 KV | 84, 14, 12 | 98 -> 101 % | 97 -> 49 % |
| robot 36N42P | 36, 42, 252 | 84 -> 36 % | 82 -> 35 % |
| hub wheel | 30, 27, 270 | 3.1 -> 1.3 % | 3.0 -> 4.0 % |

- 84 per turn is over 48: it folds back to 44 (128 parts per turn), a wrong wave, no gain. 96 waves (256 parts, finer steps) finds it. On the heavy wheel, 96 finds false waves: its large inertia multiplies the noise of the acceleration.
- Magnetic sensor 1 deg off, 96 waves: 84 is seen as 83, 84, 85, 86 and the compensation works as well (gimbal 37 -> 10 %).
- **Holding a position** (angle control, P 15, steps of 0.1 rad, 0.4 s each, 46 positions, encoder), rms error from 0.2 to 0.4 s, without -> with [mrad]: 5065 13.2 -> 4.7, gimbal 15.7 -> 5.4, drone 19.9 -> 12.9, robot 26.1 -> 15.8, wheel 4.5 -> 4.2.
  Current while holding: 0.69 -> 0.59 A on the 5065. It does not show the cogging well: the dry friction holds a part of it.
- Not tried: any board, several angle gains, loads.

## 2026-12-30: #139 bench session prepared (simulation only), and energy sent back to the supply by the measurement
Session: docs/motor-session.md. Firmware env esc1_motorsession (build 52852467589, 78.6 KB of flash, 5.5 KB of RAM), Arduino-FOC trial branch 27268f7, drivers 698263b. Nothing flashed.
Found by playing it on a simulated ESC1 with a supply that takes no energy back (all the earlier simulations had an ideal supply):
- **The measurement raised the bus voltage**: it brakes the rotor at 60 % of the current limit. Wheel at 12 V: above 18 V with 100 uF to 1000 uF (session cut). Random motors 500-529, 470 uF, bus voltage / supply:

| 30 motors, encoder | before | now |
|---|---|---|
| highest bus / supply, median / 9 of 10 / worst | 1.59 / 2.12 / 2.31 | 1.01 / 1.05 / 1.21 |
| measured | 21 | 30 |
| KV error, median / worst [%] | 8.9 / 27.9 | 0.5 / 2.4 |
| inertia error, median / worst [%] | 9.8 / 31.9 | 0.9 / 4.0 |

  Without sensor: 21 -> 30 measured. The wrong values were given without a refusal: the voltage of a duty cycle follows the bus, and the measurement does not know the bus voltage.
  Correction: the rotor slows down by itself until its back-EMF is under R x I + dead-time loss, then it is pushed back. 500-599 with that supply: encoder 97, no sensor 98 of 100; Halls, SPI, I2C 40 of 40 (500-539).
  Worst bus x 1.60 (581, refused after 4 launches). The wheel is also a little more precise (inertia 0.5 % instead of 3.4 %).
- A wheel still turning when the measurement starts gives wrong values (friction, 5.4 A): the session waits 1.5 s, motor off. Not corrected in the class.
- `tuneVelocityController()` without a bandwidth is too fast for Halls at 2 to 4 rad/s: the speed swings by 3 rad/s. 3 Hz given: 0.06 rad/s, 9 % of overshoot. The default gains (0.5 / 10) overshoot by 70 %, the wheel is braked and the bus rises: not in the session.
- After an `initFOC()` without sensor, the direction stays set: a sensor linked later is then not checked, and the wheel stalls at the current limit. `sensor_direction = UNKNOWN` and `zero_electric_angle = NOT_SET` first.
- characteriseMotor(0.8 V) on this stage: R 0.35 for 0.166, Ld 0.36 to 0.38, Lq 0.52 to 0.54.
- 11 faults that must stop it: all stopped, motor off. 5.4 A real at most (current sensor dead from the start). Tool checked against a fake serial port: whole session, Ctrl+C, go question.
- Needs Arduino-FOC-sim with `pin_vbus`.

## 2026-12-31: #139 the motor measurement on very low resistances, the 5065 (simulation only, asked by Candas)
Drivers 9295683, `test_native/motorid/library/low_resistance.py`: 5065 of the Phoque2 (0.031 ohm, 11 / 16.5 uH, 12 V) and random motors of 0.015 to 0.06 ohm, supply that takes no energy back, sensor noise 0.05 A. The test uses 60 % of the limit. Nothing flashed. Goal fixed first: 95 of 100 at 20 A, R 2, KV 2, L 5, inertia 5, friction 10 %.
- Before, encoder: 14 / 21 / 21 of 24 measured with a limit of 5 / 10 / 20 A. 5065: always measured, friction -19 / -6 / -4 %.
- Cause: the current ripple in one PWM period is as large as the current itself, so the dead time takes less voltage than the formula (which used the mean current). Now each phase is calculated at its two switching instants. More current helps too.
- The rotor slowed down by itself before being pushed back: more than 6 s with little friction, then a new launch on a turning rotor. Now it is braked, never more than the resistance can turn into heat. A first try that counted the dead time as heat raised the bus 2 to 4 times: it takes voltage, not energy.

| limit 20 A, 125 us | measured | R | Ld | Lq | KV | inertia | friction |
|---|---|---|---|---|---|---|---|
| 5065, encoder, error [%] | 4 of 4 | 0.4 | 1.4 | 0.9 | 0.8 | 1.1 | 1.1 |
| random 200-299, never used, 9 of 10 within [%] | 100 | 0.2 | 4.5 | 3.9 | 2.2 | 3.0 | 14.4 |
| the same, worst [%] | | 1.0 | 7.7 | 23.4 | 3.8 | 5.7 | 54.5 |

  Random 100-199 (used for the braking): 98. Halls, SPI, none (200-229): 30, 30, 29 of 30. Limit 5 / 10 A: 23 / 29 of 30; 5065 friction 1.3 / 0.7 %. 250 us per step: 20 of 20 but KV 4.7 and friction 37 %, bus x 2.2 once. 5065 at 250 us: friction 8.6 %.
  Goal reached for the number, R, L and inertia; KV just missed, friction missed.
- KV margin too small there (right 54 times of 100): widened, 84 of 100. On usual motors it is now wider than needed (median 1.7 % instead of 0.9, right 97 of 98).
- Usual motors 500-599, encoder: 98 measured (97 before), KV 0.95 %, inertia 1.8, friction 7.4 % for 9 of 10; bus x 1.04 for 9 of 10, 1.45 at worst.
- 45 faults, encoder and no sensor: same answers as before. Current sensor dead while turning, 6 moments: 11 A at worst for the wheel (23 before), 45 A for the 5065 with a limit of 20 A (the same before).
- Bench session replayed (session_sim.py): 24 cases of 24 end as expected, bus 13.4 V at most when healthy.
- **loopFOC() with velocity_openloop to turn the rotor** (Candas' question; drivers 405bdd4, not kept): works, same precision with encoder, Halls and SPI, but 80 bytes more of flash and 20 of RAM on F103 (65916 against 65836), and wrong with I2C (KV 3.7 %, inertia 12.6 % for 9 of 10): loopFOC() reads the sensor before it sends the voltage. The measurement already uses the PIDs, Park, and setPhaseVoltage() of the library; velocity_openloop alone imposes the movement, so it shows neither inertia nor friction.
- Size on F103: 65836 bytes for the whole program, 550 more than before; a C8 (64 KB) needs it without print() or without the debug texts. The copy in library/deadtime now has its own dead-time calculation again (the ripple is not in `_deadTimeLoss()`); compensation as good as before.
- Not tried: any real board, the Phoque2 stage (DRV8323), 0.02 mH with a PWM other than 16 kHz.

## 2026-12-31: #139 the motor measurement on gimbal motors, and wrong settings seen (simulation only, asked by Candas)
Motors and sensors that Candas owns: GM5208-12 with AS5048A, MKS YT2804 with AS5600, AMT103, optical encoder of 600 lines, 6354 without sensor; `test_native/motorid/library/own_motors.py`, new drivers commit (pinned in platformio.ini). Goal fixed first: every start measured, R and KV 2, inductances and inertia 5, friction 10 %. Data sheets: 15.2 ohm between wires and KV 24 (GM5208), 5.1 ohm, 2.8 mH, KV 220 (DFRobot 2804, same size). Inductance of the GM5208, inertias, frictions and cogging are estimated. Nothing flashed.
- Before: the GM5208 was refused almost everywhere ("halves differ", "not followed"), 23 groups of 156 within the goal. Causes: too much current for so light a rotor without sensor, speed limit calculated for the full current.
- Changes: less current once followed without sensor; every stage up to 4 times longer when the noise is large for the test current; pulses shorter than L / R; one coast of two without any current (friction only); smoothed current in the checks.
- Now, 4 starts, Halls / encoder / SPI / I2C / none: wheel, 5065, YT2804 within the goal on every board tried (ESC1 sense, and 0.5 V/A except the two large ones); GM5208 within the goal with 0.5 V/A. On the ESC1 it is refused at one start of 4 (0.6 A is 13 times the noise, the friction 23 mA is under one ADC step); at 1.5 A 12 starts of 12, inertia up to 5.9 %, friction 13 %. With a camera (J x 5.5) on the ESC1: inertia -12 %.
- AMT103 (48 and 2048 lines) and 600 lines: same results. The optical one adds its own friction and inertia to the motor (data sheet: at most 2 mN.m and 35 g.cm2) and allows 2000 rpm; the test stayed under 1420 rpm on the 5065. 6354 (R 13.5 and 27 mohm), encoder or no sensor: 16 of 16, all within 1.5 %.
- 62.5 and 250 us, gimbals: within the goal (friction 9.6 % at 250 us).
- Random motors, encoder, 500-599: 98 measured; 9 of 10 within R .4, Ld 1.3, Lq 1.8, KV 1.1, inertia 1.7, friction 5.2 % (7.4 before). 700-749, never used: Halls 46, encoder 48, SPI 47, none 48 of 50; inertia 2.4, friction 8.7 %, worst 11 and 72 % (none).
- Low resistance, 20 A, 200-248: encoder 48, none 46 of 49 (100 of 100 with an encoder before); inductances better (Ld 0.7 % instead of 4.5), friction worse for 9 of 10 (23 % instead of 14) and better at worst (25 instead of 55 on 24 motors): coasting without current does not help there. Not corrected.
- Wrong settings: 14, 16 and 7 pole pairs told for 15, or a frozen sensor: refused with an encoder (new reason, `pole_pairs_seen`); not visible with Halls or without sensor. Rotor turning at the start: the case tried here did NOT turn the rotor (void, see the next entry). Supply voltage, current gain, extra load: still not seen.
- 49 faults, 3 kinds of sensor: every other answer as before. Current sensor dead while turning, 8 moments: 10.5 A at worst, over 6.5 A for 4 ms. Program held up 5 ms: 27 A for 4 ms (23 before).
- Bench session replayed: 24 cases of 24 as expected, bus 13.4 V when healthy.
- Projecting the current on the estimated rotor angle instead of the back-EMF angle: worse, not kept.
- Not tried: any real board, steppers (three-phase motors only).
- Size (build 52931196853): F103 67068 bytes with `print()`, 65992 without, 60432 with SIMPLEFOC_DISABLE_DEBUG (the only one for a 64 KB chip); G431 68204; bench session 80156 bytes on the ESC1. About 1.2 KB more than before.

## 2026-12-31: #139 rotor turning at the start, wrong supply or current gain, 6PWM, automatic check (simulation only, asked by Candas)
Drivers 5b55ce3. Nothing flashed.
- **Correction**: the "rotor already turning" case of the entry above never turned the rotor (velocity_openloop moved nothing there). Now a voltage vector really turns it at 2 to 20 rad/s before the start (wheel, and three times its inertia), speeds checked on the trace.
  - The waiting works: 16 starts of 16 right. Without it, about half refused or wrong (friction -23 to +22 %, Ld -16 %, inertia -6 %).
  - NEW DEFECT found and fixed: the driver short-circuits a fast rotor during the first pause, 23 A real at 20 rad/s for a limit of 5 A (34 ms over 6.5 A), no stop. Now the driver goes off above the limit and tries again 0.4 s later: 5.6 A at most.
- Wrong supply voltage or current gain: not measurable by the board alone (everything scales). If the program gave KV and R (BLDCMotor(pp, R, KV)), compared at the end: `supply_scale`, `sense_scale`, and a line CHECK in print() over 12 and 15 %. 22 V for 26 told: 0.84; 36 V: 1.38; sensors 20 % low: 0.80, 30 % high: 1.30; 7 pole pairs for 15 without encoder: 2.14. No false alarm with values given 8 % off. A warning, not a refusal.
- 6PWM with three current sensors, wheel, 5065, 6354, GM5208, YT2804: same precision as 3PWM with two (R within 1.7 %), GM5208 on the ESC1 sense at 1 A as before (inertia -8, friction 12 %).
- Automatic check: `test_native/motorid/library/check.py`, workflow motor-measurement, on every change of the measurement: motors on the shelf, 6PWM, faults (answers in check_faults.txt, highest real current), random motors, same code in the drivers repository. Defects put on purpose: inertia 6 % wrong, dead time 30 % wrong, sensor check removed, no wait for the rotor: all four seen. Not seen: the old current level without sensor (FOLLOW_PART 1), harmless on these motors since the speed limit was corrected.
- Bench session replayed: 24 cases of 24 as expected.
- Size (build 52936077099): F103 67472 bytes with `print()`, 66192 without, 60632 with SIMPLEFOC_DISABLE_DEBUG; G431 68636; bench session on the ESC1 80376. Workflow motor-measurement: five parts green (run 52936074844).

## 2026-12-31: #146 virtual bench on the simulator with the two-part eddy currents, before / after (no board, asked by Candas)

Submodule `ext/arduino-foc-sim`: 6cf74fa -> b6a4e05 (Arduino-FOC-sim dev). Same firmware, libraries (d0f4aa3, 5cfdabf, ae7b3ad, d0f4aa3 + b691018) and seeds, 64-bit builds.

**Option off: not one digit changes.** Compared byte for byte, before against after:
- 10 board builds (gd32f130, esc1, f103 cal / combo / dev, 3 simulated boards, phoque2, phoque2-wheel) x 5 scenarios (speed with reversal and coast, torque, open loop, locked
  rotor, load + bus drop + stuck hall) x 2 seeds, and 10 runs with `circuit=1`, saturation, `esr`, one-part eddy currents, `adc_shunt`: 110 of 110 (console and 1 ms trace);
- `fuzz_campaign` seeds 0-99 (4 with an anomaly, the same); hall_faults, startup_hall, startup_load, saturation, vbus_sag, abrupt;
- motorid: bench, legs, selfcal, inputs (19 cases), openloop (16 cases); benchsim default and `compare`;
- the motor measurement class in the library (`one_object.py`, halls and encoder, 2 PWM periods per step, 2 starts).
- About 1.4 x faster (processor time of the 110 runs: 202 -> 142 s).

**Option on**: new keys `ed2`, `eq2`, `fe2`, `feq2`, and `eddy=2`, which sets the measured values of the 6427 wheel (`eddy=1`: one part, the ESC1 values). Against the local copy of 2026-12-30
(patches in project files `foucault-6427`): phase currents identical to the last bit, off, with one and with two parts. Rms / pk-pk of the phase current within the PWM period, `f103_cal`, mA:

| | 5 rad/s | 11 rad/s |
|---|---|---|
| board (2026-12-17) | 32.8 / 129 | 57.1 / 200 |
| no eddy currents | 20.8 / 72 | 41.6 / 145 |
| `eddy=1` | 25.4 / 88 | 50.8 / 177 |
| `eddy=2` | 34.3 / 126 | 67.3 / 236 |

1 to 2.5 % above the values of 2026-12-30 (pk-pk up to 7 %) with the same currents: the script that found the start of the PWM period was not kept, the model's own is used here.

Off by default: it does not explain the low speed gaps to the board (2026-12-30). Not replayed: `dt_shape.py` (experimental library build), the bench session rehearsals, 32-bit builds.

## 2026-12-31: current ripple left once every fix is in, source by source (simulation only, asked by Candas, no issue)
Last step of the 2026-12-29 entry "each improvement added" (per leg values, gains, hall table, zero before the start with the low sides on). Each defect of the model made ideal one at a time, then left alone on an ideal board.
`circuit=1`, 12 ordinary boards x 2 seeds, 2 rad/s, 24/24 runs completed in every case; foc-testbench 0c420f0, Arduino-FOC-sim b6a4e05, library 195329a + patches/deadtime-per-leg.patch. Medians. Current = true dq current, harmonics 1-8 [mA];
slow speed = harmonics 1-12 of the electrical turn, all speed = sd [mrad/s]; sound = A-weighted torque.

| | current | slow speed | all speed | sound |
|---|---|---|---|---|
| every fix in | 20.5 | 15 | 45 | 0 dB |
| legs ideal (no loss left to correct) | 12.5 | 11 | 44 | +2 |
| halls ideal | 17.1 | 12 | 43 | 0 |
| legs and halls ideal | 8.0 | 9 | 43 | +2 |
| legs, halls, edge jitter and reading noise ideal | 5.1 | 2 | 25 | -36 |
| no reading noise | 20.5 | 12 | 31 | -20 |
| noise / sqrt 2 (2 samples, independent noise) | 21.0 | 13 | 38 | -3 |
| noise / sqrt 10 | 20.4 | 12 | 33 | -9 |
| 62.5 us loop | 21.6 | 16 | 34 | -7 |
| no once per turn bump | 21.0 | 15 | 36 | 0 |
| gains, sensor zeros, back-EMF shape, Ld = Lq, edge jitter: each ideal | 19.6-20.9 | 14-15 | 41-45 | 0 / +0.6 |
| alone on an ideal board: legs / halls / back-EMF shape / noise / jitter / anything else | 16.3 / 8.1 / 5.0 / 4.7 / 2.9 / <= 0.3 | | | |
| **velocity from the measured sector widths (`SV2`)** | 17.1 | 12 | 43 | 0 |
| **loss curve measured per leg (`all_curve`) instead of the formula** | 13.1 | 12 | 44 | 0 |
| **both** | **10.2** | **8** | 43 | 0 |
| added: sensor zero 10 mA off / A, B gains 4 % apart / wheel torque 4.9 mNm at 2x | 29.9 / 21.8 / 19.8 | 38 / 15 / 17 | 56 / 44 / 45 | 0 |

- **Two sources make the pattern: the shape of the leg loss (3rd harmonic, 13.6 mA: the loss differs between the two current signs, the formula is symmetric) and the halls.** The hall table is right (the exact table changes nothing, 3 boards); the
  speed comes from HallSensor, which counts 60 deg for every sector (`SV0`). `SV2` uses the widths of the table.
- Paired with "every fix in": curve better on 24/24, SV2 20/24, both 24/24. The curve was judged not worth it on 29/12 (10-15 %) because the sensor zeros hid it; with perfect zeros that entry already had 25 -> 16.
- **Reading noise does not make the current pattern, it makes the speed wander and the hiss.** 2 samples: all speed better on 24/24, current on 9/24. Upper bound: on the GD32 board part of the noise is common to two readings close together (#106).
- Check, 8 boards: ngspice leg table 2 rad/s 20.2 -> SV2 17.8, curve 16.1, both 12.0, noise / sqrt 2 21.1; `circuit=1` 5 rad/s 24.9 -> 24.1, 21.2, 18.2, 27.4. At 5 rad/s legs alone ideal is worse (34.4): the leg error and the 6th harmonic of the back-EMF partly cancel.
- `SV3` (average of 6 sectors) doubles the speed wander: no.
- Limits: model only, assumed defects. An ideal board gives 0.2 mA, so nothing is unexplained in the model; it cannot show a source it does not contain. On the board ~8 mA of 6th harmonic had no cause (29/12), and the true current while turning was never recorded for long enough.
  Scripts and raw results: project folder ondulation-historique/reste.

## 2026-12-31: loss of a leg with one shape per current sign, and the speed from the true Hall sector widths (simulation only, asked by Candas, no issue)
Follows "current ripple left once every fix is in" above. The loss differs between the two current signs; today's formula has the same shape for both. New: U i / (i + i1) for i > 0, r U i / (|i| + i2) for i < 0 (U, r, i1, i2), plus a height
and a shift per leg as before. The board measures the loss curve (wheel still, 11 currents, both signs, `selfcal curve=`) and the values are fitted on it: `compensate_all.py` cases `all_sign` / `all_sign5` (fit in Python, not on the board),
firmware command `DG`, library patch deadtime-per-leg.patch. Typical `circuit=1`: i1 0.05 A, i2 0.4 to 0.5 A, r 0.86, U 0.45 V.

Median true current ripple, harmonics 1-8 [mA], all runs completed:

| | `circuit=1`, 2 rad/s, 8 boards | ngspice leg table, 2 rad/s, 6 | `circuit=1`, 5 rad/s, 6 |
|---|---|---|---|
| all fixes up to 29/12 | 19.2 | 21.5 | 24.9 |
| + one shape per sign + `SV2`, 11 currents | 12.9 | 10.3 | 20.1 |
| same, 5 currents (1.06, 0.53, 0.27, 0.13, 0.09 A) | 13.2 | 9.1 | 23.1 |

- As good as the whole curve + `SV2` (12 boards 10.3, ngspice 12.0, 5 rad/s 18.2), within the spread. Same U on both signs (3 values): 15.0 / 19.0, not enough on the ngspice stage. Same shape fitted on the curve (2 values), without `SV2`: 20.4, no gain: the
  difference between the signs is what counts, not the finer measurement.
- **5 currents only if the smallest, 0.09 A, is one of them**: 2.1 / 1.06 / 0.53 / 0.27 / 0.13 A gives 29.5 mA, worse than no change (the fit goes wrong). These are 5 of the 11 levels solved together: a measurement with 5 levels only was not run.
- Speed: no change beyond the scatter (total 45 -> 44 mrad/s).
- Cost: same operations per leg as today's formula, one comparison more; not timed on the F103.
- `SV2` (bench firmware, needs the measured hall table) ran on the real wheel at +-1 rad/s on 16/12 without stalls; its effect on the ripple was never measured. Not in SimpleFOC. The sign formula never ran on a board.
- Video with these two steps added (virtual board 2, 143 -> 22 -> 18 -> 12 mA): project folder ondulation-historique/video.

## 2026-12-31: Candas1/simplefoc-work#147 one object that starts every part of a SimpleFOC motor, on top of the library (simulation only, asked by Candas)
`src/focsystem/FocSystem.h`, library dev ae7b3ad unchanged, Arduino-FOC-sim b6a4e05; `test_native/focsystem/run.py [--boards]`. 24 mistakes, each with the plain library and with the object. No real board, calculation time not measured.

- **It can be added on top.** Right program with and without the object: identical to the bit (gimbal + magnetic sensor, hub wheel + halls, stepper, hybrid stepper; STM32F103 and G431 simulated with their own low-side code).
- Size, with the object against the same program without (build 52944269725): F103 72432 / 70408 bytes of flash (+2.0 kB, +2.9 %), G431 78272 / 76136 (+2.1 kB, +2.8 %), +52 bytes of RAM, messages included.
- The library prints a warning or an error for 9 of the 24, only with `motor.useMonitoring()`; without it, for none.

| mistake | plain library: what the motor does | said (monitoring on) | object |
|---|---|---|---|
| `driver.init()` missing | does not turn; STM32 simulated: program stops (access to address 0) | yes (generic board) | cannot be written |
| `current_sense.init()` before `driver.init()` | generic board: nothing; STM32 simulated, low side: program stops (access to address 0) | no | cannot be written |
| `motor.init()` before `driver.init()` | does not turn | yes | cannot be written |
| `current_sense.linkDriver()` missing | does not turn | yes | cannot be written |
| `current_sense.init()` missing | does not turn | yes | cannot be written |
| hybrid: `current_sense.linkDriver()` after `motor.linkCurrentSense()` | the current sense forgets the hybrid motor, start refused | yes, misleading | cannot be written |
| `linkCurrentSense()` missing, foc_current | does not turn, "Ready" printed | yes | refused, nothing powered |
| one current pin only | turns, 1.6 A instead of 0 | no | refused, nothing powered |
| `sensor.init()` missing (SPI) | STM32 simulated: program stops | no | refused, nothing powered |
| `linkSensor()` missing | does not turn | yes | refused, nothing powered |
| estimated_current without the resistance | does not turn | no | refused, nothing powered |
| `initFOC()` missing (`begin()` for the object) | held at 1.2 A, does not turn | no | stays off, message |
| `motor.enable()` after a failed alignment | held at 1.2 A, does not turn | the failure only | stays off |
| running: `motor.voltage_limit` 6 -> 1 V | ignored, 30 rad/s | no | applied, 15.8 rad/s |
| running: torque mode that cannot run (#117) | last voltage held, 0.3 A | no | motor off, message |
| running: `MLU-1` (negative limit) | turns backwards, -16 rad/s for +30 | no | last limit kept, message |
| `motor.voltage_limit` above the driver's | reduced by the library, harmless | no | warning only |
| own `PID_current_q.limit` before `init()` | replaced by motor.voltage_limit | no | warning only |
| magnets given as pole pairs | blocked, 1.1 A | yes | warning only: this check of the library has false alarms (#126, #127) |
| alignment voltage 3 V on 0.155 ohm | 18.7 A | no | current printed before (19.4 A), only if the resistance is given |
| 12 pole pairs for 11 | blocked, 1.1 A | no (inside the tolerance) | **missed** |
| supply set after the start | motor limited, 20 rad/s for 25 | no | **missed** (right when set before `begin()`) |
| supply given twice too high | half the voltage | no | **missed**: needs a measured supply |
| current gain 3 times too low | 7.0 A for a limit of 3 A | no | **missed**: needs an outside reference |

- Needs a change of the library: a common `init()` for the sensors (each class has its own, so the program must give a function); refusing a wrong value when it is written (the object sees it at the next `run()`); the reason of a failed alignment (0 or 1 today,
  the text goes to the serial port only); parts that cannot be called around the object. `linkCurrentSense()` is not virtual: through a `FOCMotor*` a hybrid motor is forgotten, the object keeps the right type.
- A limit of 0 is accepted: it is a way to stop the motor.

### #147 with an object for the B-G431B-ESC1 board (simulation only, Candas "Ok pour tout")
`src/focsystem/Esc1Board.h`, given to `FocSystem` in place of the driver and of the current sense: pins, current gain, supply voltage measured (`A_VBUS`, 187/18). Arduino-FOC-sim 7216525, library dev ae7b3ad unchanged, simulated
STM32G431 with the library's own code for this board, 6PWM, hub motor + halls, 24 V, 25 rad/s; `run.py --boards --setups esc1`. No real board.

- Of the 4 mistakes missed before, 3 are now corrected: the run is **identical to the bit** to the one of the right program. The number of pole pairs is still missed.

| mistake | plain library | FocSystem + Esc1Board |
|---|---|---|
| supply given twice too high | alignment fails, does not turn | measured one used, warning |
| supply set after the start | 20 rad/s for 25 | measured before the start; written later: put back, message |
| current gain 3 times too low | 8.5 A peak after the start, 5.9 A for the right program | gain of the board put back, warning |
| 16 pole pairs for 15 | 7.3 A peak, does not turn, no message | **missed**, the same |
| board on USB only (4 V), program made for 24 V | alignment fails, 0.4 A | refused, nothing powered (range 8 to 28 V, our choice) |

- The 6 start-up mistakes (order, missing init, missing link) also give the right run to the bit; plain library: does not turn, or the program stops (2 of 6).
- A gain up to 20 % away from the board's is kept: it can be a calibration. `skip_align` is set, as in the example of the library: phases and signs are known.
- The voltage reads right while the motor runs too (from the conversions of the current sense, `analogRead()` would stop them); nothing watches it then. The simulated divider and ADC are perfect; real board 14/12: 12.10 V read for 12.04 V.
- The other setups (gimbal, hub, stepper, hybrid, F103, G431): answers unchanged.
- Size on this board (build 52952368667): plain library 76632 bytes of flash, 4068 of RAM; FocSystem 79360 / 4128; FocSystem + Esc1Board 81464 / 4140: +4.8 kB (+6.3 %), +72 bytes of RAM in all. A program without a board object also grows: F103 73024
  bytes (build 52951540052) for 72432 before.

## 2026-12-31: what is left of the current ripple near zero current (simulation only, seen by Candas in the video, no issue)
Follows "loss of a leg with one shape per current sign". `circuit=1`, 4 boards, 2 rad/s, all runs completed. Error of the phase currents A and B against the ideal sine, averaged over the turns, rms within 0.15 A of zero / between 0.25 and 0.35 A, medians [mA]:

| | near zero | far |
|---|---|---|
| all fixes up to 29/12 | 24.6 | 12.5 |
| + one shape per sign + `SV2` | 14.0 | 7.7 |
| exact loss curve + `SV2` | 10.0 | 6.7 |
| one shape per sign + `SV2`, 62.5 us loop | 14.7 | 7.4 |
| exact curve + `SV2`, 62.5 us loop | 7.6 | 5.8 |
| no loss in the legs, `SV2` | 7.7 | 6.7 |

- The loss turns over by ~0.4 V in ~0.2 A: the shape there sets what is left; the faster loop helps only once the shape is right. The board measures the curve with 24-26 mV of error below 0.2 A (3-13 above).
- To do on the next F103 board (motor, go needed): loss curve with more points below 0.2 A. Scripts: project folder ondulation-historique/reste (left4.py).

## 2026-12-31: #139 the motor measurement on stepper motors, NEMA17 17HS4401 (simulation only, asked by Candas)
MotorCharacteriser takes a `StepperMotor` (two H-bridges) or a `HybridStepperMotor` (three phase driver). Drivers 61962ba, simulator PR 96 (dead time of the stepper model), library 27268f7. Data sheet: 1.7 A, 1.5 ohm, 2.8 mH, 54 g.cm2, 50 pole pairs; friction estimated.

- NEMA17, 24 V, sense 0.5 V/A, 125 us, encoder / SPI / I2C / no sensor, both wirings: about 5 s, R 0.1 %, Ld 1, Lq 3, KV 0.5, J 3, friction 7 %. 12 V on a three phase driver: KV +2 % (detent torque at low speed). ESC1 sense (0.027 V/A), bare: friction up to 37 % wrong; with a load fine. 250 us: bare refused, loaded fine. Limit of 1 A: 1 start of 3 refused for some sensors.
- 49 random steppers never used before (`own_motors.py --random 100,149`), encoder / none: 47 / 47 measured on H-bridges, 48 / 47 on a three phase driver. 9 of 10 within R 0.1, Ld 0.5, Lq 2.5, KV 0.5, J 1.9 %, friction 22 % (H-bridges) and 5 %. Large friction errors: motors with almost none. Refused: three very light rotors.
- Faults (`one_object_faults.py --stepper`, answers in check_faults_stepper.txt): dead or inverted sensor, open coil, stopped rotor, frozen angle sensor refused. Moment of the dead sensor moved from 3.9 to 4.6 s: 7.5 A at worst for a limit of 1.7 A (over 2.2 A for 20 ms), 67 ms at 3.8 A. Not seen: 20 % on a current sensor, supply voltage, extra load, pole pairs without sensor, +0.3 ohm on a coil (KV and R given: doubt on supply or gain, as before); supply that falls while turning, without sensor.
- The tool now says when a fault came too late or when the "rotor already turning" did not turn: both would have passed as a good answer.
- Three phase motors: `check.py motors, six, faults, random` as before, digit for digit on the motors compared with the old version.
- Library: `initFOC()` refuses 100 pole pairs (it wants 1/101 of a turn, the motor makes 1/100 less what friction holds back); `motor.sensor_direction` given skips it.
- Not modelled: energy sent back to the supply by a stepper, Ld different from Lq, ripple of the coil currents (averaged in the dead time only).
- Size (build 52954233558): added by the measurement on the F103 19.2 kB of flash, 2.1 kB of RAM (68844 against 49644 bytes); 17.8 kB before the stepper motors (67472, build 52936077099): +1.4 kB, also for a three phase motor. The goal was +0.3 kB: missed, left so (program removed once the values are copied). G431: 17.9 kB, 17.9 with a StepperMotor.

## 2026-12-31: the 4 values of the leg loss calculated by the board itself (simulation only, no issue)
`src/motorid/leg_loss.c`: board code (C, called in the PWM interrupt, then one calculation). Wheel aligned at 3 A in 12 directions (two legs with the third open, or one leg against the two others), 7 currents each: 2.12 1.06 0.53 0.27 0.19 0.13 0.09 A;
then least squares on one loss shape per current sign, a height and a shift per leg: the 11 numbers of `DG`. 16.3 s of test, peak true current 3.3-4.0 A (12 boards, both stages, no failure). Uses the current gains and the resistances of leg_id.
Bench: selfcal `loss=1`, compensate_all.py case `all_board`. Wheel with the correction, everything measured by the board + `SV2`, true current ripple (harmonics 1-8), median (worst) [mA]:

| | boards | before (one loss per leg) | formula fitted by the PC | formula from the board code |
|---|---|---|---|---|
| `circuit=1`, 2 rad/s | 8 | 19.2 (28.1) | 12.9 (14.9) | 13.4 (15.8) |
| same, boards not used to choose the currents | 4 | 19.4 (23.3) | 13.3 (14.6) | 13.1 (16.2) |
| ngspice legs, 2 rad/s | 6 | 21.5 (25.7) | 10.3 (11.5) | 9.3 (10.8) |
| `circuit=1`, 5 rad/s | 4 | 23.8 (31.3) | 20.1 (20.8) | 24.8 (25.8): **no gain** |

- The result depends a lot on the measurements below 0.1 A. Taking two legs side by side as sharing the current in equal halves, with currents down to 0.06 A: 16 mA. Leaving out every measurement with a leg under 0.08 A: 20-23 mA, worse than nothing.
  Kept: real current of each leg, 2.12 A added, 0.09 A only through two legs (0.045 A in a leg does not follow the formula). To be checked again on a real board before trusting it.
- The voltage error at 0.38 A does not predict the ripple (56 mV in the bad variant, but 35 mV for the good PC fit and 24 mV for a mediocre one): judge on the wheel.
- F103 (env `motorid_cost_loss_f103`, compiled only): 2.1 KB of flash (without the math functions shared with motor_id) and 0.9 KB of RAM during the test. Calculation time not measured: needs a board, USB only (`loss_cost` in cost_main.cpp).

## 2026-12-31 - Motor measurement made simpler: shared calculations, stepper code only for steppers (Candas1/simplefoc-work#139)

Simulation only, no board. Drivers 2688122 (was 61962ba). Calculations written several times now exist once: ramp (`moveTo`),
smoothing (`smooth`), sum of the parts of a test with or without one of them (`addParts`), one row of a least squares (`addRow`),
standard error from the parts (`spread`), current seen in a turned frame (`seenFrom`), relative gap (`difference`). What depends
on the type of motor is in one table per type (`Wiring`), named by its constructor only, so the linker drops the other two.

Added by the measurement to a program, build 52966764615 (before: 52954233558) [bytes]:

| | flash before | flash now | RAM now |
|---|---|---|---|
| F103, BLDC | 19200 | **17572** | 2140 |
| G431, BLDC | - | 16924 | 2140 |
| G431, stepper | - | 16836 | 2140 |
| F103, BLDC, without debug texts | - | 16308 | 2140 |

Same calculations, but not the same roundings: with the rotor held the results are the same to the digit shown; turning, they move
by a few tenths of a percent (friction: a few percent), as they do with the old code when one rounding is changed.

- 100 random motors, encoder: 99 measured before, 96 now, same errors (KV 90 % 1.23 -> 1.13, J 2.58 -> 2.70). The three
  motors lost are at the limit: each replayed 12 times with a tiny change of the back-EMF sum (2e-7 to 24e-7), they are refused
  17 times of 36 with the old code, 11 of 36 with the new one.
- check.py random now plays 100 motors instead of 24 (92 needed, was 22): 24 were too few, 3 unlucky motors made it fail.
- Answers to the faults: 3 of 169 changed (J or friction just over the threshold), 5 of 176 for the stepper (still refused, with
  another reason, or another list of wrong values). The old code with the same tiny change gives 7 to 11 changes. Accepted.
- Nema 17, healthy, three phase driver: outside the goal in 1 of 4 replays with the old code, 2 of 4 with the new one.
  Too few to tell a difference; the check itself passes.

## 2026-12-31 - Motor measurement: names as in SimpleFOC (Candas1/simplefoc-work#139)

Drivers 1b1b5cd. Names only, taken from the library: a quantity that exists in `FOCMotor` has the same name (`phase_resistance`,
`axis_inductance.d`), functions are verbs in camelCase, variables snake_case, `_prev` for the value before, `_s` for the structs.
Own struct `Direction` renamed: the library has an enum of that name. Simulation, 11 measurements (wheel, 5065, YT2804 with Halls,
encoder, no sensor; Nema 17 with encoder, no sensor): output identical to the character before and after.

Texts of `print()` and `reason()`: about 0.8 kB of characters, plus the code. GNU ld (checked on PC) stores once a text that is the same as another or
its end, not a word repeated in the middle. Cut into shared pieces [bytes, clang for Cortex-M3, whole class 21000]: prefix `CHAR: ` in one place
-45 (done); the causes in a table of pointers -29 more; packed in a single string -91 more (order of the enum must be kept, not done);
causes said in two or three words -236 more (less clear, not done).

The bench session firmware (`esc1_motorsession`) now uses this version too; replayed in full on the simulator.

Repetitions in the compiled code (clang, Cortex-M3, -Os): longest repeated sequence = the speed of a block, inlined twice in `addWindow`;
now one function, and one product less in `findPeriods`: 20955 -> 20815 bytes, output still identical on the 11 measurements. The automatic
outliner of LLVM, which moves every repeated sequence into a function, would only take 1.3 % more. The bulk is not repetition: about 780 calls
for the floating point operations (no FPU on the F103).
Real builds, F103: 67224 -> 67204 (prefix of the texts) -> 67168 bytes (speed of a block).

Double arithmetic (Candas' idea). `build.yml` now lists which functions of the firmware use `double`, `logf` or `malloc` (calls found in the
disassembled program). Neither the measurement nor its test program uses `double`; the only user is `Sensor::getPreciseAngle()` of the library, which
nobody calls, in the library or in the drivers, but which is virtual, so always linked. Without the word `virtual` (trial, Arduino-FOC branch
claude/project-thread-05r2np), the same F103 program goes from 67784 to 65776 bytes: **2008 bytes less**, for every SimpleFOC program on a chip that
has no hardware for doubles. A sensor class of a user that overrides it would no longer be called through `Sensor*`. Build 52972352971, compiled only.

## 2026-12-31 - What a SimpleFOC program contains without using it (Candas1/simplefoc-work#139, #42)

Compiled only, nothing run. Program `motorchar_off_f103` (three phase motor, 3PWM, low-side sense, Halls, no measurement), SimpleFOC dev ae7b3ad.
All symbols and calls read in the disassembled program (temporary step of build.yml), then each part removed in a trial build. Trial
envs `strip_*`, commits on branch claude/project-thread-05r2np, builds 52985435388, 52985744219, 52986068666.

| Flash [bytes] | core 2.12 | core main d6e6a0a (after 3.1.0, has PR 3117) |
|---|---|---|
| whole program | 49644 | 50064 |
| without `MagneticSensorI2C.cpp` (Wire + the I2C of the HAL) | 44704 (-4940) | |
| without `MagneticSensorSPI.cpp` too | 44376 (-5268) | **41220 (-8844)** |
| current sense alignment of the steppers and hybrids removed, alone | 47704 (-1940) | |
| I2C, SPI, alignments, and `getPreciseAngle()` not virtual | 40428 (-9216) | |
| the same with `SIMPLEFOC_DISABLE_DEBUG` | 35264 (-14380) | |

G431: 51952, without I2C 47296 (-4656), without all four 42908 (-9044).

- Cause of the I2C: SimpleFOC has `"libArchive": false`, so each of its files is linked; the I2C sensor refers to `Wire`, a global object, whose
  constructor and interrupts are then kept.
- The next core alone brings nothing to a SimpleFOC program for that reason (50064). Its lazy linking works only once nobody refers to `Wire`: then
  41220 against 44376 with 2.12. Core just before PR 3117 (77b4c91): 51600; 3117 itself: 49976 (52044 with `-Wl,-u,_write`, not needed here).
- `lib_archive = yes`: 38220 bytes but **wrong program**: `_configure3PWM`, `_writeDutyCycle3PWM`, `_configureADCLowSide` and `_driverSyncLowSide` are
  the generic ones, not the STM32 ones, without any error message. Do not use.
- `characteriseMotor()` + `logf` are really used here (`tuneCurrentController()` calls them).
- Leaving out the two sensor files needs no change of the library: `env.AddBuildMiddleware(lambda node: None, "*MagneticSensorI2C.cpp")` in a
  script, as scripts/skip_hwencoder.py does.

## 2026-12-31 - I2C and SPI sensors with inline functions: Wire and SPI only linked when used (Candas1/simplefoc-work#139)

Trial, nothing proposed to SimpleFOC. Arduino-FOC branch claude/project-thread-05r2np, ec0aee7 against c9ffdbc: the functions of `MagneticSensorI2C` and
`MagneticSensorSPI` move unchanged from the .cpp to the .h, with `inline`; only the chip configurations stay in the .cpp. No option, nothing to
change in a sketch. Same program as above (`getPreciseAngle()` already not virtual), foc-testbench trial envs `inl_*`, compiled only, flash [bytes]:

| Program | before | after |
|---|---|---|
| F103, Halls | 48252 | **42984** (-5268, RAM -352) |
| F103, AS5600 on I2C | 51152 | 50788 (-364) |
| F103, AS5048 on SPI | 49888 | 44856 (-5032) |
| F103, Halls, core main d6e6a0a | 50616 | **41768** (-8848) |
| G431, Halls | 50328 | 45348 (-4980) |

Simulator (dev 3df6a6f): 70 targeted cases (I2C and SPI readings, sensor mounted either way, AS5047 / MA730 / AS5600 on the six simulated STM32):
every printed number identical before and after.
Compile workflows of the library: STM32 (8 boards), AVR, RP2040, SAMD, MBED, Silabs, Zephyr pass. ESP32 (2 of 4 boards) and Teensy fail exactly
as before the change. Not run on a board.

## 2026-12-31 - Current sense alignment: only the one of the motor in the program (Candas1/simplefoc-work#139)

Trial, nothing proposed to SimpleFOC. Arduino-FOC branch claude/project-thread-05r2np, 3a04e62 against ec0aee7. `CurrentSense::linkDriver()` has one
version for a `BLDCDriver` and one for a `StepperDriver`; each keeps its alignment function (`align_function`), which `driverAlign()` calls instead of
choosing with the driver type at run time. `HybridStepperMotor::linkCurrentSense()` puts its own. The alignment calculations do not change.
`linkDriver(FOCDriver*)` stays for a driver whose type is only known at run time. A program that writes `driver_type` by hand and expects another
alignment must now also set `align_function`. Compiled only, flash [bytes], F103, trial envs `al_*`:

| Motor | before | after |
|---|---|---|
| three phase, 3PWM, low-side sense | 42984 | **41076** (-1908) |
| stepper, 4PWM, in-line sense | 39692 | **37116** (-2576) |
| stepper on a three phase driver | 43404 | 43020 (-384: it also links the three phase version, through `linkDriver()`) |

RAM +8 bytes. With the I2C / SPI and the `getPreciseAngle()` trials, the first program goes from 50260 to 41076 bytes (-9184).

Simulator (dev 3df6a6f), before and after identical on every printed number: 424 targeted cases (three motor types, two or three sensors, phases
exchanged, gains inverted, noise, 6PWM, trapezoid), 89 cases on the simulated STM32, 6 end-to-end runs (hub, Nema 17 on two bridges and on a
three phase driver). Compile workflows of the library: same result as before the change on every board (ESP32: 2 of 4 fail, Teensy fails, as before).
Not run on a board.

## 2026-12-31 - Bench session of the Phoque2 and the 5065 prepared (Candas1/simplefoc-work#139)

Simulated and compiled only, nothing flashed. docs/motor-session.md: the motor measured without sensor then with the SC60228, limit 10 A. The steps of the ESC1 session
(`src/motorsession/session.h`) now serve both boards; pins and limits are in one file per board. Env `phoque2_motorsession` (build 53025274649, 96.8 KB of flash, 9.2 KB of RAM),
Arduino-FOC 2d71039 (27268f7 + the sampling time of 479ff25), drivers 1b1b5cd; `esc1_motorsession` 80.9 KB.

- Phoque2: 31 cases, 14 to the end within 2 % (friction 13 %), 17 faults stopped with the motor off. The bell reaches 175 rad/s.
- `motor.voltage_limit` of 1, 1.5 or 2 V to turn slower: refused; 3 V: measured at the second try, 76 rad/s, but 8.0 A and 15.7 V on the bus. Left at 12 V.
- Found on the way: a speed cut computed from the first encoder angle after a pause stopped good sessions (the angle was old). Fixed, replayed.
- ESC1: the 24 cases give the same lines as before the change (calculation times and the added decimals of the inertia left out).

## 2026-12-31 - virtual bench: angle tracking filter behind the observer and on the halls, no board

Filter of Jarzebowicz, Cisek, Opalinski (doi 10.5755/j01.eie.22.5.16341): a second order loop that follows an angle and gives a smooth
angle and a velocity, without lag at constant speed (`lib/testbench/src/tracking_filter.h`, simulator builds only: SV7-9 + `SQ`, `DO3` + `DQ`).
Model of the F103 6427 board, Arduino-FOC 5cfdabf, drivers 1f67e02, tool `test_native/benchfw/tracking_filter.py`. No issue. Model only.

**Velocity from the halls** (input: the 60 deg steps; damping 1). sd of the true speed [rad/s], mean of 2 directions x 2 seeds; in
brackets the share of the time stopped:

| target, PI | SmoothingSensor Tf 10 ms | SV2 | SV5 | filter 30 rad/s | filter 50 rad/s |
|---|---|---|---|---|---|
| 0.5 rad/s, 0.2/0.3 | 0.270 (11 %) | 0.220 (7 %) | 0.332 (39 %) | 0.161 (0) | 0.179 (2 %) |
| 0.5 rad/s, 0.4/1 | 0.423 (29 %) | 0.518 (52 %) | 0.352 (58 %) | 0.129 (0) | 0.213 (0) |
| 1 rad/s, 0.2/0.3 | 0.191 | 0.165 | 0.106 | 0.103 | 0.081 |
| 1 rad/s, 0.4/1 | 0.662 (16 %) | 0.454 (2 %) | 0.423 (20 %) | 0.090 (0) | 0.111 (0) |
| 1 rad/s, 0.6/3 | 0.716 (18 %) | 0.849 (34 %) | 0.655 (47 %) | 0.151 (0) | 0.173 (0) |
| 2 rad/s, 0.4/1 | 0.122 | 0.112 | 0.069 | 0.063 | 0.067 |
| 2 rad/s, 0.6/3 | 1.402 (18 %) | 0.343 | 0.081 | 0.149 | 0.095 |
| 5 rad/s, 0.4/1 (1 seed) | 0.041 | 0.038 | 0.052 | 0.041 | 0.037 |

- Gain at 0.5-1 rad/s, none from 5 rad/s. Same at 1 and 2 rad/s, 0.4/1, with exact halls and with `circuit=1`.
- Price: more current ripple than the soft filters when the bandwidth goes up (2 rad/s 0.4/1: iq sd 0.080 A at 50 rad/s, 0.055
  SmoothingSensor, 0.038 at 30 rad/s). 30 rad/s is unstable with PI 0.6/3 from 5 rad/s (sd 1.1 at 5, 5.2 at 15). The wheel still
  stops at the 0.3 Nm load step at 0.5-1 rad/s, whatever the estimate.
- The damping of the paper (two equal gains = 0.5) is worse than 1, and fed with the angle prolonged between the edges the filter
  is worse than on the raw steps.
- At 15 rad/s, 0.4/1 and 0.6/3, SmoothingSensor / SV2 were cut by the overcurrent protection at the start in one direction or both
  (step of the target); SV5 and the filter not.

**Behind the MXLEMMING observer** (it drives the motor): angle ripple [deg el. sd], PI 0.6/3, observer Tf 20 ms / filter 50 rad/s damping 1:
8.0 / 9.1 at 5 rad/s, 4.6 / 0.7 at 10, 2.1 / 0.5 at 20; true speed sd 0.35 / 0.37, 0.12 / 0.04, 0.05 / 0.05; drop at the load step (0.5 Nm)
1.7 / 2.8, 2.0 / 3.1, 2.1 / 3.2 rad/s. With PI 0.6/3 at 5 and 20 rad/s some runs, with and without the filter, end with a protection cut. It does not remove the constant angle error (dead time, R). On fast motors (Arduino-FOC-sim, `drivers_top_speed`, wheel,
outrunner, drone, both ways, also with noise and 5 % gain error) the observer alone is already at 0.1-1.7 deg sd: nothing to gain, and a
bandwidth of 0.1-0.2 x the electrical speed loses the rotor of the drone motor while it speeds up.

**Halls that fail while turning** (Python model of the end-to-end tests, 3 A, speed held by the load), torque kept with 1 / 2 halls cut:
interpolated halls 48 / -8 % at 10 rad/s, -10 / -90 % at 30; filter 50 rad/s on the steps 94 / 91 % and 99 / 98 %; hand-written estimator and
observer alone 100 %. At 2 rad/s the filter does not help (50 / -19 %; hand-written estimator 95 / 81 %).

## 2027-01-01 - Do these programs compile? GD32 Arduino core and STM32F303 (Candas1/simplefoc-work#150)

Builds only, nothing ran on a board.

| env | library | result |
|---|---|---|
| `gd32core_pwmsensor` | dev-gd32 26ac645e, `MagneticSensorPWM` | does not link: `undefined reference to pulseIn` (declared and defined differently by the core) |
| `f303build_v240` | 2.4.0 | does not compile: `LL_ADC_INJ_IsTriggerSourceSWStart` not declared (`stm32_adc_utils.cpp`) |
| `f303build_dev` | dev ae7b3ad | the same |
| `f303build_include` | dev ae7b3ad, `-include stm32yyxx_ll_adc.h` | compiles: only the header of ST is missing |

Runs: 53120876295 (GD32), 53127497261 (F303).

## 2027-01-01: the fixes of January 2027 on both boards, USB only, and the time of each one (simplefoc-work#151)

ESC1 (STM32G431, 170 MHz, bus 3.9 V) and GD32F103 3946 (64 MHz, bus 1.9 V): supply off, no motor, no motor command. Library dev ae7b3ad against all the fixes
(candas-agent/Arduino-FOC e8f5f66, drivers 1ddafe3, branches test/all-fixes-2027-01). Builds 53155009544 (027c080), 53158769027 (ad0d8b9) and 53164297678 (9a64197) for the low side
part of the 3946. `fixcheck_*_all27`, `fixcheck2_*_all27`: the programs of 2026-12-26 and 2026-12-29 (dev not run again, same commit). `fixcheck3_*` (src/fixcheck3): the
fixes they do not cover, and the time of each function. Times of one fix: `_v1` to `_v11` = dev + a few fixes that touch different functions
(candas-agent/Arduino-FOC claude/project-thread-l4kv70, list in platformio.ini). Tool: tools/fixcheck_batch.py.

**New defects seen on a board** (fixcheck3), dev -> all the fixes:

| Fix | Check | dev | with the fixes |
|---|---|---|---|
| fix/stm32-inline-resolution | in-line sensor after `analogReadResolution(12)`: current read / real | 4.00 on both boards | 1.00 |
| fix/stm32-regular-read-after-analogread | `_readRegularADCVoltage()` after an `analogRead()` | -1 V (failed) on both | right |
| fix/commander-run-stall | questions without a pause for 1.5 s: longest `run()` | 1529 ms on both | 29 ms |
| fix/stm32-lost-adc-start | low side sensing, timer without repetition counter, duty cycles written at any instant: readings of the wrong side, of 20000 | ESC1 9917 | 0 |
| PR 594 (fix/f1-adc-interrupt) | same timers on the F103: ADC interrupts per second | 0, the current never changes | 99600 |
| fix/stm32-prefer-timer-with-repetition | 3946, timer chosen for PC6 to PC8 | TIM3 | TIM8 |
| low side sensing with the motor on TIM8 | 3946: `init()` | fails | works, one conversion per period, ADC2 |
| PA0 as an ADC pin | 3946: channel asked | the program stops | channel 0 |
| STM32HWEncoder, 80000 counts per turn on a 16-bit timer | 3946 | accepted, wraps at 14464 | refused |
| example, I2C clock | clock set before / after `init()` (example of dev / corrected) | 100 kHz | 400 kHz |

- ESC1, no duty cycle written: the side read is fixed at start-up by chance: right in dev and 9 variants, wrong 20000 times of 20000 in `_v4` and `_v10`, which
  do not touch this code. All right with the fix (`_v5`, all).
- With `SIMPLEFOC_STM32_ADC_INTERRUPT` (`_irq`): dev is wrong one reading in two (ESC1), all the fixes 0.
- **3946, not judged: does the reading stay on the right side of the period?** Three series, no valid fake sensor. Changing the channel of the injected group at each slope
  (pin at 0 V / internal reference) gives 20000 wrong of 20000 in every version, all the fixes included, but started by software the result follows neither
  the channel just written (116 of 200) nor the one before (114 of 199): the check proves nothing. Driving PA4 by its own output: the ADC reads 0 V (build 53158769027,
  ad0d8b9). So fix/stm32-lost-adc-start is shown on the ESC1 only; on an F103 it needs a real signal on a sense pin (docs/bench-todo.md). The firmwares of that
  build and of the two others print these two lines as BAD, the code now as info.

**Earlier programs with all the fixes**: fixcheck ESC1 34 of 34, 3946 33 of 34 (the PWM sensor check that comes from the test, see 2026-12-26). fixcheck2: 42 ok, 6 BAD
on both. Of the lines "not fixed" on 2026-12-29, now right: torque at rest after `MFR`, `MFR` that fails, open loop then position, reading that fails at power-up, 21st
command, observer (KV given after the constructor, 90 degrees between two calls, drift 5.7 deg -> 0), halls after a real wait of 36 min; `MST` without a sensor answers 0
without using the address 0 (its BAD line is printed in all cases). The 6 left:
- `dc_current`, q from 0.02 to -0.02 A: jump 2.0 A. The fix is an alternative that is not in the branch (fork jp8llr, `_v11` for its time).
- PID and filter after one NaN (2 lines): no change decided. Offsets: 0.05 ADC step, no fix.
- steps, interrupt at both edges: the check uses the library as the old example did; only the example is corrected.
- PWM sensor by interrupt at rest: 0.05 rad/s (ESC1), 0.87 (3946), 1.87 and 10.8 in dev.

**Time of each fix**, cycles added to dev in the functions it touches (mean of 256 calls). Noise (functions not touched): 3946 about 10 cycles; ESC1 up to about 75, and
`move()` in open loop takes two values 300 apart with the place of the code. "~0": below the noise.

| Fix | Function (dev: 3946 / ESC1) | 3946 | ESC1 |
|---|---|---|---|
| sensor-failed-first-read | `Sensor::update()` (316 / 134) | +131 | +10 |
| phases-on-after-trapezoid | `loopFOC()` voltage, 3PWM with 3 enable pins (2834 / 2190) | +445 | +433 |
| same, driver without enable pins | `setPhaseVoltage()` SVPWM (1658 / 292) | +21 | +30 |
| PR 580 | trapezoid 120, not centred (840 / 258) | +231 | +34 |
| PR 580 | trapezoid 120, centred (931 / 258) | +10 | +8 |
| sqrt-accuracy | `_sqrt()` (59 / 18) | +211 | +11 |
| same | `loopFOC()` dc_current (7048 / 4126) | +159 | ~0 |
| measured phases (fork hri29i) | `getABCurrents()`, 3 sensors (571 / 82) | -179 | +3 |
| same, 2 sensors | (284 / 56) | -50 | +17 |
| PR 472, steppers only | `LowsideCurrentSense::getPhaseCurrents()` (867 / 442) | +333 | not a stepper: ~0 |
| PR 594 | ADC interrupt, both sides of the period (3946) | 0 -> 135 each | |
| stm32-lost-adc-start | ADC interrupt (135 / 515) | +2 | -55 |
| hall-missed-interrupt | interrupt of an edge (232 / 612) | +76 | +83 |
| hall-invalid-state | same | +4 | +14 |
| hall-velocity-decay, PR 469 | `HallSensor::getVelocity()` (693 / 162) | +6, -2 | +6, +1 |
| stm32-inline-resolution | in-line sensor, 2 readings (9590 / 54379) | -72 | -235 |
| stm32-regular-read-after-analogread | `_readRegularADCVoltage()` (4026 / 1678) | +10 | ~0 |
| monitor-filters | `monitor()`, one current (5794 / 3419) | -1424 | -554 |
| PR 608 | `LowPassFilter` (730 / 164) | +6 | +5 |
| PR 524 / PR 583 | `_sin()` (157 / 44) / `_atan2()` (907 / 64) | +2 / -36 | 0 / +1 |
| commander-run-stall | `run()`, nothing received (185 / 183) | +5 | +2 |
| PR 591 | I2C sensor, without the transfer (550 / 338) | +5 | +5 |
| trapezoid sector (ib9yex), PR 609 | trapezoid (931 / 258) | +5, -3 | ~0 |
| sw6pwm-lowside-off | software 6PWM `setPwm()` (3248, 3946) | 0 | not measured |
| dc-current-angle-zero, feed forward (hve3oc), open loop back-emf (9km4oo), torque mode that cannot run (tw03o4), PR 578, 579, 581 | | ~0 | ~0 |
| alternative: dc_current on iq (jp8llr) | `loopFOC()` dc_current (7048 / 4126) | -165 | -62 |
| drivers: mxlemming-large-steps, mxlemming-drift, PR 109 | observer `update()` (3973 / 1398) | 0, 0, +66 | ~0, ~0, ~0 |
| drivers: smoothing-sensor-float | `update()` (1200 / 346) | +39 | -17 |

**All the fixes together**:

| | 3946 dev | all | ESC1 dev | all |
|---|---|---|---|---|
| `loopFOC()` + `move()`, foc_current, velocity | 11768 (184 us) | +0 | 5993 (35.3 us) | +135 (+2.3 %, 0.8 us) |
| `loopFOC()` voltage | 2903 | +160 (+5.5 %, 2.5 us) | 2208 | +95 (+4.3 %) |
| `loopFOC()` dc_current | 7048 | +152 (+2.2 %) | 4126 | +166 (+4.0 %) |
| `loopFOC()` foc_current | 8819 | -8 | 4384 | +109 (+2.5 %) |
| `loopFOC()` estimated_current | 4414 | +154 (+3.5 %) | 2942 | +106 (+3.6 %) |
| `loopFOC()` voltage, 3 enable pins | 2834 | +585 (+21 %, 9.1 us) | 2190 | +456 (+21 %, 2.7 us) |

- The only large cost: phases-on-after-trapezoid writes the three enable pins at each loop, on 3PWM drivers that have them. A cheaper form was written the same day: next entry.
- The Commander, PWM sensor, calibration and limit fixes act in a command, a reading of the sensor or the calibration: not timed one by one; their sum is in "all".
- Not judged here. At the bench with a motor: docs/bench-todo.md "Known library bugs, with a real motor". No such chip here: STM32 L4, F7, H7, AVR, ESP32;
  fix/stm32-no-trigger-timer has no visible effect on F1 and G4.
- Left on the boards: 3946 `fixcheck3_f103_all`, ESC1 `fixcheck2_esc1_all27` (no motor console: flash before any session).

## 2027-01-01: #139 SINDy on the equation of the sensorless observer: which terms are missing (simulation only, asked by Candas)
F103 6427 model (foc-testbench 2019452), both power stages (default / `circuit=1`), Arduino-FOC 195329a, drivers 1f67e02 + scratch patch of the MXLEMMING observer. No compensation in the motor voltage unless written. Loop 500 us.
Method: each observer update logged while the halls drive (24 s per direction, 0.8 to 5 rad/s, loads 0 / 0.3 / 0.6 Nm); sparse regression of the change of the rotor flux over 24 loops on 26 candidate terms.
- **Found**: voltage, resistance, inductance, and the loss of each leg `U i / (|i| + a)`: the loss alone divides the unexplained flux by 4.6 / 2.0. Then, much smaller, a constant voltage per axis (sensor zeros, unequal edges) and on `circuit=1` a term in |i| per phase. Ld - Lq and the back-EMF harmonics bring nothing.
- **Learned from the hall edges only** (1 deg jitter, placement errors up to 1.5 deg added, time stamp of the edge known, KV not given): KV 17.07 / 17.19 (true 17.17), R 0.194 / 0.191, U 0.372 / 0.394 V, a 0.06 A, constants -3 to -11 mV.

Observer driving the motor (taken over from the halls at 3 rad/s, slowed down in 2 s, then 8 s): error p95 [deg el.], runs held / runs, default / `circuit=1`, forward, 2 seeds:

| rad/s | 2 | 1 | 0.5 | 0.3 |
|---|---|---|---|---|
| library observer, true R and KV | 44 / 45, held | 171, 0/2 both | 0/2 both | 0/2 both |
| known formula in the motor voltage | - | 12 / 6, held | 0/2, 12 held | 0/2, 1/2 |
| known loss formula in the observer only | - | 13 / 7, held | 0/2, 18 held | 0/2 both |
| learned from the halls, without the constants | - | 12 / 14, held | 21 held, 1/2 | 35 held, 0/2 |
| **learned from the halls, all terms** | 3 / 5, held | 5 / 7, held | 10 / 13, held | 13 held, 1/2 |
| learned from the true position (bound) | - | 4 / 7, held | 7 / 10, held | 8 / 15, held |

- Library observer: 1.5 rad/s already lost (0/4 both). 5 rad/s: 17 / 19 -> 3 / 3 deg; 10 rad/s: 6 / 7 -> 5 / 5.
- All terms, another seed, both directions: 0.5 held 4/4; 0.4: 3/4; 0.3: 3/4.
- Values kept, conditions changed (1 and 0.5 rad/s, both directions): load 0.3 Nm with a 2 A limit held (3 to 17 deg); R +15 % held (6 to 15); sensor zeros moved by 20 mA each: 1 rad/s held (13 / 17), 0.5: 3/4; bus 22 V instead of 26 without telling: held but 15 to 43 deg, and 5 to 13 when voltage and loss follow the measured bus. With the 1.1 A limit the 0.3 Nm load loses 2 of 8 runs (`circuit=1`; the limit is about the current needed).
- Other correction of the flux length (circle, pull towards the circle with 3 gains): no consistent gain over the library's clamp.
- Start from standstill at 3 rad/s, 4 rotor angles: starts with and without the terms (8/8 each). **Corrected the same evening: forward only. Backward, the observer with the terms can stall at standstill, see the next entry.**
- Limits: the model's own loss is close to the formula; short runs, 1 to 2 seeds per cell; "known formula" on the default stage uses D 0.367 / 0.1 (characterisation values), not a fit for this shape; no calculation time; no board. Scripts: project files `arbres-sindy/observateur/`.

## 2027-01-01 (evening): #139 the terms of the observer learned without any position sensor (simulation only, asked by Candas)
Same model, two power stages (default / `circuit=1`) and scratch observer as the entry above. No hall used, in learning or running.
- **Learned at standstill**: voltage vectors on 12 directions, 6 voltages each (0.07 to 3.1 A), 44 s; fit of `u = R i + U i/(|i|+a) + constants` on the mean of each plateau. R 0.173 / 0.153, U 0.435 / 0.496 V, a 0.13 / 0.18 A, constants -7 to -9 mV. R, U and a trade with each other; the sum is right in the range measured. L and the flux come from elsewhere (the library values here).
- **Starting**: with the terms, the observer started from standstill with an unknown flux stalls in 3 of 8 starts (the error that made the library observer drift until it moved is gone); with the values learned from the halls, 2 of 4 stalled for more than 1 s, one of them then stopped by a protection. Cure tried: hold a vector 1 s, set the flux on its direction, then close the loop. All runs below start that way.
- **Our own measurement** (MotorCharacteriser without sensor, 5.2 s, same two stages): R 0.198 / 0.180, KV 17.14 / 17.09, U 0.364 / 0.411 V, a 0.009 / 0.093 A.

Start, 3 rad/s, slowed down in 2 s, 8 s at the speed; error p95 [deg el.], runs held / runs, both directions, 1 seed (2 for the measurement):

| rad/s | 5 | 1 | 0.5 | 0.4 | 0.3 |
|---|---|---|---|---|---|
| library observer, default | 18, 2/2 | 0/2 | - | - | - |
| library observer, `circuit=1` | 19, 2/2 | 0/2 | - | - | - |
| learned at standstill, default | 2, 2/2 | 6, 2/2 | 14, 2/2 | 18, 2/2 | 0/2 |
| learned at standstill, `circuit=1` | 2, 2/2 | 7, 2/2 | 15, 2/2 | 19, 2/2 | 1/2 |
| same without the constants, default / `circuit=1` | - | - | 16 / 16, 2/2 each | 21 / 22, 2/2 each | 0/2 each |
| our measurement, default | 6, 2/2 | 21, 4/4 | 1/4 | 0/4 | - |
| our measurement, `circuit=1` | 3, 2/2 | 10, 4/4 | 16, 4/4 | 18, 4/4 | - |
| our measurement + constants, default | - | 13, 4/4 | 3/4 | 0/4 | - |

- **Wrong, corrected in the last entry of the day (low-current levels): the default-stage values were measured on a stage with a perfect step dead time (`coss` 0) and used on one with a rounded loss (`coss` 3 nF).** On the default stage our measurement misses the loss at low current (0.4 A while turning) by about 10 %: threshold 0.009 A too sharp; 0.1 A forced with the same U is as far on the other side and no better (0.5 rad/s: 1/4). Low current plateaus are what is missing in it.
- Learned at standstill, conditions changed (1 and 0.5 rad/s): KV given 5 % wrong either way, held (6 to 15 deg); sensor zeros moved by 20 mA, held (9 to 21). Load of 0.3 Nm from the start: 2 runs of 4, not studied (the loaded rotor does not align well on the vector).
- Limits: 1 to 2 seeds, one motor, a wheel; no board; the rotor moves during the learning (it snaps to each direction). Scripts: project files `arbres-sindy/observateur/`.

## 2027-01-01 (night): #139 #7 dead-time loss corrected in the PWM or in the observer: same result (simulation only, asked by Candas)
Same model, start and values (learned at standstill, no constants) as the evening entry. Library 195329a: formula `U i/(|i|+a)` in `setPhaseVoltage`, on the current setpoints; observer unchanged, except R (the fitted one). Error p95 [deg el.], both directions, both stages:

| | 1 rad/s | 0.5 | 0.4 |
|---|---|---|---|
| in the observer | 8 | 15-16 | 20-23 |
| in the PWM | 8-9 | 16-18 | 19-21 |
| in both (counted twice) | 125, lost | 125, lost | 125, lost |

Held 2/2 at 0.5 and 0.4 on both stages (seed 1). So with a compensated PWM the observer needs no change: its `Ualpha` / `Ubeta` are what the motor gets. The values still have to be right, above all at low current. Script: project files `arbres-sindy/observateur/c9.py`.

## 2027-01-01 (late night): #139 low-current levels in MotorCharacteriser: tried, not kept (simulation only, asked by Candas)
- **Correction of the evening entry**: "our measurement misses the loss by 10 % at low current, default stage" came from the test. The values were measured on the model with `coss` 0 (perfect step) and used on the bench firmware's model with `coss` 3 nF. Measured on the same stage, the present class gives U 0.363 V, a 0.046 A (`circuit=1`: 0.411 / 0.093), and that is enough.
- Trial: 4 lower voltages (down to 30 % of the lowest level), down and up, after the present 24 levels; R kept from those, U and a fitted by least squares on all of them. About 0.5 s longer. Gives 0.381 / 0.098 (default), 0.397 / 0.081 (`circuit=1`).

No sensor, formula in the PWM with these values, aligned start, seeds 1 and 2, both directions; error p95 of the two directions [deg el.], directions held:

| stage, measurement | 1 rad/s | 0.5 | 0.4 |
|---|---|---|---|
| default, present class | 15 / 16, 2/2 | 29 / 28, 2/2 | 30 / 30, 2/2 |
| default, low levels | 8 / 9, 2/2 | 18 / 17, 2/2 | 22 / 22, 2/2 |
| `circuit=1`, present class | 13 / 13, 2/2 | 27 / 26, 2/2 | 1/2 |
| `circuit=1`, low levels | 13 / 13, 2/2 | 26 / 25, 2/2 | 1/2 |

- Same lowest speed with and without; the error drops on one stage only.
- Other motors: the six motors pass (`check.py motors`). 100 random motors with `coss` 3 nF, no sensor, before -> after: dry friction median error 3.2 -> 2.8 %, inside its stated margin 90 of 98 -> 85 of 97; friction at 20 % speed median 0.8 -> 1.2 %; R, L, KV, J about the same. With `coss` 0 no clear change either.
- Worse: NEMA17 hybrid at 12 V goes past the KV goal (+2.1 %, angle sensor). `check.py faults` and `stepper` differ from the expected list (the turning part starts about 0.5 s later, so the timed faults fall elsewhere; with the time moved, 9 differences are left, mostly another error name), not sorted out since the change is dropped.
- **Decision**: not worth 0.5 s, more flash and new fault references. The present class is unchanged. Patch: project files `arbres-sindy/observateur/low_current_levels_not_kept.patch`. Left: the formula in the PWM with the measured values on the real board (#7).
- Limits: two simulated stages, one wheel for the speed test; no board; flash size not measured.

## 2027-01-01, evening: the final common branch of the fixes, timed again (simplefoc-work#151)

Same boards and rules as above (USB only, no motor). Library 4f470fa (test/all-fixes-2027-01, drivers 1ddafe3) in place of e8f5f66: phases-on-after-trapezoid writes the enable
pins only after a trapezoidal modulation, stm32h7-end-of-sequence also covers G4 and L4, avr-powtwo, commander-reinit-jolt and PR 472 changed. `_v12` = dev + the new
phases-on-after-trapezoid. foc-testbench ddba1e3, build 53212806512; dev is the reading of the afternoon (same commit of the library).

| Cycles added to dev | 3946 dev | first form | now | ESC1 dev | first form | now |
|---|---|---|---|---|---|---|
| phases-on-after-trapezoid: `loopFOC()` voltage, 3 enable pins | 2834 | +445 | **+7** | 2190 | +433 | **+52** (noise: +52 without the pins too) |
| same fix: `setPhaseVoltage()` SVPWM | 1658 | +21 | +7 | 292 | +30 | +16 |
| all the fixes: `loopFOC()` voltage, 3 enable pins | 2834 | +585 | +147 (+5.2 %) | 2190 | +456 | +70 (+3.2 %) |
| all: `loopFOC()` voltage | 2903 | +160 | +146 (+5.0 %) | 2208 | +95 | +63 (+2.9 %) |
| all: `loopFOC()` dc_current | 7048 | +152 | +131 (+1.9 %) | 4126 | +166 | +115 (+2.8 %) |
| all: `loopFOC()` foc_current | 8819 | -8 | -26 | 4384 | +109 | +48 (+1.1 %) |
| all: `loopFOC()` + `move()`, foc_current, velocity | 11768 | +0 | -14 (-0.1 %) | 5993 | +135 | +73 (+1.2 %, 0.4 us) |
| all: ADC interrupt of the low side sensing | no interrupt | 137 | 8.1 / 0.026 | 515 | -133 | -4 |
| all: SPI sensor, without the transfer | 866 | +120 | +132 | 746 | +1 | +56 |

- Checks, all the fixes: fixcheck3 ESC1 12 of 12, 3946 14 of 14 (the side of the period still not judged there, see above), fixcheck 34 and 33 of 34, fixcheck2 42 ok and the
  same 6 BAD on both (up to TOTAL, without the 36 min wait). Nothing lost by the changes.
- hall-velocity-decay is not in the branch (owner's choice pending); it changed after its time was measured (`_v6`).
- Left on the boards: `fixcheck2_f103_all27`, `fixcheck2_esc1_all27` (no motor console: flash before any session).

## 2027-01-02: our corrected GD32 Arduino core (Candas1/simplefoc-work#150)

Simulation and builds only, nothing flashed. Fork candas-agent/ArduinoCore-GD32, from the main of CommunityGD32Cores (c6c5e463): `core-fixes` (7d27bf3) =
`i2c-fixes` (30/11, four I2C corrections) + `fix-pulsein-declaration` (c261cba) + `fix-micros-backwards` (0d5163d, the calculation of lib/testbench/src/gd32_micros.c).

- Builds with it: `gd32corefix_pwmsensor` (F130), `gd32corefix_pwmsensor_f103`, `gd32corefix_f130` (bench firmware, `micros()` of the core). All link.
- Simulator, library dev-gd32 26ac645e, 19 `gd32_*` cases: 10 pass with the official core, 11 with the pulseIn() correction alone (the readings at 0 stay: `micros()`),
  13 with `core-fixes`: PWM sensor and AS5600 read right. The other 6 are in the library: zero of the currents one ADC step off (4), in-line sense, 3PWM.
- 41 scenarios with a motor, `core-fixes`: the same two out of limits as on 01/01 (encoder 2048 ppr at high speed, hall wire cut). One more known `getDCCurrent()` case, gimbal
  with smoothed halls in `dc_current`, mean speed 0.21 off for 0.15: chance, with five small changes of start or inertia it fails 3 times out of 5 with each core.
- `gd32f130` did not build any more on main: `src/coggingsize` was in the default sources. Taken out.

## 2027-01-02: predictive (deadbeat) current control against the PI (simulation only, asked by Candas)

`test_native/predictive`, library dev ae7b3add, model of Arduino-FOC-sim. Current step 0 -> 3 A (wheel 6427) or 0 -> 10 A (5065), mean of 6 starts, at standstill / close to
the top speed (30 and 250 rad/s, driven). Each control at its best setting: shortest time to stay within 10 %, overshoot at most 10 %. Times in us.

| Time to stay within 10 % | PI 100 / 300 Hz | PI | PI + feed forward | same + angle, no filter | predictive |
|---|---|---|---|---|---|
| 5065, loop 80 us, dead time compensated | 859 / 1039 | 259 / 279 | 259 / 239 | 159 / 159 | **79 / 79** |
| 5065, 80 us, not compensated (dev) | 1466 / 1532 | 199 / 199 | 199 / 186 | 159 / 159 | 219 / 139 |
| 5065, loop 40 us, compensated | 919 / 1079 | 199 / 199 | 199 / 179 | 119 / 119 | **39 / 79** |
| wheel F103, loop 500 us, compensated | 2343 / 10239 | overshoot 19-24 % | 1853 / 1635 | 1207 / 1197 | **822 / 635** |
| wheel F103, 500 us, not compensated (dev) | 5385 / 6041 | 3457 / 1312 | 3228 / 1249 | 3124 / 2041 | 2447 / 2332 |
| wheel, loop 62.5 us, compensated | 770 / 1239 | 312 / 312 | 437 / 374 | 187 / 249 | 124 / 249 |

- Without the estimator, 10 to 20 % of the current is missing when the dead time is not compensated.
- d current disturbed by the step, 5065 at 250 rad/s: PI 4.4 A, feed forward 2.0, angle too 2.5, predictive 1.0.
- Noise of the real current: 1.2 to 3.5 x that of the PI (wheel 62.5 us: 17 -> 48 mA; 5065 80 us: 10 -> 16 mA).
- L believed 20 % too high: overshoot 18-22 % at standstill (PI + feed forward 7-13 %); 30 %: 27-32 % (9-15 %); 50 %: 46-52 % (12-22 %), and the wheel no longer settles; 120 %:
  the two fast loops oscillate for good. L too low: only slower. R within 50 %: up to 15 % overshoot, or slow. Flux +-10 %: nothing, the estimator takes it.
- Loop NOT locked to the PWM (the usual loop()), almost as fast as it: 71 us for 62.5, 47 us for 40: the predictive control OSCILLATES (wheel 0.7 A rms, 5065 10 A rms), the PI
  does not. Fixed by removing only 60 % of the error at each period; it is then no faster than the PI at its best (5065 217 us).
- Speed, load step at 10 rad/s (wheel, halls) and 100 rad/s (5065, encoder 4096), same velocity PI: dip 2.06-2.34 rad/s and 7.9-8.2 rad/s, the predictive control in the
  middle. Velocity PI chosen for each: wheel 1.70 (PI 100 Hz: 1.71), 5065 2.86 (PI 300 Hz: 2.59). No gain: the velocity loop is far slower than any of them.
- Cost: counted by hand, not measured: about 130 additions and multiplications, 8 divisions and 3 sine/cosine against 50, 4 and 1; roughly +100 us on the F103 (no FPU), 1 to 2 us on the G431.
- **Reading**: the gain is real but small against a well set PI, and most of it comes from simpler things: a higher bandwidth, feed forward, the angle of the voltage.
- Not done: magnetic saturation (L falls with the current, same effect as L believed too high), real boards.

## 2027-01-02: angle and velocity between the hall edges (simulation only, Candas1/simplefoc-work#153)

`lib/testbench/src/hall_angle.h` (simulator builds only: SV10 to SV12, parameters `SM<index>,<value>`), tool `test_native/benchfw/hall_angle.py`. Model of the F103 6427 board,
Arduino-FOC 5cfdabf, drivers 1f67e02, dead-time compensation on (D0.367 DT0.277), velocity loop on foc_current, ideal hall grid in the firmware. Each value: 2 directions x 2 seeds not used
for the tuning. The velocity filter of the 31/12 test (30 rad/s) is the best of what exists. "true velocity" = the exact velocity of the model with the normal hall angle: the best one can hope for.

**What limits is the velocity, not the angle.** sd of the true speed [rad/s], PI 0.4/1 (in brackets: share of the time stopped):

| target | exact angle, velocity of the halls | exact velocity, angle of the halls | both exact |
|---|---|---|---|
| 0.5 rad/s | 0.431 (38 %) | 0.036 | 0.036 |
| 1 rad/s | 0.513 (2 %) | 0.034 | 0.034 |
| 2 rad/s | 0.123 | 0.028 | 0.028 |

**Comparison**, sd of the true speed, PI 0.4/1. Mechanical: J, friction and torque constant exact, Kalman correction at the edges. Flux: integral of u - R i - L di/dt, angle corrected and
voltage error learned at each edge, angle held in the sector of the halls; torque: the iq torque and J also go to the velocity filter:

| target | SmoothingSensor | filter 30 | mechanical | flux + torque | true velocity |
|---|---|---|---|---|---|
| 0.3 rad/s | 0.282 (36 %) | 0.212 (15 %) | 0.304 (23 %) | 0.184, worst 0.307 (4 %) | 0.029 |
| 0.5 rad/s | 0.429 (31 %) | 0.128 | 0.186 (1 %) | 0.046 | 0.029 |
| 1 rad/s | 0.619 (12 %) | 0.076 | 0.080 | 0.029 | 0.027 |
| 2 rad/s | 0.087 | 0.053 | 0.055 | 0.030 | 0.024 |
| 5 rad/s (1 seed; flux 2) | 0.042 | 0.048 | 0.039 | 0.036 | 0.023 |
| 10 rad/s (1 seed; flux 2) | 0.036 | 0.042 | 0.033 | 0.038 | 0.021 |

Angle error rms at 0.5 / 1 / 2 rad/s [deg el.]: filter 30 16.9 / 6.3 / 2.4, mechanical 10.9 / 3.4 / 2.4, flux + torque 2.8 / 1.6 / 1.5.

- **Stiff PI 1/10** (1 seed): filter 30 unstable (sd 0.61 at 0.5, 0.98 at 1, protection cut at 2 and 5 rad/s); mechanical 0.242 / 0.081 / 0.066 / 0.048 at 0.5 / 1 / 2 / 5; flux + torque
  0.091 / 0.040 / 0.037 / 0.044. Without the torque term the flux version is as good with the soft PI (0.052 / 0.026 / 0.029 at 0.5 / 1 / 2) but unstable with the stiff one (0.53 at 1 rad/s).
- **Load step 0.3 Nm**: the wheel still stops for a moment at 0.5 and 1 rad/s with PI 0.4/1, also with the exact velocity (34 % and 12 % of the 1.5 s; flux + torque 50 % and 23 %). PI 1/10:
  8 % and 3 %. It is a matter of gain, not of the estimate.
- **Start** at 1 rad/s, 12 runs: peak 1.11 x the target (filter 30: 1.26, mechanical 2.47). **Reversal** 3 to -3: 1.03 (filter 1.45); 1 to -1: 2.26, worse than the filter (1.32).
- **Wrong values**, flux + torque at 1 rad/s, 0.031 as reference: J x4 0.014, J /2 0.050, R +20 % 0.032, KV -7 % 0.033, friction x2 0.036, zero of the currents moved 30 / -40 mA 0.037,
  halls placed 5 / -4 deg off 0.036, bus 23 V instead of 26 8.1 / 0.026 0.031, second power stage (`circuit=1`) 0.042, loop 700 us 0.033, no dead-time compensation 0.074 (filter 30: 0.098) with
  the mean speed 12 % low. At 0.5 rad/s all hold, except friction x2 (one direction 0.31). Eddy currents + back-EMF harmonics: no change. Cogging 0.06 Nm at 27 per turn: 0.37 (filter 30: 0.48).
- **Defect found and fixed on the way**: wheel at rest, a voltage error turned the flux against the limit of the sector and gave a false velocity equal to the target: the wheel stayed stopped
  (no dead-time compensation, or current zero moved). Held at the limit, the flux now counts as not moving and the voltage error is learned (SM21). Price: 0.3 rad/s is less steady than
  without it (0.07 -> 0.18).
- **Mechanical observer: no better than the filter.** At 0.5 rad/s the halls give one edge every 140 ms, the friction stops the wheel in about 16 ms: the model alone cannot see it.
- Not done: real board, calculation time on the F103 (one atan2 and one sine / cosine pair more per loop, as the MXLEMMING observer), a hall wire cut, a hall edge lost.

## 2027-01-02: hall + flux fusion as a sensor of the drivers library (simulation only, Candas1/simplefoc-work#153)

`HallFusionSensor` (candas-agent/Arduino-FOC-drivers, branch claude/project-thread-v0i15w), same model and conditions as the entry above (`hall_angle.py` case "class"). Three versions, sd of the true speed [rad/s], PI 0.4/1:

| version | 0.3 rad/s | 0.5 | 1 | 2 | lines of code |
|---|---|---|---|---|---|
| bench firmware, flux + torque (above) | 0.184 | 0.046 | 0.029 | 0.030 | |
| A: own flux integral, corrected at each hall edge (2f37b96) | 0.127 | 0.053 | 0.030 | 0.028 | 147 |
| B: same method on top of the existing HallSensor and MXLEMMINGObserverSensor | 0.133 | 0.059 | 0.032 | 0.024 | 89 |
| **C: the two existing sensors, flux pulled to the hall sector at each loop (49b4535, kept)** | **0.040** | **0.028** | **0.020** | **0.019** | 70 |
| exact velocity (above) | 0.029 | 0.029 | 0.027 | 0.024 | |

Where C comes from: the MESC firmware (b28d974, `MESCfoc.c`, `use_hall_start`) mixes the flux of its observer with a flux learned for each hall state, at each PWM period, while the back-EMF is
under a threshold; above it runs sensorless. The pull alone, tried here with the velocity taken from the pulled angle: 0.10 to 0.35 at 0.5 and 1 rad/s in most settings (at best 0.07 at 1 rad/s). Velocity without the pull, 20 ms:
0.028 / 0.019 / 0.027 at 0.5 / 1 / 2, but the mean speed 27 / 9 / 1 % high. C adds the learning of the voltage error from the pull (mean speed right) and the limit to the hall sector (without it the lock is lost
at 10 rad/s in one direction); it keeps the halls at all speeds. Not MESC itself: its idea on our model, loop 505 us.

C, default settings (pull 20 ms, learning 0.5 s, bandwidth 200 rad/s):

- 5 and 10 rad/s: 0.021 / 0.021. Stiff PI 1/10: 0.133 / 0.037 / 0.029 at 0.5 / 1 / 2, without giving the inertia. No inertia, no dead-time value to give.
- **No dead-time compensation in the PWM**: 0.039 / 0.027 / 0.025 at 0.5 / 1 / 2, mean speed within 1 %.
- Start at 1 rad/s (12 runs): peak 1.07. Reversal 1 to -1: 1.06, 3 to -3: 1.02. Automatic alignment: 0.020 at 1 rad/s. No cut.
- Wrong values (J, R, KV, friction, current zero, `circuit=1`, halls, bus, loop 700 us): 0.018 to 0.038 at 0.5 rad/s, 0.010 to 0.029 at 1 rad/s.
- Plain Arduino-FOC dev (ae7b3ad): 0.113 / 0.102 / 0.078 at 0.5 / 1 / 2, SmoothingSensor 0.400 / 0.681 / 0.507. Voltage torque mode: 1 rad/s 0.039, SmoothingSensor 0.068; 5 rad/s with PI 0.4/1 both cut
  (overcurrent of the start), with 0.2/1 0.031 and 0.035.
- Drone, 10 / 50 / 150 rad/s: 0.24 / 0.23 / 0.24, SmoothingSensor 0.36 / 0.29 / 0.28. Gimbal: the default bandwidth is too slow for this light motor (5.1 at 5 rad/s, 5.2 at 50; SmoothingSensor 17 and 2.35);
  with 1000 rad/s 3.1 and 2.7.
- Limits: the angle itself is less fine than with A at very low speed (11.6 deg el. rms at 0.5 rad/s, 7.4 at 1), it goes back to the middle of the sector. The 0.3 Nm load step still stops the wheel for a moment
  at 0.5 rad/s with the soft PI.
- Compiles for the F103 and the G431 (envs hallfusion_*, build only), with the observer: +2236 B of flash and +164 B of RAM against `HallSensor` alone on the F103, +2160 B and +164 B on the G431.
- Not done: real board, calculation time, a hall wire cut.

### The simplest version that works (same day, 500bce1, kept)

Each part of version C removed in turn, 2 directions, 1 seed, 0.5 / 1 / 2 rad/s, PI 0.4/1:

| removed | sd of the true speed | consequence |
|---|---|---|
| nothing | 0.030 / 0.022 / 0.020 | |
| own velocity filter (the one of the motor is used, default 5 ms) | 0.029 / 0.021 / 0.018 | none: removed |
| learning of the drift | 0.030 / 0.026 / 0.023 | mean speed 33 / 16 / 8 % high |
| limit to the hall sector | 0.028 / 0.022 / 0.020 | 1 run of 2 cut by the protection at 10 rad/s |
| all three and velocity from the pulled angle (the pull alone, as MESC), motor filter 30 ms | 0.229 / 0.096 / 0.045 | 1 run of 2 cut at 10 rad/s |

Kept: pull, learning, limit. Also removed: limit of the learned value, checks of the motor values, and the learned voltage error became a drift in rad/s (same thing, one sine / cosine less). 51 lines of code
instead of 70, settings: pull time and learning time only. Full checks redone, 2 seeds:

- 0.3 / 0.5 / 1 / 2 / 5 / 10 rad/s: 0.039 / 0.028 / 0.019 / 0.017 / 0.019 / 0.018. No dead-time compensation: 0.039 / 0.026 / 0.024 at 0.5 / 1 / 2. Plain dev: 0.113 / 0.099 / 0.072.
- Stiff PI 1/10: 0.143 / 0.053 / 0.042, a little worse than C (0.133 / 0.037 / 0.029).
- Start (12 runs each at 1 and 10 rad/s): peak 1.05 and 1.03; reversal 1 and 3 rad/s: 1.05 and 1.02; no cut. Automatic alignment 0.019. Wrong values: 0.017 to 0.037 at 0.5 rad/s, 0.010 to 0.028 at 1.
- Gimbal 5 / 50 rad/s: 3.3 / 2.9 with the default filter, 2.4 / 2.0 with 1 ms. Drone 10 / 50 / 150: 0.21 / 0.20 / 0.27. Voltage torque mode, PI 0.2/1, 1 / 5 rad/s: 0.031 / 0.032.
- Size with the observer, against `HallSensor` alone: +1848 B of flash and +148 B of RAM on the F103, +1784 B and +148 B on the G431.

### Correction at the hall edges, and the pull time (same day, df6e67e, kept: pull time 50 ms)

Candas' question: the rotor position is known exactly at a hall edge, correct there too? Tried on top of the version above ("edge": 4 lines more, the angle is set to the limit of the sector at each edge).
2 directions, 1 seed, PI 0.4/1; angle error rms [deg el.] / sd of the true speed [rad/s]:

| pull time | 0.5 rad/s, no edge | 0.5, edge | 1 rad/s, no edge | 1, edge | 10 rad/s, no edge | 10, edge |
|---|---|---|---|---|---|---|
| 20 ms | 11.6 / 0.029 | 12.3 / 0.030 | 7.4 / 0.020 | 8.7 / 0.020 | 4.7 / 0.018 | 5.9 / 0.018 |
| **50 ms** | 6.6 / 0.025 | 7.8 / 0.021 | 3.7 / 0.020 | 4.8 / 0.020 | 4.8 / 0.018 | 6.6 / 0.020 |
| 100 ms | 4.0 / 0.033 | 5.2 / 0.032 | 2.5 / 0.023 | 3.0 / 0.023 | 4.6 / 0.019 | 6.9 / 0.020 |
| 200 ms | 3.2 / 0.038 | 3.3 / 0.037 | 2.1 / 0.024 | 2.2 / 0.023 | 4.5 / 0.018 | 7.0 / 0.019 |

- **The edge correction makes the angle no better, a little worse**, and with halls placed 5 / -4 deg off clearly worse (pull 50 ms, 10 rad/s: 7.3 against 4.6 deg): it copies the placement error of each edge,
  the pull averages it. The angle error at very low speed came from the pull itself, too strong between two edges.
- Edge correction alone, without the pull: 2.4 / 1.8 deg at 0.5 / 1 rad/s, but the wheel stops at times at 0.3 rad/s (sd 0.14, worst 0.24).
- 200 ms: wheel stops at times at 0.5 rad/s without dead-time compensation (worst 0.17). 50 ms is the compromise.

Full checks with 50 ms, 2 seeds: sd 0.028 / 0.024 / 0.020 / 0.018 / 0.019 / 0.018 at 0.3 / 0.5 / 1 / 2 / 5 / 10 rad/s; no dead-time compensation 0.038 / 0.026 / 0.024 at 0.5 / 1 / 2; stiff PI 1/10 0.091 / 0.071 / 0.060
(20 ms: 0.143 / 0.053 / 0.042); starts, reversals, alignment, wrong values, plain dev, gimbal: as with 20 ms, no cut. Worse: drone at 150 rad/s, 0.49 (20 ms: 0.27).

### Calibrated hall positions (same day, trial on top of df6e67e, not kept)

Candas' question: and with a calibration of the halls? Table of the 6 electrical edges: the pull goes to the real middle of the sector ("table"), plus the angle set to the real edge at each edge ("table + edge"), or
a table learned by the sensor while turning (at each edge, share of the gap between the observer and the table, mean kept at 0). Halls A / B / C moved in the model by 15 / -12 / -3 or 5 / -4 / -1 deg el., table = these values.
2 directions, 1 seed, PI 0.4/1, pull 50 ms; angle error rms [deg el.] / sd of the true speed [rad/s]:

| halls | target | no table | table | table + edge | learned (4 s at 5 rad/s before) |
|---|---|---|---|---|---|
| 15 / -12 / -3 | 0.5 rad/s | 12.6 / 0.035 | 10.0 / 0.045 | 9.7 / 0.044 | 10.6 / 0.040 |
| | 1 | 9.2 / 0.027 | 6.1 / 0.028 | 6.0 / 0.027 | 6.3 / 0.028 |
| | 2 | 6.3 / 0.022 | 3.6 / 0.022 | 3.3 / 0.021 | 3.6 / 0.021 |
| | 10 | 3.8 / 0.023 | 4.6 / 0.019 | 6.4 / 0.020 | 4.5 / 0.020 |
| 5 / -4 / -1 | 0.5 | 7.3 / 0.027 | 7.0 / 0.028 | 8.1 / 0.026 | 7.1 / 0.028 |
| | 1 | 4.3 / 0.022 | 3.9 / 0.022 | 4.8 / 0.021 | 3.9 / 0.023 |
| | 2 | 2.5 / 0.020 | 2.4 / 0.020 | 2.6 / 0.019 | 2.5 / 0.020 |
| as on the 6427 model | 1 | 3.6 / 0.020 | | 4.7 / 0.020 (edge alone) | 3.7 / 0.021 |

- **The table helps only with badly placed halls** (about 15 deg): a third to a half less angle error from 1 to 5 rad/s, the speed is no steadier. At 5 deg and below, nothing to gain. The 6427 wheel is within about
  3 deg (16/12 measurement, where the table made no difference on the board either).
- **Correction at the edge: still nothing**, even with the exact table; worse at 10 rad/s.
- **The sensor can learn the table while turning**: after a few seconds at 5 rad/s it does as well as the exact one. At 1 rad/s it is slow (7 to 8 deg instead of 6 after 2 s).
- About 4 lines for the table, about 10 more to learn it. Not kept in the class; patch in the project files (hall-fusion/table-hall-essai.patch).
- Not done: table learned in one direction and used in the other, learning at each start, real board.
