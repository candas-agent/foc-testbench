// Native firmware: the bench firmware (src/main.cpp + lib/testbench) and SimpleFOC compiled for the PC, the
// hardware replaced at the lowest SimpleFOC level (hardware_api: 6PWM, low side ADC) and the Arduino pins by the
// model of the power stage + motor (plant.cpp of the Arduino-FOC-sim submodule, ext/arduino-foc-sim/sim/model). The board (include/board_*.h, chosen at build time as
// on the MCU) sets the firmware side; the board profile below sets the model side. Commands come from a script or
// the keyboard. See README.md.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <map>
#include <string>
#include <random>
#include <iostream>
#include <chrono>
#include <thread>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include "plant.h"
#include "vscope.h"
#include "bench.h"
#include "drivers/hardware_api.h"

#ifndef BENCH_FAST_MATH
// #124 (23/12): the library _sin/_cos convert the scaled angle with (unsigned int)(float). On the Cortex-M boards that
// conversion saturates (negative -> 0, VCVT.U32), on x86 it wraps: a negative open-loop angle (sensor direction CCW,
// Phoque2 hold) gave sin = cos = 0 on the board, equal phase voltages and no current, while the PC model passed.
// Same code as foc_utils.cpp, with the board's conversion. BENCH_FAST_MATH builds use fastmath.cpp (wraps through int32).
#include "common/foc_utils.h"
static inline unsigned int arm_f2u(float x) { return x <= 0.0f ? 0u : x >= 4294967295.0f ? 4294967295u : (unsigned int)x; }
float _sin(float a) {
  static const uint16_t sine_array[65] = {0,804,1608,2411,3212,4011,4808,5602,6393,7180,7962,8740,9512,10279,11039,11793,12540,13279,14010,14733,15447,16151,16846,17531,18205,18868,19520,20160,20788,21403,22006,22595,23170,23732,24279,24812,25330,25833,26320,26791,27246,27684,28106,28511,28899,29269,29622,29957,30274,30572,30853,31114,31357,31581,31786,31972,32138,32286,32413,32522,32610,32679,32729,32758,32768};
  int32_t t1, t2;
  unsigned int i = arm_f2u(a * (64*4*256.0f/_2PI));
  int frac = i & 0xff;
  i = (i >> 8) & 0xff;
  if (i < 64) { t1 = (int32_t)sine_array[i]; t2 = (int32_t)sine_array[i+1]; }
  else if (i < 128) { t1 = (int32_t)sine_array[128 - i]; t2 = (int32_t)sine_array[127 - i]; }
  else if (i < 192) { t1 = -(int32_t)sine_array[-128 + i]; t2 = -(int32_t)sine_array[-127 + i]; }
  else { t1 = -(int32_t)sine_array[256 - i]; t2 = -(int32_t)sine_array[255 - i]; }
  return (1.0f/32768.0f) * (t1 + (((t2 - t1) * frac) >> 8));
}
float _cos(float a) { float a_sin = a + _PI_2; a_sin = a_sin > _2PI ? a_sin - _2PI : a_sin; return _sin(a_sin); }
void _sincos(float a, float* s, float* c) { *s = _sin(a); *c = _cos(a); }
#endif
#include "current_sense/hardware_api.h"
void bench_sim_add_turns(long n);  // bench.cpp (BENCH_SIMULATOR, hall builds)
#include <deque>
#undef min
#undef max

void setup();
void loop();

// ---------------------------------------------------------------- configuration
// Board profile: what the firmware headers do not say (loop time, switching delays, sensing noise, real Vbus).
#if defined(BOARD_GD32F130_SPLIT) || defined(BOARD_SIM)
// GD32F130 split board (also the defaults of the simulated board, whose power stage values are parameters): loop measured 2026-11-18 (219 us observer off, 286 on); R_ds_on sensing on 2 phases,
// noisy (+-0.8 A), reads ~0.2 V high with the MOSFETs off; effective dead time 1.75 x the programmed one (tsw fitted)
#ifdef BOARD_SIM
#define SIM_BOARD "sim"
#else
#define SIM_BOARD "gd32f130"
#endif
#define SIM_LOOP_US 219
#define SIM_LOOP_OBS_US 286
#define SIM_TSW 0.75e-6
#define SIM_COSS 5e-9
#define SIM_VBUS 25.8
#define SIM_NOISE 0.20  // fitted: residual rms in open loop 1.8 V as on the bench (noise_check.py)
#define SIM_ADC_OFF_SHIFT 0.2
#define SIM_RDS_SENSE 1  // current sensed across the low side MOSFETs: R_ds_on = the sense resistance
#define SIM_RDS 0.008   // = CS_SHUNT of the board file
// bus capacitance: estimate (hoverboard boards: large electrolytics), not measured
#define SIM_CBUS 1000e-6
#elif defined(BOARD_STM32F103_SPLIT)
// Gen 1 hoverboard mainboard, STM32F103RC 64 MHz without FPU (envs *_f103): whole bench loop 505 us (max 608)
// measured while running at 2 rad/s on board 6427 on 2026-12-13 (dt_f103_6427, perf_run.py, compensation 0 after a
// reset: loopFOC 354 + move 85 + bench; the other board gave 431 us on perf_dev_f103 on 2026-11-20), +31 us in loopFOC
// with the dead-time compensation active (loop_comp_us); R_ds_on sensing on 2 phases (sample sd 0.085 A at 0 V),
// dead_zone 1 % = 0.625 us.
// Motor, power stage and wheel: board 6427 with the motor mounted in December, fitted on 2026-12-14 by running
// tools/charac_run.py (the version checked against this model's true values, #69) on the board with the calibrated
// env dt_f103_6427_cal (real amps) and on this model until their outputs agree (Candas1/simplefoc-work#68, #69):
//   board   R 0.180 (fit 0.191 - rds 0.0111), Ud 0.380 V, knee 0.130 A, KV 17.86, zero -1.1 deg el., tc 0.168 Nm,
//           B 0.00317, J 0.00525, breakaway 0.194 Nm
//   model   R 0.179, Ud 0.380, knee 0.130, KV 17.91, zero -1.1, tc 0.168, B 0.00312, J 0.00526, breakaway 0.180
//           (run with gaina=-0.029 gainb=-0.056: the calibrated env still reads 1.02 for 1.05 / 1.08 A on the meter)
// The model's rds stays 0.008 (CS_SHUNT of the uncalibrated env): R 0.169 + 0.008 = the board's 0.177 + 0.011 within 2 %.
// Earlier fits (2026-12-13) used the tool before its fixes and the uncalibrated currents: R 0.129 / 0.109, kv 17.19,
// J 0.0052 / 0.0072, tc 0.177 / 0.248.
//   trace_run.py + edge_spacing.py at +-2, +-5 rad/s: hall edge pattern (see SIM_HALL_ERR)
// The motor of 2026-11-20 (other board, other motor) used R 0.48, kv 17, tsw 0.5e-6, coss 5e-9, J 0.004, tc 0.12,
// B 0.003, offsets -0.03 (17 low speed rows) and hall errors -2, -1.1, -1.7, 2.3, 1.9, 6.5, -7.4.
#define SIM_BOARD "f103"
#define SIM_LOOP_US 505
#define SIM_LOOP_OBS_US 500  // observer not measured on this board (off by default)
// 2026-12-14 (#69): motor set to the reference measured without the F103 board: R, Ld, Lq with a DE-5000 LCR meter
// (DCR 0.31 Ohm line-line on the three pairs; Ls 715-860 uH line-line with the rotor position), KV and friction
// with the ESC1 (known shunts, charac_run.py openloop; tc and B scaled by its R reading, 5 % low); 2026-12-16: KV from
// the scope (#81). The F103 board's KV 17.6-17.9 was a PC clock fault of charac_run (15.6 ms steps on Windows, #92:
// 17.51 once fixed); its R (fit) 0.191-0.197 against 0.174 on this model is a board-side gap not modelled yet. The previous fit on the F103
// readings: R 0.169, KV 17.84, L 0.369 both axes, J 0.00551, tc 0.1764, B 0.00323.
// 2026-12-21 (Candas1/simplefoc-work#77): power stage refitted on three board data sets at once: the static vector
// sweeps of 16/12 (static_vector.py, phases A and B, 0.25-1.3 A: rms 25 mV, was 41), charac_run deadtime of 16/12
// (R 0.197, Ud 0.367, knee 0.126 A; model now 0.200 / 0.362 / 0.095, was 0.164 / 0.385 / 0.147) and the 6th harmonic
// of the current while turning (board id h6 0.044 A at +-2 rad/s with the compensation, model 0.023, was 0.005; true
// currents of the AMC1301 module at 5 rad/s without compensation 0.051 / 0.043 A across / along the current, model
// 0.039 / 0.029, was 0.019 / 0.017). A sharper knee (coss 1.5 nF) gives the board's h6 at id 0 but loses it at
// id +-0.5 A and the static knee: no single dead-time shape fits all (linear or voltage dependent coss, a switching
// delay growing with the current: tried, test-log). R: the motor 0.155 (DE-5000) + 0.035 board side (MOSFETs,
// traces, connector; the board needs ~0.3 V/A more than the motor alone in the static vectors).
// Before: R 0.155, tsw 0.25 us, coss 4.9 nF.
#define SIM_R 0.19
#define SIM_KV 17.17  // back-EMF on a calibrated scope, wheel coasting (#81, 2026-12-16; openloop F103 / ESC1: 16.87 / 16.91, #93)
#define SIM_LD 0.358e-3
#define SIM_LQ 0.430e-3
#define SIM_TSW 0.2e-6
#define SIM_COSS 3e-9
// circuit=1: second power stage for the same board, off by default (Candas1/simplefoc-work#138, 2026-12-28). Reduced form
// of the leg simulated in ngspice from the EFeru schematic 20150722 (gate drive, MOSFETs, bootstrap diode): dead time
// 0.66 us before the high side turns on and 1.27 us before the low side, charge of the bootstrap diode, sharper knee.
// Values fitted on the circuit, then on the board's static vectors and its +2 rad/s traces (id 0 and -0.5 A). Unequal dead
// times seen on the board's phase currents (#77, 2026-12-29: 0.42-0.55 / 1.25-1.35 us), not measured on the gates yet (scope
// test planned in #138). Values refitted on those currents: rejected, static vectors and R characterisation get worse.
// h5, h7: back-EMF shape of the 6427 motor (scope, wheel coasting, 2026-12-16); matters once the voltage limit is reached.
// Current sense, halls and mechanics are those of the reference board.
#define SIM_CIRCUIT {"R", 0.172}, {"tsw", 0.34e-6}, {"tasym", 0.305e-6}, {"coss", 2.8e-9}, {"qboot", 0.09e-6}, {"vf", 0.33}, \
                    {"h5", 0.0055}, {"h7", -0.0014}
#define SIM_VBUS 26.0
// run time Vbus read of board 6427 (multimeter on the bus, 5 points 18-36 V, 2026-12-13): V_true = 1.0706 V_read
// + 0.76 V with the firmware's BENCH_VBUS_RUNTIME_GAIN 29.3 (26 V reads 23.6 V; diode drop before the divider)
#define SIM_VBUS_READ 1.0706, 0.76
#define SIM_VBUS_DIV 29.3  // the divider of the uncalibrated firmware (the calibrated build has its own constants)
// hall edges against the ideal grid of the model (edges 30 + 60 k deg): common offset, rising / falling edge errors of
// A, B, C. From the board-time edges at a steady +-5 rad/s (tools/edge_spacing.py): the real edges are within ~1 deg
// of the grid. The larger pattern seen at 2 rad/s (up to 7 deg) and in hall_calib.py's table (up to 5 deg) is the
// wheel itself slowing down and speeding up once per electrical turn (torque ripple of the current sense offsets,
// falls as 1 / speed^2): this model reproduces it at 2 rad/s with these edges and the offsets below.
#define SIM_HALL_ERR -1.1, 0.5, -0.4, -0.4, 0.3, 0.25, 0.05  // common offset -1.1: the zero error charac_run reads on the board
// wheel: inertia, dry friction, viscous friction from charac_run all on the board (2026-12-16, real amps of the _cal env,
// fixed PC clock) with the reference Kt (KV 17.17): tc 0.177 Nm, B 0.00289, J 0.0057 (#68); the model then turns at
// 2 rad/s with iq 0.380 A, the board 0.378 (trace_run, PI 0.2/0.3). Before: 0.0058, 0.186, 0.00273 (ESC1, scaled).
#define SIM_MECH 0.0057, 0.177, 0.00289
// current sense offsets left after the start-up calibration: with the calibrateOffsets fix (#94, Arduino-FOC
// bench/deadtime-compensation-dev) the start-up error is +-4 mA and drifts ~-10 mA (real amps) in 15 min; -0.01 here
// (read amps of the uncalibrated sense) gives the board's once per electrical turn velocity ripple at +-2 rad/s
// (first harmonic 0.047-0.050 rad/s, board 0.033-0.045) and its hall edge pattern (edge 2 +1.8, edge 4 -1.3 deg;
// board +1.6 / -1.5). Before the fix: -0.05 (-0.03 / -0.04 after the calibration, -0.05 / -0.06 after ~5 min).
#define SIM_OFFS -0.01, -0.01
// once per wheel turn torque (cog with ncog 1, Nm): the board's speed per mechanical position at +-2 rad/s varies by
// 2.9 / 5.0 % pk-pk (edge_spacing.py, one bump per turn), the model 3.0-3.9 % with 0.004 (1.3 % without)
#define SIM_COG 0.004, 1
// hall edge jitter (sd, electrical deg): board edge times scatter by sd 1.5-2.1 deg around their mean at +-2 rad/s,
// the model 1.2-1.6 without jitter, 1.6-1.9 with 1.0; velocity sd 0.066 / 0.070 (board 0.063 / 0.072, model without
// jitter 0.054)
#define SIM_HJIT 1.0
// current sense gain errors (read / true - 1) of board 6427, multimeter in series on each phase wire with a static
// vector on that phase, 3 plateaus 0.4-1.2 A real (static_vector.py, 2026-12-13): true = 0.74 ia + 0.03 A,
// 0.70 ib + 0.06 A, i.e. equivalent sense resistance 0.0108 / 0.0114 Ohm against CS_SHUNT 0.008. The motor fit above
// includes them (#68). 2026-12-16 with the #94 fix, _cal env: true = 0.966 ia + 0.024, 0.992 ib + 0.034 (Velleman,
// +-2 %), i.e. 0.398 / 0.437 here: within the meter's accuracy of these values, kept
#define SIM_GAINS 0.351, 0.429
// current sense noise: measured 2026-12-13 on the 6427 board at 0 V under 26 V (adc_noise.py, real current 0):
// sd 77-96 mA, same protocol on this model 86-87 mA. White per sample (spectrum not measured). The 0.18 A used
// before (iq sd while turning) also held a running-only part this model lacks: low speed rows fitted with it
// (lowspeed_compare.py) match better with noise=0.18 (test-log 2026-12-13). Read amps of the uncalibrated sense: the
// _cal env reads 0.063 / 0.060 A real; board 2026-12-16 with the #94 fix (xa_learn.py --zero, _cal): 0.066 / 0.057,
// so the noise did not change with the fix (13/12: 0.091 / 0.076 read on the uncalibrated env)
#define SIM_NOISE 0.085
#define SIM_ADC_OFF_SHIFT 0.2
#define SIM_RDS_SENSE 1  // current sensed across the low side MOSFETs: R_ds_on = the sense resistance
#define SIM_RDS 0.008   // = CS_SHUNT of the board file
// sense resistance the ADC model uses (with gaina / gainb): the uncalibrated value, also in the calibrated build
// (BENCH_6427_CS_CAL: CS_SHUNT 0.0108 / 0.0114 cancels gaina / gainb)
#define SIM_CS_SHUNT_ADC 0.008
#define SIM_CBUS 1000e-6
#elif defined(BOARD_PHOQUE2)
// Phoque2 (STM32G431CB + DRV8323RS, 25 kHz, 3 mOhm shunts x 40, V and W measured) with the 5065 outrunner motor 2
// on the printed mount, motor wired straight on the board (Candas1/simplefoc-work#124, bench values of 21-23/12):
// R 0.031 Ohm per phase as the board sees it (slow ramp 23/12, LCR 0.030), L from the DE-5000 at 1 kHz (line-line
// 22.4-33 uH: Ld 11, Lq 16.5 uH), KV 294 (scope, drill), 7 pole pairs, J 8.3e-5 kg m2 and dry friction 0.0164 Nm
// (inertia runs to 25 rad/s), cogging 14 per turn ~0.49 A pk-pk (x Kt 0.0281), current noise 15-21 mA sd (2-3 ADC
// steps), bus capacitors 3 x 470 uF. Power stage (tsw, coss): fitted on the dead-time steps through the phase dividers
// of session4 (23/12 09:44, 12 V, line axis 0.20-0.37 V: 0.09 0.17 0.56 0.96 1.43 1.77 2.04 A; model 0.15 0.16 0.41
// 0.97 1.49 1.76 2.02, rms 0.07 A; before: tsw -0.07 us, coss 0: 0.01 A up to 0.25 V, rms 0.30 A).
// SC60228 encoder: from the model's angle (sim_sc60228_raw), mounted so that the stored zero 3.7368 CCW is right.
#define SIM_BOARD "phoque2"
#define SIM_LOOP_US 60
#define SIM_LOOP_OBS_US 80
#define SIM_TSW -0.03e-6
#define SIM_COSS 2e-9
#define SIM_VBUS 12.0
#define SIM_NOISE 0.018
#define SIM_ADC_OFF_SHIFT 0
#define SIM_RDS_SENSE 0
#ifdef PHOQUE_MOTOR_6427
// env phoque2_wheel: the 6427 wheel as in the F103 profile above (reference motor values, halls, friction, once per turn
// bump), without that board's extra 35 mOhm; MOSFET + shunt 5 mOhm (estimate). Never run on the board.
#define SIM_RDS 0.005
#define SIM_R 0.155
#define SIM_KV 17.17
#define SIM_LD 0.358e-3
#define SIM_LQ 0.430e-3
#define SIM_HALL_ERR -1.1, 0.5, -0.4, -0.4, 0.3, 0.25, 0.05
#define SIM_MECH 0.0057, 0.177, 0.00289
#define SIM_COG 0.004, 1
#define SIM_HJIT 1.0
#else
#define SIM_RDS 0.001
#define SIM_R 0.030
#define SIM_LD 11e-6
#define SIM_LQ 16.5e-6
#define SIM_KV 294
#define SIM_PP 7
#define SIM_MECH 8.3e-5, 0.0164, 0
// cogging: the board's iq profile at 1 rad/s (session4 23/12, 12 V, both ways; 08:46 run with the module gives the same
// within 3 %) has lines 14/turn 0.490 A, 28/turn 0.337 A, 12/turn 0.117 A (1.88 A pp); x Kt 0.0281 -> Nm, phases from
// the profile (encoder angle = - model angle; its origin is the start-up position, so only relative phases are known)
#define SIM_COG 0.01377, 14
#define SIM_COGPH -0.173
#define SIM_COG2 0.00947, 28, -0.280
#define SIM_COG3 0.00329, 12, 1.093
#endif
#define SIM_CBUS 1.41e-3
#else
// B-G431B-ESC1 (12 V lab supply, 25 kHz, dead_zone 2 % = 0.8 us): 3 shunts + op-amps, quiet, 0 A with the
// MOSFETs off, motor 6427 (reference values: DE-5000 R 0.155, Ld 0.358 / Lq 0.430 mH at 100 Hz, KV 17.17 coast).
// Power stage fitted 2026-12-21 (Candas1/simplefoc-work#110) on the board's static vector sweep 0.24-3 A on phase A
// (20/12 21:52, rms 2.5 mV = the 0.01 V command step) and its 3-point ramps to 4 A (XW, 20/12 23:44, rms 4.5 mV):
// effective dead time below the programmed one (fast MOSFETs, turn-off delay > turn-on delay: negative tsw), node
// capacitance coss sets the knee; rds = MOSFET + shunt + traces + motor leads (circuit 0.166 Ohm; the board's slope
// above the knee, 0.175, is that plus the dead-time loss still rising, ~+0.015 Ohm at 2 A); current sense gain errors
// from the AMC1301 module (20/12 21:12: board reads +1.6 % on A, +2.7 % on B, C exact).
// Before: tsw -0.43e-6, coss 2e-9, rds 0.005, no gain error (calibration 0.113 V, 2026-11-18, old motor).
// Eddy currents (inductance falling with frequency): DE-5000 on the motor alone, wheel locked, per phase at the
// d / q positions (#125, 2026-12-21 evening), 100 Hz / 1 kHz / 10 kHz: Ld 0.357 / 0.347 / 0.302 mH, Lq 0.513 / 0.423 /
// 0.353 mH. One branch per axis, exact on these 3 points: Ld 0.357 mH, ed 0.162, fe 2170 Hz; Lq 0.515 mH, eq 0.317,
// feq 880 Hz. (Afternoon, wheel free, extrema by hand: ed 0.165 / 2 kHz, eq 0.283 / 1 kHz, Lq 0.495.)
// The large ESR at 10 kHz (9.5 / 12.4 Ohm line to line) needs a second, faster part: eddy=2 below, off by default.
#define SIM_EDDY 0.162, 0.317, 2170, 880
// Loop time not measured on this board: estimate for a 170 MHz Cortex-M4F (FPU).
#define SIM_BOARD "esc1"
#define SIM_LOOP_US 60
#define SIM_LOOP_OBS_US 80
#define SIM_TSW -1.2e-7
#define SIM_COSS 1.5e-8
#define SIM_VBUS 12.0
#define SIM_NOISE 0.04
#define SIM_ADC_OFF_SHIFT 0
#define SIM_RDS_SENSE 0  // shunts: R_ds_on is its own value (rds)
#define SIM_RDS 0.011
#define SIM_GAINS 0.016, 0.027
#define SIM_R 0.155
#define SIM_LD 0.357e-3
#define SIM_LQ 0.515e-3
#define SIM_KV 17.17
// bus capacitance: estimate (small board, ceramics + a small electrolytic), not measured
#define SIM_CBUS 100e-6
#endif

// eddy=1, eddy=2 (off by default): eddy currents of the 6427 wheel, from the DE-5000 on the motor alone, wheel locked, at 0.1, 1
// and 10 kHz (docs/test-log.md 2026-12-21 and 2026-12-30). 1: one part per axis, the values of the ESC1 profile. 2: two parts,
// the fast one gives the peak of the phase current after each PWM edge seen on the board (rms within the PWM period at
// 5 rad/s: board 32.8 mA, model 20.4 without, 33.5 with). No effect on the speed ripple, the static vectors or R.
#if !defined(BOARD_SIM) && !defined(BOARD_GD32F130_SPLIT) && (!defined(BOARD_PHOQUE2) || defined(PHOQUE_MOTOR_6427))
#define SIM_EDDY1 {"Ld", 0.357e-3}, {"Lq", 0.515e-3}, {"ed", 0.162}, {"eq", 0.317}, {"fe", 2170}, {"feq", 880}
#define SIM_EDDY2 {"Ld", 0.357e-3}, {"Lq", 0.557e-3}, {"ed", 0.038}, {"eq", 0.234}, {"fe", 628}, {"feq", 101}, \
                  {"ed2", 0.468}, {"eq2", 0.354}, {"fe2", 17330}, {"feq2", 13935}
#endif

#ifndef SIM_R
#define SIM_R 0.48  // fitted on the GD32F130 bench (calibration ~0.50)
#endif
#ifndef SIM_KV
#define SIM_KV 17
#endif
#ifndef SIM_PP
#define SIM_PP 15
#endif
#ifndef SIM_LD
#define SIM_LD 0.36858e-3
#endif
#ifndef SIM_LQ
#define SIM_LQ 0.36858e-3
#endif
#ifndef SIM_HALL_ERR
#define SIM_HALL_ERR 0, 0, 0, 0, 0, 0, 0
#endif
static const double sim_hall_err[7] = {SIM_HALL_ERR};
#ifndef SIM_MECH
#define SIM_MECH 0.01, 0.05, 0.002  // estimates, not measured (GD32F130 board, ESC1)
#endif
#ifndef SIM_OFFS
#define SIM_OFFS 0, 0
#endif
#ifndef SIM_COG
#define SIM_COG 0, 270  // cogging amplitude [Nm] and periods per turn (27 slots / 30 poles), none by default
#endif
#ifndef SIM_COGPH
#define SIM_COGPH 0
#endif
#ifndef SIM_COG2
#define SIM_COG2 0, 0, 0  // second and third cogging lines: amplitude [Nm], periods per turn, phase
#endif
#ifndef SIM_COG3
#define SIM_COG3 0, 0, 0
#endif
#ifndef SIM_EDDY
#define SIM_EDDY 0, 0, 3000, 0  // eddy currents: ed, eq, fe, feq (none)
#endif
#ifndef SIM_HJIT
#define SIM_HJIT 0
#endif
#ifndef SIM_GAINS
#define SIM_GAINS 0, 0
#endif
#ifndef SIM_VBUS_READ
#define SIM_VBUS_READ 1, 0
#endif
#ifndef SIM_ADC_EMPTY
#ifdef BOARD_SIM
#define SIM_ADC_EMPTY 0  // simulated board: previous behaviour kept, as in Arduino-FOC-websim (#104)
#else
#define SIM_ADC_EMPTY 1
#endif
#endif
static const double sim_mech[3] = {SIM_MECH}, sim_offs[2] = {SIM_OFFS}, sim_cog[2] = {SIM_COG}, sim_cog2[3] = {SIM_COG2}, sim_cog3[3] = {SIM_COG3}, sim_gains[2] = {SIM_GAINS}, sim_vbus_read[2] = {SIM_VBUS_READ}, sim_eddy[4] = {SIM_EDDY};
#ifndef SIM_LOOP_COMP_US
#if defined(BOARD_STM32F103_SPLIT)
#define SIM_LOOP_COMP_US 31  // extra loop time while the dead-time compensation is active (soft float)
#else
#define SIM_LOOP_COMP_US 0
#endif
#endif
typedef std::map<std::string, double> Cfg;
static Cfg cfg = {
    // firmware loop period [us] (board profile), duration of `@` steps
    {"loop_us", SIM_LOOP_US}, {"loop_obs_us", SIM_LOOP_OBS_US}, {"loop_comp_us", SIM_LOOP_COMP_US},
    // loop time jitter: each loop lasts loop_us x (1 + u), u uniform in +-loop_jit (0: exactly periodic; a loop time
    // that is a multiple of the PWM period then samples the same point of the period every loop, which no MCU does)
    {"loop_jit", 0}, {"us_call", 0}, {"calc_us", 0}, {"us0", 0},
    // R_ds_on boards (current read across the low side MOSFETs): 1 = the MOSFET resistance is the sense resistance of
    // the firmware, one value (board files: rds = CS_SHUNT; simulated board: the firmware is given rds); 0 = a shunt
    {"rds_sense", SIM_RDS_SENSE},
    // plant (same keys as benchsim)
    {"R", SIM_R}, {"Ld", SIM_LD}, {"Lq", SIM_LQ}, {"kv", SIM_KV}, {"pp", SIM_PP}, {"rds", SIM_RDS}, {"tsw", SIM_TSW}, {"coss", SIM_COSS}, {"vf", 0.8}, {"vbus", SIM_VBUS}, {"noise", SIM_NOISE}, {"seed", 12345},
    // bus: capacitance, supply + leads resistance, current the supply absorbs (lab supply: 0), supply current limit
    {"cbus", SIM_CBUS}, {"rsup", 0.1}, {"isink", 0}, {"isrc", 0},
    // series resistance of the bus capacitor [Ohm] (electrolytic: tens of mOhm, not measured on our boards; 0: none)
    {"esr", 0},
    // saturation (flux drop at isat), back-EMF harmonics 5 and 7, current sense settling time constant [s]
    {"lsat", 0}, {"isat", 10}, {"ed", sim_eddy[0]}, {"eq", sim_eddy[1]}, {"fe", sim_eddy[2]}, {"feq", sim_eddy[3]},
    // eddy=1 / eddy=2: measured values of the 6427 wheel (SIM_EDDY1 / SIM_EDDY2 above); ed2 ... feq2: the second, fast part
    {"eddy", 0}, {"ed2", 0}, {"eq2", 0}, {"fe2", 15000}, {"feq2", 0}, {"h5", 0}, {"h7", 0}, {"tset", 0},
    // per board leg (channel A, B, C of the board, also with SIM_SWAP_PHASE_AB): extra dead time [s] and edge shift
    // [s per period, + = less high side time] (plant.h dta..dsc; Candas1/simplefoc-work#99)
    {"dta", 0}, {"dtb", 0}, {"dtc", 0}, {"dsa", 0}, {"dsb", 0}, {"dsc", 0},
    // all legs (plant.h): the high side turns on tasym earlier and the low side tasym later [s]; charge of the bootstrap
    // diode [C]. circuit=1 (F103): second power stage profile, SIM_CIRCUIT below
    {"tasym", 0}, {"qboot", 0}, {"circuit", 0},
    // ADC sampling (plant.h): sampling point (fraction of the period, 1 = top of the carrier), sampling window [s],
    // delay between conversions [s], sample-and-hold time constant [s], switching transient [A] and its decay [s]
    {"adc_sp", 1}, {"adc_tsamp", 0}, {"adc_tconv", 0}, {"adc_tau", 0}, {"adc_ring", 0}, {"adc_ring_t", 1e-6},
    // amplifier rail read by a window past the compare edge [A]: 0 = from adc_mid, CS_SHUNT, CS_GAIN; < 0 flips the sign
    {"adc_rail", 0},
    // 1: shunt under each low side MOSFET (ESC1), no current in it once this MOSFET is off (plant.h adc_shunt); start-up only
    {"adc_shunt", 0},
    {"J", sim_mech[0]}, {"B", sim_mech[2]}, {"tc", sim_mech[1]}, {"ts", 0}, {"vs", 0.05}, {"tl", 0}, {"tload", 0}, {"cog", sim_cog[0]}, {"ncog", sim_cog[1]}, {"cogph", SIM_COGPH},
    {"cog2", sim_cog2[0]}, {"ncog2", sim_cog2[1]}, {"cogph2", sim_cog2[2]}, {"cog3", sim_cog3[0]}, {"ncog3", sim_cog3[1]}, {"cogph3", sim_cog3[2]},
    {"hoff", sim_hall_err[0]}, {"hea", sim_hall_err[1]}, {"heb", sim_hall_err[2]}, {"hec", sim_hall_err[3]},
    {"hda", sim_hall_err[4]}, {"hdb", sim_hall_err[5]}, {"hdc", sim_hall_err[6]}, {"hhyst", 0}, {"hjit", SIM_HJIT}, {"th0", 20},
    // current sense: offset / gain errors appearing after the start-up offset calibration [A], [-]
    {"offa", sim_offs[0]}, {"offb", sim_offs[1]}, {"gaina", sim_gains[0]}, {"gainb", sim_gains[1]},
    // run time bus voltage read: true = vbus_k x read + vbus_off (board divider and input diode; 1, 0 = exact)
    {"vbus_k", sim_vbus_read[0]}, {"vbus_off", sim_vbus_read[1]},
    // hall wiring faults (edge case tests, edge_cases.py): hall_wire = which motor hall wire is on which board pin
    // (0 A B C as wired, 1 A and B swapped, 2 B and C swapped, 3 A and C swapped, 4 rotated: pin A gets wire B, ...);
    // hall_stuck_a / _b / _c: -1 connected, 0 / 1 the pin reads that level (wire unplugged: pull-up 1), changed
    // while running = one edge; hall_drop / hall_dup: probability that an edge interrupt is lost / called twice;
    // hall_dropn: the next n edge interrupts are lost (set while running)
    // set hall_pulse=<0..2>: a short glitch on pin A / B / C now (two edges, the level back as it was)
    {"hall_wire", 0}, {"hall_stuck_a", -1}, {"hall_stuck_b", -1}, {"hall_stuck_c", -1}, {"hall_drop", 0}, {"hall_dup", 0}, {"hall_dropn", 0},
#ifdef BOARD_SIM
    // pole pairs the firmware is given (0: the model's pp), wrong motor data test
    {"fw_pp", 0},
    // firmware side of the simulated board (include/board_sim.h), applied at the start-up: supply voltage the
    // firmware assumes, PWM frequency, dead zone (fraction of the period), sense resistor, amplifier gain
    // (inverting), measured phases (2 or 3), encoder lines
    {"fw_vsup", 26}, {"pwm", 16000}, {"dz", 0.01335}, {"shunt", 0.008}, {"csgain", 2.5}, {"csn", 2}, {"ppr", 1024},
    // board header constants: ALIGN_VOLTAGE [V], CURRENT_BANDWIDTH [Hz] (GD32F130 1.5 / 100, F103 0.8 / 100, ESC1 0.5 / 300)
    {"fw_align", 1.5}, {"fw_cbw", 100},
    // phase resistance the firmware is given at the start-up [Ohm], 0: the model's R (the bench boards: config.h 0.1664)
    {"fw_R", 0},
    // current sense offsets measured with the driver enabled (R_ds_on boards: 1, ESC1 shunts: 0)
    {"fw_csdrv", 1},
#endif
    // ADC: mid-scale voltage, low side off shift (R_ds_on sense reads ~0.2 V high with the MOSFETs off), 12 bit
    {"adc_mid", 1.65}, {"adc_off_shift", SIM_ADC_OFF_SHIFT}, {"adc_empty", SIM_ADC_EMPTY}, {"cs_sgna", 0}, {"cs_sgnb", 0}, {"adc_bits", 12}, {"adc_read_us", 0}, {"tx_us", 0},
    // console: time stamps on the firmware output, echo of the script commands
    {"stamp", 1}, {"echo", 1},
    // serve=<TCP port>: real time server for the Python tools (BENCH_SIM=127.0.0.1:<port>), speed = sim / wall time
    {"serve", 0}, {"speed", 1},
    // scpi=<TCP port> (with serve): virtual Rigol scope, phases to ground (vscope.h); its noise [V rms], the star
    // point of the floating motor [V] (< 0: half the bus)
    {"scpi", 0}, {"scope_noise", 0.01}, {"scope_vn", -1}};

static Plant* g_plant = nullptr;
#ifdef BOARD_SIM
int sim_pole_pairs = 15;
float sim_supply_voltage = 26, sim_dead_zone = 0.01335f, sim_cs_shunt = 0.008f, sim_cs_gain = -2.5f, sim_encoder_ppr = 1024;
float sim_align_voltage = 1.5f, sim_current_bandwidth = 100.0f;
bool sim_cs_cal_driver = true;
long sim_pwm_frequency = 16000;
int sim_cs_pin_c = _NC;
extern LowsideCurrentSense currentSense;
extern float bench_supply_v;  // bench.cpp
#endif
#ifdef ENCODER_A_PIN
extern Encoder encoder;
#endif
double simNow() { return g_plant ? g_plant->time() : 0; }

// ---------------------------------------------------------------- Arduino core
// Serial port of every board (built with BENCH_FORCE_SERIAL: no RTT in the simulation): input from the script /
// the server, output to the console with the sim time
class SimSerial : public Stream {
 public:
  static inline std::deque<char> in;   // commands typed / read from the script
  static inline std::string out_log;   // everything the firmware printed
  static inline bool show = true, stamp = true, line_start = true;
  // tx_us [us per byte] > 0: printing blocks the firmware that long, the model runs on with the last PWM (MCU USB CDC:
  // Phoque2 ED of ~24 kB took ~0.1 s, 23/12 -> ~4 us/byte; the 13:51 overcurrent cut of kvrun at 24 V came from it)
  static inline double tx_us = 0;
  void out(const char* x) override {
    out_log += x;
    if (tx_us > 0 && g_plant) g_plant->advance(strlen(x) * tx_us * 1e-6);
    if (!show) return;
    for (const char* c = x; *c; c++) {
      if (line_start && stamp) printf("[%9.4f] ", simNow());
      putchar(*c);
      line_start = *c == '\n';
    }
    fflush(stdout);
  }
  int available() override { return (int)in.size(); }
  int read() override { if (in.empty()) return -1; char c = in.front(); in.pop_front(); return (unsigned char)c; }
  int peek() override { return in.empty() ? -1 : (unsigned char)in.front(); }
};
static SimSerial serial_;
Stream& Serial = serial_;
// time inside a loop (cfg us_call > 0): each micros() call made by loop() advances the model by us_call, so that the
// hall interrupts can fire between two reads of the clock of the same loop, as on the MCU (where loopFOC takes
// hundreds of us); step() then advances what is left of the loop time. 0: the whole loop runs at one instant.
static double g_us_call = 0, g_loop_used = 0;
static bool g_in_loop = false, g_in_isr = false;
unsigned long micros() {
  if (!g_plant) return 0;
  if (g_in_loop && !g_in_isr && g_us_call > 0) { g_plant->advance(g_us_call * 1e-6); g_loop_used += g_us_call; }
  // us0: clock at model time 0, to cross the MCU clock wraps quickly (us0=2147000000: 2^31 us after 8 min,
  // 4294000000: 2^32 after 16 min); the clock is 32 bits as on the MCU (unsigned long is 32 bits in ARCH=-m32 builds)
  static double& us0 = cfg["us0"];
  return (unsigned long)(uint32_t)(uint64_t)(g_plant->time() * 1e6 + us0);
}
unsigned long millis() { return micros() / 1000; }
#define SIM_ADVANCE(s) g_plant->advance(s)
void delay(unsigned long ms) { if (g_plant) SIM_ADVANCE(ms * 1e-3); }
void delayMicroseconds(unsigned int us) { if (g_plant) SIM_ADVANCE(us * 1e-6); }
static int self_hold = -1;
void pinMode(int, int) {}
void digitalWrite(int pin, int v) {
#ifdef SELF_HOLD_PIN
  if (pin == SELF_HOLD_PIN) self_hold = v;
#endif
  (void)pin; (void)v;
}
// the pins the motor's hall wires are on: BENCH_SWAP_HALL_AB only swaps the firmware's inputs, not the wires
#ifdef BENCH_SWAP_HALL_AB
#define SIM_HALL_PIN_A HALL_B_PIN
#define SIM_HALL_PIN_B HALL_A_PIN
#else
#define SIM_HALL_PIN_A HALL_A_PIN
#define SIM_HALL_PIN_B HALL_B_PIN
#endif
#ifdef HALL_A_PIN
// hall wiring faults (cfg hall_*): wire on each board pin, stuck pins, glitch
static const int hall_perm[5][3] = {{0, 1, 2}, {1, 0, 2}, {0, 2, 1}, {2, 1, 0}, {1, 2, 0}};
static int hall_glitch_pin = -1;  // pin inverted during a glitch (hall_pulse)
static int hallWire(int pin_k) { int w = (int)cfg["hall_wire"]; return hall_perm[w >= 0 && w < 5 ? w : 0][pin_k]; }
static int hallPinLevel(int pin_k) {  // pin_k 0..2 = board pin A, B, C
  static const char* st[3] = {"hall_stuck_a", "hall_stuck_b", "hall_stuck_c"};
  double s = cfg[st[pin_k]];
  int v = s >= 0 ? (int)s : g_plant->hallCode() >> (2 - hallWire(pin_k)) & 1;
  return pin_k == hall_glitch_pin ? !v : v;
}
#endif
int digitalRead(int pin) {
#ifdef BOARD_PHOQUE2
  if (pin == PHOQUE_DRV_NFAULT) return 1;  // DRV8323 nFAULT: no fault
#endif
#ifdef HALL_A_PIN
  if (!g_plant) return 0;
  if (pin == SIM_HALL_PIN_A) return hallPinLevel(0);  // the motor's hall A / B / C wires (board pins)
  if (pin == SIM_HALL_PIN_B) return hallPinLevel(1);
  if (pin == HALL_C_PIN) return hallPinLevel(2);
#endif
#ifdef ENCODER_A_PIN
  if (!g_plant) return 0;
  if (pin == ENCODER_A_PIN) return g_plant->encA();
  if (pin == ENCODER_B_PIN) return g_plant->encB();
#endif
  (void)pin;
  return 0;
}
static std::mt19937 adc_rng(1);
static int g_adc_res = 10;  // analogReadResolution (Phoque2 board code: 12 bit for the NTC and the phase dividers)
void analogReadResolution(int bits) { g_adc_res = bits; }
#ifdef BOARD_PHOQUE2
// SC60228: 12 bit mechanical angle, direction opposite to the model's (CCW) and offset so that the stored zero of
// board_phoque2.h (PHOQUE_ENC_ZERO 3.7368, PHOQUE_ENC_DIRECTION CCW) gives the model's electrical angle
int sim_sc60228_raw() {
  if (!g_plant) return 0;
#ifndef PHOQUE_ENC_ZERO
  return 0;  // no magnet in front of the encoder (hoverboard wheel)
#else
  double m = -(g_plant->th + PHOQUE_ENC_ZERO) / SIM_PP;
  m = std::fmod(m, 2 * M_PI); if (m < 0) m += 2 * M_PI;
  return (int)(m / (2 * M_PI) * 4096) & 4095;
#endif
}
// phase voltage to ground, averaged over the PWM period, as the divider + ADC sample sees it (manual 5.3: Vpin =
// (V + 33) / 21): driven: duty x bus minus the dead-time loss on the current's side; floating: back-EMF around the
// star point (pulled to ground by the dividers)
static double simPhaseVolt(int x) {
  double ia, ib, ic; g_plant->phaseCurrents(ia, ib, ic);
  const double i[3] = {ia, ib, ic};
  if (g_plant->phaseEnabled(x)) return g_plant->vper[x];  // node voltage over the last PWM period (dead time and knee of the plant itself)
  (void)i;
  double psi = 60 / (std::sqrt(3.0) * M_PI * g_plant->P.kv * g_plant->P.pp * 2) * std::sqrt(3.0);  // line-line peak / speed
  auto emf = [&](int k) { return g_plant->w * g_plant->P.pp * psi / std::sqrt(3.0) * -std::sin(g_plant->th - k * 2 * M_PI / 3); };
  // a floating node sits at the star point + its own back-EMF; with other phases driven (EC<duty>,<phase>, #124) the
  // star point follows them through the windings (no current: only the dividers load the nodes)
  double star = 0; int n = 0;
  for (int k = 0; k < 3; k++) if (g_plant->phaseEnabled(k)) { star += g_plant->vper[k] - emf(k); n++; }
  return (n ? star / n : 0.0) + emf(x);
}
#endif
int analogRead(int pin) {  // 10 bit as the Arduino default
#ifdef BOARD_PHOQUE2
  if (g_plant) {
    const double full = (1 << g_adc_res) - 1;
    if (pin == PHOQUE_TEMP_PIN) return (int)std::lround(0.733 / 3.3 * full);  // 30.5 C (NTC to 3.3 V, 22k)
    int x = pin == PA0 ? 0 : pin == PA1 ? 1 : pin == PA3 ? 2 : -1;
    if (x >= 0) {
      double v = (simPhaseVolt(x) + 33) / 21 / 3.3 * full + std::normal_distribution<double>(0, 1.0)(adc_rng);
      return std::max(0, std::min((int)full, (int)std::lround(v)));
    }
  }
#endif
#ifdef VBUS_PIN
  if (pin == VBUS_PIN && g_plant) {
    double v = g_plant->vb / VBUS_GAIN / 3.3 * 1023 + std::normal_distribution<double>(0, 0.5)(adc_rng);
    return std::max(0, std::min(1023, (int)std::lround(v)));
  }
#endif
  (void)pin;
  return 0;
}
#ifdef BENCH_VBUS_RUNTIME_PIN
// regular conversion on the current sense ADC (STM32 SimpleFOC dev): bus voltage / board divider, 12 bit
float _readRegularADCVoltage(const int pin) {
  if (pin != BENCH_VBUS_RUNTIME_PIN || !g_plant) return -1;
#ifndef SIM_VBUS_DIV
#define SIM_VBUS_DIV BENCH_VBUS_RUNTIME_GAIN
#endif
  double v = (g_plant->vb - cfg["vbus_off"]) / cfg["vbus_k"] / SIM_VBUS_DIV
      + std::normal_distribution<double>(0, 0.002)(adc_rng);
  return (float)std::max(0.0, std::min(3.3, v));
}
#endif
static std::map<int, void (*)()> g_isr;
void attachInterrupt(int irq, void (*isr)(), int) { g_isr[irq] = isr; }
#ifdef HALL_A_PIN
static void hallIsr(int pin_k) {  // interrupt of board pin A, B, C
  const int pins[3] = {SIM_HALL_PIN_A, SIM_HALL_PIN_B, HALL_C_PIN};
  auto it = g_isr.find(pins[pin_k]);
  g_in_isr = true;
  if (it != g_isr.end() && it->second) it->second();
  g_in_isr = false;
}
static std::mt19937 hall_rng(7);
#endif
static void hallEdge(int k) {  // interrupt at the edge time of the motor's hall wire k
#ifdef HALL_A_PIN
  int pin_k = 0;
  while (pin_k < 2 && hallWire(pin_k) != k) pin_k++;
  static const char* st[3] = {"hall_stuck_a", "hall_stuck_b", "hall_stuck_c"};
  if (cfg[st[pin_k]] >= 0) return;  // pin not connected to the wire: no edge
  std::uniform_real_distribution<double> u(0, 1);
  if (cfg["hall_drop"] > 0 && u(hall_rng) < cfg["hall_drop"]) return;  // interrupt lost
  if (cfg["hall_dropn"] >= 1) { cfg["hall_dropn"] -= 1; return; }
  hallIsr(pin_k);
  if (cfg["hall_dup"] > 0 && u(hall_rng) < cfg["hall_dup"]) hallIsr(pin_k);  // called twice
#endif
  (void)k;
}

static void encEdge(int k) {
#ifdef ENCODER_A_PIN
  auto it = g_isr.find(k == 0 ? ENCODER_A_PIN : ENCODER_B_PIN);
  if (it != g_isr.end() && it->second) it->second();
#endif
  (void)k;
}

// ---------------------------------------------------------------- SimpleFOC hardware_api
struct SimPwm { long freq; float dead_zone; };
static SimPwm g_pwm;
void* _configure6PWM(long pwm_frequency, float dead_zone, const int, const int, const int, const int, const int, const int) {
  if (!pwm_frequency || pwm_frequency == NOT_SET) pwm_frequency = BENCH_PWM_FREQUENCY;
  g_pwm = {pwm_frequency, dead_zone};
  // dead_zone: fraction of the PWM period (GD32 driver: dead_zone * timer clock / pwm frequency cycles, STM32
  // driver: dead_zone / pwm frequency in ns)
  g_plant->configure((double)pwm_frequency, dead_zone / (double)pwm_frequency);
  return &g_pwm;
}
// SIM_SWAP_PHASE_AB: motor phase wires A and B swapped at the board (board channel A drives motor phase B and its
// shunt reads motor phase B), to try a rewiring before the bench (Candas1/simplefoc-work#77)
#ifdef SIM_SWAP_PHASE_AB
static const int sim_ph[3] = {1, 0, 2};
#else
static const int sim_ph[3] = {0, 1, 2};
#endif
void _writeDutyCycle6PWM(float dc_a, float dc_b, float dc_c, PhaseState* ps, void*) {
  float dc[3];
  dc[sim_ph[0]] = dc_a; dc[sim_ph[1]] = dc_b; dc[sim_ph[2]] = dc_c;
  // calc_us: calculation between the reading of the currents and the write of the duty cycles, part of loop_us
  if (g_in_loop && !g_in_isr && cfg["calc_us"] > 0) { g_plant->advance(cfg["calc_us"] * 1e-6); g_loop_used += cfg["calc_us"]; }
  g_plant->setDuty(dc[0], dc[1], dc[2]);
  int m = 0;
  for (int x = 0; x < 3; x++) if (ps[x] != PhaseState::PHASE_OFF) m |= 1 << sim_ph[x];  // HI / LO only: treated as ON
  g_plant->setPhaseEnable(m);
}
struct SimAdc { int pinA, pinB, pinC; long nconv0; };
static SimAdc g_adc;
void* _configureADCLowSide(const void*, const int pinA, const int pinB, const int pinC) {
  g_adc = {pinA, pinB, pinC, g_plant->nconv};
  return &g_adc;
}
void* _driverSyncLowSide(void*, void* cs_params) { return cs_params; }
void _startADC3PinConversionLowSide() {}
// ADC voltage of the last sample (top of the carrier, or the adc_* window of the plant): mid-scale + current * CS_SHUNT * gain,
// +adc_off_shift on a phase whose MOSFETs are off (driver disabled), quantised.
// adc_empty 1: 0 V until the ADC has made its first conversion after _configureADCLowSide, as the data register of the
// boards (STM32F1 / G4 injected conversions, measured: the library's first calibrateOffsets read was 0, #94); without
// it the first read returned the last sample, taken while the driver was still disabled (+adc_off_shift, #104)
static void traceTick();
float _readADCVoltageLowSide(const int pin, const void*) {
  // adc_read_us > 0: time one channel read costs on the MCU (register read + conversion to volts + the library's share
  // of getPhaseCurrents / getDQCurrents), so that blocking routines that read in a loop (XU, characteriseMotor) see the
  // board's read rate (ESC1, #110: ~20 us per 3-phase read + dq with a 10 us delay -> ~3.3 us per channel)
  if (cfg["adc_read_us"] > 0) {
    g_plant->advance(cfg["adc_read_us"] * 1e-6);
    if (g_in_loop) g_loop_used += cfg["adc_read_us"];
    traceTick();                                // blocking routines (XX step): trace on their reads too
  }
  if (cfg["adc_empty"] != 0 && g_plant->nconv == g_adc.nconv0) return 0;
  double i = 0;
  int x = -1;
  if (pin == g_adc.pinA) x = sim_ph[0];
  else if (pin == g_adc.pinB) x = sim_ph[1];
  else if (pin == g_adc.pinC && _isset(pin)) x = sim_ph[2];
  if (x >= 0) i = x == 0 ? g_plant->adc_a : x == 1 ? g_plant->adc_b : g_plant->adc_c;
  // cs_sgna / cs_sgnb [A]: reading error that follows the sign of the current on board channel A / B (an offset seen
  // only while current flows, zero at the offset calibration), smoothed over +-30 mA (#77)
  if (pin == g_adc.pinA) i += cfg["cs_sgna"] * std::tanh(i / 0.03);
  else if (pin == g_adc.pinB) i += cfg["cs_sgnb"] * std::tanh(i / 0.03);
#ifndef SIM_CS_SHUNT_ADC
#define SIM_CS_SHUNT_ADC CS_SHUNT
#endif
  double v = cfg["adc_mid"] + i * SIM_CS_SHUNT_ADC * CS_GAIN;
  if (x >= 0 && !g_plant->phaseEnabled(x)) v += cfg["adc_off_shift"];
  double q = 3.3 / std::pow(2.0, cfg["adc_bits"]);
  v = std::max(0.0, std::min(3.3, std::round(v / q) * q));
  return (float)v;
}

// ---------------------------------------------------------------- simulation
static FILE* g_trace = nullptr;
static double g_trace_dt = 0, g_trace_next = 0;

// true state for SV10 (lib/testbench/src/hall_angle.h): 0 electrical angle [rad], 1 electrical velocity [rad/s]
double simTruth(int k) { return k == 0 ? std::fmod(g_plant->th, 2 * M_PI) : g_plant->w * g_plant->P.pp; }
static void traceRow() {
  double ia, ib, ic;
  g_plant->phaseCurrents(ia, ib, ic);
  fprintf(g_trace, "%.5f,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.9g,%.9g,%.4f\n",
          g_plant->time(), (int)dbg.enabled, (int)dbg.fault, dbg.ia, dbg.ib, dbg.ic, dbg.iq, dbg.id, dbg.uq, dbg.ud,
          dbg.electrical_angle, dbg.velocity, dbg.sensor_angle, (unsigned)dbg.hall, ia, ib, g_plant->id, g_plant->iq,
          g_plant->w, std::fmod(g_plant->th, 2 * M_PI), dbg.obs_angle,
          motor.shaft_angle, motor.target, g_plant->vb);
}
static void traceTick() { if (g_trace && g_plant->time() >= g_trace_next) { traceRow(); g_trace_next += g_trace_dt; } }

// `rec <file> <us>`: true state of the model at a fixed step (float32: torque te, id, iq, w), finer than the firmware
// loop and than the PWM period, for the spectrum of the torque (audible_ripple.py)
static FILE* g_rec = nullptr;
static void recDrain() {
  for (const PlantSample& x : g_plant->rec) { const float v[4] = {x.te, x.id, x.iq, x.w}; fwrite(v, sizeof v, 1, g_rec); }
  g_plant->rec.clear();
}
static void recStop() { if (g_rec) { recDrain(); fclose(g_rec); g_rec = nullptr; } g_plant->P.rec_dt = 0; }

// one firmware loop: loop() then the time it takes on the MCU
static VScope* g_vscope = nullptr;  // serve mode with scpi=<port>

static void step() {
  g_us_call = cfg["us_call"]; g_loop_used = 0; g_in_loop = true;
  loop();
  g_in_loop = false;
  double us = observer_on ? cfg["loop_obs_us"] : cfg["loop_us"];
#ifndef BENCH_NO_DEADTIME
  if (motor.deadtime_compensation > 0) us += cfg["loop_comp_us"];
#endif
  if (cfg["loop_jit"] > 0) {
    static std::mt19937 jit_rng(7);
    us *= 1 + cfg["loop_jit"] * std::uniform_real_distribution<double>(-1, 1)(jit_rng);
  }
  us -= g_loop_used;                            // time already spent inside the loop (us_call)
  if (us > 0) g_plant->advance(us * 1e-6);
  if (g_vscope) g_vscope->record(*g_plant);
  if (g_rec) recDrain();
  if (g_trace && g_plant->time() >= g_trace_next) { traceRow(); g_trace_next += g_trace_dt; }
}

static void runFor(double s) {
  const double end = g_plant->time() + s;
  while (g_plant->time() < end) step();
}

static void printState() {
  double ia, ib, ic;
  g_plant->phaseCurrents(ia, ib, ic);
  printf("[%9.4f] # enabled %d fault %d | dbg ia %.3f ib %.3f iq %.3f id %.3f uq %.3f ud %.3f vel %.3f hall %u | "
         "true ia %.3f ib %.3f iq %.3f id %.3f w %.3f rad/s, angle %.1f deg el. | bus %.2f V supply %.3f A\n",
         g_plant->time(), (int)dbg.enabled, (int)dbg.fault, dbg.ia, dbg.ib, dbg.iq, dbg.id, dbg.uq, dbg.ud,
         dbg.velocity, (unsigned)dbg.hall, ia, ib, g_plant->iq, g_plant->id, g_plant->w,
         std::fmod(g_plant->th, 2 * M_PI) * 180 / M_PI, g_plant->vb, g_plant->isup);
}

// plant parameters that can change while running (`set key=value`)
static double* plantParam(const std::string& k) {
  if (!g_plant) return nullptr;  // before the start-up: the cfg values (board profile)
  PlantParams& P = g_plant->P;
  std::map<std::string, double*> m = {{"R", &P.R}, {"Ld", &P.Ld}, {"Lq", &P.Lq}, {"kv", &P.kv}, {"rds", &P.rds},
      {"tsw", &P.tsw}, {"tasym", &P.tasym}, {"qboot", &P.qboot}, {"coss", &P.coss}, {"vf", &P.vf}, {"vbus", &P.vbus}, {"noise", &P.noise}, {"J", &P.J},
      {"B", &P.B}, {"tc", &P.tc}, {"ts", &P.ts}, {"vs", &P.vs}, {"tl", &P.tl}, {"cog", &P.cog}, {"ncog", &P.ncog}, {"cogph", &P.cogph},
      {"cog2", &P.cog2}, {"ncog2", &P.ncog2}, {"cogph2", &P.cogph2}, {"cog3", &P.cog3}, {"ncog3", &P.ncog3}, {"cogph3", &P.cogph3},
      {"offa", &P.offa}, {"offb", &P.offb}, {"gaina", &P.gaina}, {"gainb", &P.gainb}, {"hoff", &P.hoff},
      {"hea", &P.hea}, {"heb", &P.heb}, {"hec", &P.hec}, {"hda", &P.hda}, {"hdb", &P.hdb}, {"hdc", &P.hdc}, {"hhyst", &P.hhyst}, {"hjit", &P.hjit}, {"cbus", &P.cbus}, {"rsup", &P.rsup},
      {"isink", &P.isink}, {"isrc", &P.isrc}, {"esr", &P.esr}, {"lsat", &P.lsat}, {"isat", &P.isat}, {"ed", &P.ed}, {"eq", &P.eq}, {"fe", &P.fe}, {"feq", &P.feq}, {"ed2", &P.ed2}, {"eq2", &P.eq2}, {"fe2", &P.fe2}, {"feq2", &P.feq2}, {"h5", &P.h5}, {"h7", &P.h7},
      {"tset", &P.tset}, {"adc_sp", &P.adc_sp}, {"adc_tsamp", &P.adc_tsamp}, {"adc_tconv", &P.adc_tconv},
      {"adc_tau", &P.adc_tau}, {"adc_ring", &P.adc_ring}, {"adc_ring_t", &P.adc_ring_t}, {"adc_rail", &P.adc_rail}};
  // per leg values by board channel: board channel x drives plant phase sim_ph[x]
  double* dtp[3] = {&P.dta, &P.dtb, &P.dtc}, *dsp[3] = {&P.dsa, &P.dsb, &P.dsc};
  const char* ch = "abc";
  for (int x = 0; x < 3; x++) { m[std::string("dt") + ch[x]] = dtp[sim_ph[x]]; m[std::string("ds") + ch[x]] = dsp[sim_ph[x]]; }
  double* offp[2] = {&P.offa, &P.offb}, *gainp[2] = {&P.gaina, &P.gainb};  // sensing errors: by board channel too
  for (int x = 0; x < 2; x++) { m[std::string("off") + ch[x]] = offp[sim_ph[x]]; m[std::string("gain") + ch[x]] = gainp[sim_ph[x]]; }
  auto it = m.find(k);
  return it == m.end() ? nullptr : it->second;
}
static bool setPlant(const std::string& k, double v) {
  if (double* p = plantParam(k)) {
    *p = v;
    if (k == "tsw") g_plant->retime();
    if (cfg.count(k)) cfg[k] = v;  // kept for a restart
    return true;
  }
  PlantParams& P = g_plant->P;
  if (k == "brake") { P.brake = v != 0; return true; }
  if (k == "locked") { P.locked = v != 0; if (P.locked) g_plant->w = 0; return true; }
#ifdef HALL_A_PIN
  if (k == "hall_stuck_a" || k == "hall_stuck_b" || k == "hall_stuck_c" || k == "hall_wire") {
    int before[3], pin_k;
    for (pin_k = 0; pin_k < 3; pin_k++) before[pin_k] = hallPinLevel(pin_k);
    cfg[k] = v;
    for (pin_k = 0; pin_k < 3; pin_k++) if (hallPinLevel(pin_k) != before[pin_k]) hallIsr(pin_k);  // the pin changes
    return true;
  }
  if (k == "hall_pulse") {  // glitch: the pin flips and comes back (two interrupts)
    int pin_k = (int)v;
    if (pin_k < 0 || pin_k > 2) return false;
    hall_glitch_pin = pin_k; hallIsr(pin_k);
    hall_glitch_pin = -1; hallIsr(pin_k);
    return true;
  }
#endif
  if (cfg.count(k)) { cfg[k] = v; return true; }  // loop_us, adc_*, ...
  return false;
}
static bool getParam(const std::string& k, double& v) {
  if (double* p = plantParam(k)) { v = *p; return true; }
  if (cfg.count(k)) { v = cfg[k]; return true; }
  return false;
}

// model from cfg, then the firmware start-up (setup(): ~4 s of sim time)
static void startFirmware() {
  PlantParams pp;
  pp.R = cfg["R"]; pp.Ld = cfg["Ld"]; pp.Lq = cfg["Lq"]; pp.kv = cfg["kv"]; pp.rds = cfg["rds"]; pp.tsw = cfg["tsw"]; pp.tasym = cfg["tasym"]; pp.qboot = cfg["qboot"]; pp.coss = cfg["coss"]; pp.vf = cfg["vf"]; pp.vbus = cfg["vbus"];
  pp.cbus = cfg["cbus"]; pp.rsup = cfg["rsup"]; pp.isink = cfg["isink"]; pp.isrc = cfg["isrc"]; pp.esr = cfg["esr"]; pp.adc_shunt = cfg["adc_shunt"] != 0;
  pp.lsat = cfg["lsat"]; pp.isat = cfg["isat"]; pp.ed = cfg["ed"]; pp.eq = cfg["eq"]; pp.fe = cfg["fe"]; pp.feq = cfg["feq"]; pp.ed2 = cfg["ed2"]; pp.eq2 = cfg["eq2"]; pp.fe2 = cfg["fe2"]; pp.feq2 = cfg["feq2"]; pp.h5 = cfg["h5"]; pp.h7 = cfg["h7"]; pp.tset = cfg["tset"];
  pp.adc_sp = cfg["adc_sp"]; pp.adc_tsamp = cfg["adc_tsamp"]; pp.adc_tconv = cfg["adc_tconv"]; pp.adc_tau = cfg["adc_tau"];
  pp.adc_ring = cfg["adc_ring"]; pp.adc_ring_t = cfg["adc_ring_t"];
  pp.noise = cfg["noise"]; pp.seed = (uint32_t)cfg["seed"]; pp.J = cfg["J"]; pp.B = cfg["B"]; pp.tc = cfg["tc"]; pp.ts = cfg["ts"]; pp.vs = cfg["vs"];
  pp.tl = cfg["tl"]; pp.tload = cfg["tload"]; pp.cog = cfg["cog"]; pp.ncog = cfg["ncog"]; pp.cogph = cfg["cogph"];
  pp.cog2 = cfg["cog2"]; pp.ncog2 = cfg["ncog2"]; pp.cogph2 = cfg["cogph2"]; pp.cog3 = cfg["cog3"]; pp.ncog3 = cfg["ncog3"]; pp.cogph3 = cfg["cogph3"];
  pp.hoff = cfg["hoff"]; pp.hea = cfg["hea"]; pp.heb = cfg["heb"]; pp.hec = cfg["hec"]; pp.hhyst = cfg["hhyst"]; pp.hjit = cfg["hjit"];
  pp.hda = cfg["hda"]; pp.hdb = cfg["hdb"]; pp.hdc = cfg["hdc"];
  {
    double* dtp[3] = {&pp.dta, &pp.dtb, &pp.dtc}, *dsp[3] = {&pp.dsa, &pp.dsb, &pp.dsc};
    const char* ch = "abc";
    for (int x = 0; x < 3; x++) { *dtp[sim_ph[x]] = cfg[std::string("dt") + ch[x]]; *dsp[sim_ph[x]] = cfg[std::string("ds") + ch[x]]; }
  }
  pp.th0 = cfg["th0"] * M_PI / 180;
  pp.pp = (int)cfg["pp"];
#ifdef BOARD_SIM
  bench_supply_v = (float)cfg["fw_vsup"];  // the bench copied the 26 V default before main()
  sim_supply_voltage = (float)cfg["fw_vsup"]; sim_pwm_frequency = (long)cfg["pwm"]; sim_dead_zone = (float)cfg["dz"];
  sim_cs_shunt = (float)(cfg["rds_sense"] > 0 ? cfg["rds"] : cfg["shunt"]);  // across the MOSFETs: their R_ds_on
  sim_cs_gain = -(float)cfg["csgain"]; sim_cs_pin_c = cfg["csn"] >= 3 ? PA5 : _NC;
  sim_encoder_ppr = (float)cfg["ppr"];
  sim_align_voltage = (float)cfg["fw_align"]; sim_current_bandwidth = (float)cfg["fw_cbw"];
  sim_cs_cal_driver = cfg["fw_csdrv"] != 0;
  currentSense = LowsideCurrentSense(CS_SHUNT, CS_GAIN, CS_PINS);  // constructed before these values were known
  // the firmware knows the motor: R, Ld, Lq, KV of the model at the start-up (changed later with `set`: model only,
  // a wrong motor data set for the firmware, until the motor commands MR, MID, MIQ, MK or the next start-up)
  motor.phase_resistance = (float)(cfg["fw_R"] > 0 ? cfg["fw_R"] : cfg["R"]);
  motor.axis_inductance = {(float)cfg["Ld"], (float)cfg["Lq"]};
  motor.phase_inductance = (float)cfg["Lq"];
  motor.KV_rating = (float)cfg["kv"];
  sim_pole_pairs = (int)(cfg["fw_pp"] > 0 ? cfg["fw_pp"] : cfg["pp"]);  // hall cpr: bench_setup()
  motor.pole_pairs = sim_pole_pairs;
  observer.flux_linkage = 60 / (_SQRT3 * _PI * motor.KV_rating * motor.pole_pairs * 2);  // as its constructor
#endif
  if (cfg["rds_sense"] > 0) pp.rds = SIM_CS_SHUNT_ADC;  // R_ds_on boards: the same resistance as the current reading
#ifdef ENCODER_A_PIN
  encoder.cpr = ENCODER_PPR;  // lines: init() multiplies by 4 (quadrature)
  pp.ppr = ENCODER_PPR;
#endif
  { const int cs[3] = {CS_PINS}; pp.adc3 = _isset(cs[2]); }  // 3 measured phases (shunt boards)
  pp.adc_rail = cfg["adc_rail"] != 0 ? cfg["adc_rail"] : cfg["adc_mid"] / std::fabs((double)SIM_CS_SHUNT_ADC * (double)CS_GAIN);
  g_plant = new Plant(pp);
  g_plant->onHall = hallEdge;
  g_plant->onEnc = encEdge;
  SimSerial::stamp = cfg["stamp"] != 0;
  SimSerial::tx_us = cfg["tx_us"];
  setup();
  // offset / gain errors that appear after the start-up calibration (e.g. drift of the R_ds_on sensing)
  Plant& plant = *g_plant;
  // by board channel (sensing errors belong to the board's amplifier, not to the motor phase): SIM_SWAP_PHASE_AB
  // puts channel A's errors on the plant phase it reads (#99)
  double* offp[2] = {&plant.P.offa, &plant.P.offb}, *gainp[2] = {&plant.P.gaina, &plant.P.gainb};
  *offp[sim_ph[0]] = cfg["offa"]; *offp[sim_ph[1]] = cfg["offb"];
  *gainp[sim_ph[0]] = cfg["gaina"]; *gainp[sim_ph[1]] = cfg["gainb"];
}

// ---------------------------------------------------------------- server for the Python tools (tools/board_mem.py)
// One client at a time, text protocol, one request line -> one reply line:
//   S                      symbols: "name size ..." (dbg, rec_buf, rec_n, rec_running, hall_edges, hall_edge_n,
//                          obs_log, obs_log_n, cal_buf, cal_n, cal_seq, cal_t_us, cal_info)
//   M <name> <off> <size>  memory of a firmware variable, hex
//   W <hex>                bytes to the serial input (commands)          -> "ok"
//   O                      serial output since the last O, hex
//   T                      sim time [s]
extern "C" { extern Sample rec_buf[RECORD_SAMPLES]; extern volatile int32_t rec_n; extern volatile int32_t rec_running; }
#ifdef HALL_EDGE_N
extern "C" { extern HallEdge hall_edges[HALL_EDGE_N]; extern volatile uint32_t hall_edge_n; }
#endif
struct Sym { const char* name; const volatile void* addr; size_t size; };
static std::vector<Sym> symbols() {
  std::vector<Sym> v = {{"dbg", &dbg, sizeof dbg}, {"dbg_snap", &dbg_snap, sizeof dbg_snap},
                        {"dbg_snap_req", &dbg_snap_req, sizeof dbg_snap_req}, {"rec_buf", rec_buf, sizeof rec_buf},
                        {"rec_n", &rec_n, sizeof rec_n}, {"rec_running", &rec_running, sizeof rec_running}};
#ifdef BENCH_CALIB_SAMPLES
  v.push_back({"cal_buf", cal_buf, sizeof cal_buf});
  v.push_back({"cal_n", &cal_n, sizeof cal_n});
  v.push_back({"cal_seq", &cal_seq, sizeof cal_seq});
  v.push_back({"cal_t_us", cal_t_us, sizeof cal_t_us});
  v.push_back({"cal_info", cal_info, sizeof cal_info});
#endif
#ifdef HALL_EDGE_N
  v.push_back({"hall_edges", hall_edges, sizeof hall_edges});
  v.push_back({"hall_edge_n", &hall_edge_n, sizeof hall_edge_n});
#ifdef BENCH_HALL_TABLE_LOWER
  v.push_back({"obs_log", obs_log, sizeof obs_log});
  v.push_back({"obs_log_n", &obs_log_n, sizeof obs_log_n});
#endif
#endif
  return v;
}
static std::string hexOf(const volatile void* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string h;
  const volatile uint8_t* b = (const volatile uint8_t*)p;
  for (size_t i = 0; i < n; i++) { h += d[b[i] >> 4]; h += d[b[i] & 15]; }
  return h;
}
static std::string handle(const std::string& l, size_t& out_pos) {
  char c = l.empty() ? ' ' : l[0];
  if (c == 'S') { std::string r; for (auto& y : symbols()) r += std::string(y.name) + " " + std::to_string(y.size) + " "; return r; }
  if (c == 'M') {
    char name[64]; size_t off = 0, n = 0;
    if (sscanf(l.c_str(), "M %63s %zu %zu", name, &off, &n) == 3)
      for (auto& y : symbols()) if (!strcmp(y.name, name) && off + n <= y.size) return hexOf((const volatile uint8_t*)y.addr + off, n);
    return "error";
  }
  if (c == 'P') {   // P <symbol> <offset> <hex bytes>: probe write to the firmware memory
    char name[64], hex[256]; size_t off = 0;
    if (sscanf(l.c_str(), "P %63s %zu %255s", name, &off, hex) == 3) {
      size_t n = strlen(hex) / 2;
      for (auto& y : symbols()) if (!strcmp(y.name, name) && off + n <= y.size) {
        for (size_t i = 0; i < n; i++) ((volatile uint8_t*)y.addr)[off + i] = (uint8_t)strtol(std::string(hex + 2 * i, 2).c_str(), nullptr, 16);
        return "ok";
      }
    }
    return "error";
  }
  if (c == 'X') {   // X <key>=<value>: as "set" in a script, a fault in the middle of a tool's run
    auto e = l.find('=');
    return l.size() > 2 && e != std::string::npos && setPlant(l.substr(2, e - 2), atof(l.c_str() + e + 1)) ? "ok" : "error";
  }
  if (c == 'W') {
    for (size_t i = 2; i + 1 < l.size(); i += 2) SimSerial::in.push_back((char)strtol(l.substr(i, 2).c_str(), nullptr, 16));
    return "ok";
  }
  if (c == 'O') { std::string& o = SimSerial::out_log; std::string r = hexOf(o.data() + out_pos, o.size() - out_pos); out_pos = o.size(); return r; }
  if (c == 'T') { char b[32]; snprintf(b, 32, "%.6f", g_plant->time()); return b; }
  return "error";
}
static int serve(int port) {
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(ls, (sockaddr*)&a, sizeof a) || listen(ls, 1)) { perror("bind"); return 1; }
  fcntl(ls, F_SETFL, O_NONBLOCK);
  printf("# serving on 127.0.0.1:%d (BENCH_SIM=127.0.0.1:%d), Ctrl-C to stop\n", port, port);
  // virtual scope (vscope.h): its own port, one client, SCPI lines
  int sls = -1, scl = -1;
  std::string srx;
  if (cfg["scpi"] > 0) {
    static VScope vs(cfg["scope_noise"], cfg["scope_vn"]);
    g_vscope = &vs;
    sls = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(sls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in sa{};
    sa.sin_family = AF_INET; sa.sin_port = htons((int)cfg["scpi"]); sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(sls, (sockaddr*)&sa, sizeof sa) || listen(sls, 1)) { perror("bind scpi"); return 1; }
    fcntl(sls, F_SETFL, O_NONBLOCK);
    printf("# virtual scope on 127.0.0.1:%d (--ip 127.0.0.1 --scope-port %d)\n", (int)cfg["scpi"], (int)cfg["scpi"]);
  }
  fflush(stdout);
  int cl = -1;
  std::string rx;
  size_t out_pos = SimSerial::out_log.size();
  const double speed = cfg["speed"];
  auto w0 = std::chrono::steady_clock::now();
  const double s0 = g_plant->time();
  double s0r = s0;  // model time at the last clock base
  for (;;) {
    // real time: the sim waits for the wall clock (tools measure durations with time.time())
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count() * speed;
    // a blocking firmware routine (DC calibration, alignment: delay() advances the model at once) leaves the model
    // ahead of the wall clock; on the MCU the routine itself took that time, so the clock is re-based instead of
    // pausing the firmware (which then answered nothing for seconds)
    if (g_plant->time() - s0r > wall + 0.05) { w0 = std::chrono::steady_clock::now(); s0r = g_plant->time(); wall = 0; }
    if (g_plant->time() - s0r > wall) std::this_thread::sleep_for(std::chrono::microseconds(200));
    else step();
    if (sls >= 0) {
      if (scl < 0) { scl = accept(sls, nullptr, nullptr); if (scl >= 0) { fcntl(scl, F_SETFL, O_NONBLOCK); srx.clear(); } }
      else {
        char sb[4096];
        ssize_t n = recv(scl, sb, sizeof sb, 0);
        if (n == 0) { close(scl); scl = -1; }
        else if (n > 0) srx.append(sb, n);
        size_t k;
        while (scl >= 0 && (k = srx.find('\n')) != std::string::npos) {
          std::string r = g_vscope->handle(srx.substr(0, k), g_plant->time());
          srx.erase(0, k + 1);
          for (size_t sent = 0; sent < r.size();) {
            ssize_t m = send(scl, r.data() + sent, r.size() - sent, MSG_NOSIGNAL);
            if (m > 0) sent += m;
            else if (m < 0 && errno != EAGAIN) break;
          }
        }
      }
    }
    if (cl < 0) {
      cl = accept(ls, nullptr, nullptr);
      if (cl >= 0) { fcntl(cl, F_SETFL, O_NONBLOCK); rx.clear(); out_pos = SimSerial::out_log.size(); printf("# client connected\n"); fflush(stdout); }
      continue;
    }
    char buf[4096];
    ssize_t n = recv(cl, buf, sizeof buf, 0);
    if (n == 0) { close(cl); cl = -1; printf("# client disconnected\n"); fflush(stdout); continue; }
    if (n > 0) rx.append(buf, n);
    size_t k;
    while ((k = rx.find('\n')) != std::string::npos) {
      std::string l = rx.substr(0, k);
      rx.erase(0, k + 1);
      std::string r = handle(l, out_pos) + "\n";
      for (size_t sent = 0; sent < r.size();) {
        ssize_t m = send(cl, r.data() + sent, r.size() - sent, MSG_NOSIGNAL);
        if (m > 0) sent += m;
        else if (m < 0 && errno != EAGAIN) break;
      }
    }
  }
}

static void usage() {
  fputs("script lines (stdin or script=<file>):\n"
        "  <command>             firmware command (ME1, MC3, MT2, D0.6, V2, ...), sent to the serial input\n"
        "  @<seconds>            run the firmware for this sim time\n"
        "  ?                     state: dbg variables and true motor state\n"
        "  set <key>=<value>     change a model parameter while running (tl, offa, J, vbus, locked, ...)\n"
        "  turns <n>             motor disabled: as if the wheel had already turned <n> revolutions (large angles)\n"
        "  trace <file> <ms>     CSV of dbg + true state every <ms> (trace off: stop)\n"
        "  rec <file> <us>       true torque, id, iq, speed every <us> (4 float32 per row; rec off: stop)\n"
        "  # ...                 comment;   quit: stop\n", stdout);
}

int main(int argc, char** argv) {
  const char* script = nullptr;
  for (int i = 1; i < argc; i++) if (!strncmp(argv[i], "circuit=", 8) && atof(argv[i] + 8) != 0) {
#ifdef SIM_CIRCUIT
    for (auto& kv : Cfg{SIM_CIRCUIT}) cfg[kv.first] = kv.second;  // before the other arguments: they win
#else
    fprintf(stderr, "circuit=1: F103 board only\n"); return 2;
#endif
  }
  for (int i = 1; i < argc; i++) if (!strncmp(argv[i], "eddy=", 5) && atof(argv[i] + 5) != 0) {  // same order as circuit
#ifdef SIM_EDDY2
    const double n = atof(argv[i] + 5);
    if (n != 1 && n != 2) { fprintf(stderr, "eddy=1 or eddy=2\n"); return 2; }
    for (auto& kv : n == 2 ? Cfg{SIM_EDDY2} : Cfg{SIM_EDDY1}) cfg[kv.first] = kv.second;
#else
    fprintf(stderr, "eddy: boards with the 6427 wheel only (f103, esc1, phoque2-wheel)\n"); return 2;
#endif
  }
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "help") { usage(); return 0; }
    auto e = a.find('=');
    if (e == std::string::npos) { fprintf(stderr, "argument key=value expected: %s\n", argv[i]); return 2; }
    std::string k = a.substr(0, e);
    if (k == "script") { script = argv[i] + e + 1; continue; }
    if (!cfg.count(k)) { fprintf(stderr, "unknown key %s\n", k.c_str()); return 2; }
    cfg[k] = strtod(a.c_str() + e + 1, nullptr);
  }
  startFirmware();
  Plant& plant = *g_plant;

  if (cfg["serve"] > 0) return serve((int)cfg["serve"]);
  FILE* in = script ? fopen(script, "r") : stdin;
  if (!in) { perror(script); return 2; }
  char buf[512];
  while (fgets(buf, sizeof buf, in)) {
    std::string l = buf;
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) l.pop_back();
    size_t b = l.find_first_not_of(" \t");
    if (b == std::string::npos) continue;
    l = l.substr(b);
    if (l[0] == '#') continue;
    if (l == "quit" || l == "exit") break;
    if (l[0] == '@') { runFor(atof(l.c_str() + 1)); continue; }
    if (l == "?") { printState(); continue; }
    if (l.rfind("turns ", 0) == 0) {
#ifdef HALL_A_PIN
      bench_sim_add_turns(atol(l.c_str() + 6));
#else
      printf("# turns: hall builds only\n");
#endif
      continue;
    }
    if (l.rfind("set ", 0) == 0) {
      std::string kv = l.substr(4);
      auto e = kv.find('=');
      if (e == std::string::npos || !setPlant(kv.substr(0, e), atof(kv.c_str() + e + 1))) printf("# unknown: %s\n", l.c_str());
      continue;
    }
    if (l.rfind("rec ", 0) == 0) {
      recStop();
      char f[256]; double us = 0;
      if (sscanf(l.c_str(), "rec %255s %lf", f, &us) == 2 && us > 0) {
        plant.P.rec_dt = us * 1e-6;
        step(); plant.rec.clear();  // the model catches up from time 0 at the first step: dropped
        g_rec = fopen(f, "wb");
        if (!g_rec) { perror(f); plant.P.rec_dt = 0; }
      }
      continue;
    }
    if (l.rfind("trace", 0) == 0) {
      if (g_trace) { fclose(g_trace); g_trace = nullptr; }
      char f[256]; double ms = 1;
      if (sscanf(l.c_str(), "trace %255s %lf", f, &ms) >= 1 && strcmp(f, "off") != 0) {
        g_trace = fopen(f, "w");
        if (!g_trace) { perror(f); continue; }
        fputs("t,enabled,fault,ia,ib,ic,iq,id,uq,ud,angle,velocity,sensor_angle,hall,true_ia,true_ib,true_id,true_iq,true_w,true_angle,obs_angle,shaft_angle,target,vbus\n", g_trace);
        g_trace_dt = ms * 1e-3; g_trace_next = plant.time();
      }
      continue;
    }
    // firmware command: through the serial input, processed by the next loop(s)
    if (cfg["echo"] != 0) printf("[%9.4f] > %s\n", plant.time(), l.c_str());
    for (char c : l) SimSerial::in.push_back(c);
    SimSerial::in.push_back('\n');
    do step(); while (!SimSerial::in.empty());
  }
  if (g_trace) fclose(g_trace);
  recStop();
  return 0;
}

