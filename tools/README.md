# Tools index

One line per tool. Check here before doing a multi-step procedure by hand; add a line when you add a tool.
⚡ = the motor moves or is energized: only with the owner present (CLAUDE.md safety rules).

## Board access (no motor)
- `bench_cmd.py`: send bench commands, print the replies (serial on ESC1, RTT on GD32).
- `board_mem.py`: read the bench variables from memory with pyOCD, without stopping the firmware. Several probes connected: set `BENCH_PROBE=<ST-Link serial>` (otherwise pyOCD asks on stdin, EOFError from Claude).
- `live.py`: live reading of the dbg structure to CSV.
- `pc_sample.py`: statistical profiler (DWT_PCSR samples, share per function), CPU not stopped.
- `catch_halt.py`: recovery when a firmware disabled SWD (attach and halt as soon as it answers).
- `gd32_drv_regs.py`: GD32F130 TIMER0/GPIO registers set by the driver, to compare two firmwares.
- `phoque_hall_map.py`: Phoque2 (env phoque2, `H1`): hall edges against the SC60228 encoder, can turned by hand; pole pairs, hall/encoder offset, edge errors, hysteresis (#124). `--selftest` on a PC.
- `speech.py`: spoken step announcements for multi-step bench runs (CLAUDE.md safety rules). Natural French voice (Kokoro) for the sentences given to `speak.prepare()`, once `python tools/speech.py --install` has been run, Windows voice otherwise; `python tools/speech.py "texte"` to try it.
- `example_swd.py`: GD32 split example (env gd32_example_split) over SWD: init results.
- `zero_count.py`: F103 mainboard, current reads that are exactly 0 per calibration, and cycles of getABCurrents before / after; --on-code moves the offsets onto an ADC code, outputs off (env zerocount_f103).
- `fixcheck.py`: known SimpleFOC bugs checked on the microcontroller without power or motor (src/fixcheck, envs fixcheck_*): text left in RAM (SWD) or on the ESC1 serial port.
- `pa0_check.py`: F103, env pa0check_f103, no peripheral: does the library return the ADC channel of PA0?
- `fixcheck.py --end END --wait 3300` reads fixcheck2_* (src/fixcheck2: the other known bugs, 36 min of real wait at the end); `--end TOTAL` for the first part and for `_pins`.
- `fixcheck_batch.py run`: flashes several fixcheck firmwares in turn on one board (USB only, no motor) and keeps their texts; `table`: cycles of each function, library with fixes against dev (fixcheck3_*, src/fixcheck3).
- `fixcheck.py --elf` also reads serialcost_* (src/serialcost: cost of the Arduino serial port on F103, bytes made inside the chip, no wire).
- `dacloop.py`: ESC1 on USB with a simulated motor, no real one (envs dacloop_*): zero, gain and instant of the current sample, then closed loop. Also runs `focparts_esc1` (time of each step of loopFOC). And adcusb_* (src/adcusb: low-side current sense on TIM2, a DAC as the sensor). And adcraw_esc1 (src/adcraw: timer and ADC of the chip alone, no library; adcraw_f103 is read with fixcheck.py --elf).
  Envs dacloop_esc1_times* (_cordic*: sine by the CORDIC): time of loopFOC and move apart, with and without the observer (`--timeout 240`).
- `fastmath_read.py`: F103, env fastmath_f103, no peripheral: cost of each part of loopFOC, of lighter variants (table, polynomial, float bits, integers) and of whole lighter loops, difference with dev in timer ticks.
- `eferucost_read.py`: F103, envs eferucost_*, no peripheral: time of the EFeru hoverboard firmware's motor controller (one motor, both), replaying moments of simulated runs written by `eferu_traces.py` (PC, needs the Arduino-FOC-sim harness).
- `loopcost.py`: F103, envs loopcost_*, no peripheral: time of loopFOC / move of several versions of SimpleFOC (real library classes, registers replaced by RAM), and their compare values against the first version.
- `dtcost_read.py`: F103 / ESC1, envs dtcost_*: time of setPhaseVoltage() with the dead-time compensation off and on, linear ramp against U * i / (|i| + a). No peripheral.
- `pwmcost.py`: F103 / ESC1, envs pwmcost_*: time from the phase voltages to the compare registers (register pointers, period kept, integers) against the library. No pin on the timer.
- `pr_rules.py`: automatic part of the review rules of a SimpleFOC change (Candas1/simplefoc-work#152), git only: commits, conflicts, spaces, constants without `f`, same line left elsewhere. `--own` for our branches.
- `git_prune.py`: removes the bench computer's worktrees and local branches whose work is all on origin/main (clean, unchanged for 12 h; never main, bench/*, backup/*). `--dry-run` to only list. Run at the start of each session (CLAUDE.md).

## Equivalence ("same behaviour" checks)
- `equiv_read.py`: results of the on-target equivalence firmwares (envs `equiv_*`).
- `equiv_audit_read.py`: on-target audit of dev functions (env equiv_audit_dev_f103).
- `equiv_foc_compare.py`: loopFOC scenario traces dev vs PR, bit for bit.
- On a PC: `normalize_equiv.py`, `pid_equiv.py`, `pid_isset_equiv.py` (all 2^32 floats), `setpwm_equiv.py`.

## Simulation (no board)
- `test_native/benchsim`: virtual bench, the real SimpleFOC sources against a model of the GD32 board fitted to the
  bench log, halls included (`./build.sh <lib> <drivers>`, `./benchsim compare`). See its README.
- `test_native/motorid/library/check.py <motors|six|faults|stepper|random|copies>`: automatic check of MotorCharacteriser on the simulated board (about 30 to 90 s a part), run by the workflow motor-measurement on every change. `own_motors.py`, next to it: the motors and sensors on the shelf, stepper included (`--hybrid`: on a three phase driver; `--random first,last`: random steppers). `one_object_faults.py --stepper bridges|hybrid`: faults on a NEMA17.
- `motorid_cost_read.py`: env motorid_cost_f103, time of src/motorid on the F103, calculation only (no motor, no peripheral).
- `bus_current_read.py`: env bus_current_f103, zero, noise and drift of the F103 bus current inputs at rest (USB only, reads only).
- `hallchar_cost_read.py`: envs hallchar_cost_f103 (calculation only), hallchar_lib_f103, hallchar_fast_f103, hallchar_raw_f103 (real classes, library / lighter / no float): time of the experimental library class HallMotorCharacteriser. No motor, no pin.
- `test_native/motorid`: src/motorid (the board measures R, L, flux and dead time by itself, Candas1/simplefoc-work#139) on the motor model: `sh build.sh && ./bench`; `./bench <dir>` then `terms.py <dir>/*.txt` looks for one dead time per phase. `./inputs`: inputs missing or constants already known; `./faults`: motor or board with a fault; `./motors`: 199 random motors (docs/motorid.md). `./legs`: src/motorid/leg_id, current sensor gains, resistance and switching loss of each leg against the others, one phase open. `./angles`, `./cogging`, `./pulses`: angle sensor error, cogging, saturation and reading delay. `test_native/benchfw/autotune.py`: calculated gains against the bench ones.
- `test_native/focsystem/run.py --lib <lib> [--boards]`: 24 start-up mistakes of a SimpleFOC program, with the plain library and with one object that starts everything on top of it (src/focsystem, Candas1/simplefoc-work#147); `--boards --setups esc1`: with the object of the B-G431B-ESC1. About 20 s.
- `test_native/proofs`: small calculation functions proved for every possible input with CBMC (tables, overflows, NaN), no motor model: `python3 run.py --lib <lib>`. See its README. Runs on GitHub (`proofs.yml`).
- `test_native/benchfw/hall_angle.py`: angle and velocity between the hall edges (mechanical observer, flux observer corrected by the halls) against what exists and against the exact values: speed ripple, load step, start, reversal; also the drivers library class HallFusionSensor (Candas1/simplefoc-work#153).
- `test_native/predictive`: predictive (deadbeat) current control against the current PI, wheel 6427 and 5065: current step, wrong R / L, noise, loop not locked to the PWM, load step. See its README.
- `test_native/nan56`: #56 reproduction, `_atan2(0,0)` NaN through LinearHall / MXLEMMING in the motor loop, with the proposed fixes.
- `test_native/benchfw`: the bench firmware itself (src/main.cpp + lib/testbench + SimpleFOC, all boards on Serial) built for the PC on the
  same board model, GD32F130 split board or B-G431B-ESC1 (`./build.sh <lib> <drivers> esc1`): commands from a script, or `./simfw serve=5555` + `BENCH_SIM=127.0.0.1:5555` to run the tools
  that use `BoardMemory`/`RttPort` (bench_cmd.py, ol_run.py, ...) against it. Built and smoke-tested in the cloud on every push (`.github/workflows/virtual-bench.yml`). See its README. The web page moved to [Arduino-FOC-websim](https://github.com/candas-agent/Arduino-FOC-websim).

## Measurements ⚡
- `perf_run.py` ⚡: loop cost of a change while running (XP profile, DWT cycles).
- `loop_time.py` ⚡: loop time in open loop on the GD32 board.
- `dbg_tear.py`: passive (no command): share of dbg reads that overlap a firmware update (seq_head / seq_tail, dbg v7),
  loops per read and the loop period from the update counter. Tools read v6 firmwares too (no tear check).
- `charac_run.py` ⚡: characterisation over RTT, no flashing (bench firmware with `XJ`): dead time + R (D, DT; XO
  first, static vector up to 2 A), flux / KV / zero (MSE) from coasts at iq 0 with id +-1 A, friction (tc, B), inertia
  (J, free coasts), breakaway; ESC1 (no halls, `--port COM<n>`): `openloop`, KV / L / tc / B from a current vector
  turning at imposed speeds. Within 3 % on the virtual bench (B ~10 %). Closed loop runs max 1.5 A (--imax, refused
  above 2 A), lowers MLC during the run, restores D, DT, zero, MLC and the velocity PI at the end unless --apply. Try it first on `simfw serve=5555` with `BENCH_SIM=127.0.0.1:5555`.
  openloop saves its raw reads to `<out>_ol.npz`; `--ol-L <H>` fixes L (LCR value) instead of fitting it.
- `ol_scope.py` ⚡: open loop points (as charac_run openloop) with the scope on the three phases: fundamental of the
  applied line voltages vs the commanded |u| and |u - dead-time loss| (#93). Virtual bench: within 0.2 % (`--no-cal`).
- `ol_refit.py`: offline refit of a saved openloop run (`<out>_ol.npz`), L and / or the read delay fixed (#93). No board.
- `ol_run.py` ⚡: short open loop run with live current monitoring and software cut.
- `static_vector.py` ⚡: static voltage vector on phase A (angle open loop), plateaus at given firmware ia, to check the current sense gain against a meter in series.
- `common_tests.py` ⚡: the same tests on the board and on the virtual bench with the same criteria (`common_tests.yaml`: speed step,
  current limit, stop), `--compare` for two result files. Hall boards; on the board only with `--go` after the owner's go (#135).
  Phoque2 (USB, encoder): `--file tools/common_tests_phoque2.yaml --vbus <V>`, link in `common_tests_usb.py`.
- `motor_session.py` ⚡: the motor measured by MotorCharacteriser (#139), one go for all (docs/motor-session.md). ESC1 and wheel 6427 (env esc1_motorsession): also the old
  measurement of the library, then with Halls slow turns and a speed step. Phoque2 and 5065 (env phoque2_motorsession): without, then with the encoder. Without `--go`: no
  motor, prints the go question. `--boot`: Phoque2 to its USB loader.
- `campaign.py` ⚡: open loop campaign over modes / speeds / compensation values.
- `lowspeed_campaign.py` ⚡: low speed comparison (velocity estimates, position ramp, dead-time A/B).
- `sensorless_steps.py` ⚡: sensorless floor, descending speed steps spoken by the PC, observer velocity logged over SWD (#110).
- `r3_steps.py` ⚡ (DC current, ESC1 `esc1_r3`): XW 3-point resistance sequence, one voltage per step from ME0, each step spoken with the simulator prediction, replies saved to --log (#110).
- `xu_steps.py` ⚡ (DC plateau + square, ESC1 `esc1_zigzag`): XU zigzag inductance sequence (plateau at a current / the current limit / a voltage, half-period), each step spoken with the simulator Ld / Lq, stops on the XU current trip, replies saved to --log (#110).
- `coast_down.py` ⚡: coast-down after ME0 (board-time hall edges) -> tc/J, B/J; J with `--tc`, #68.
- `rigol_visa.py`: Rigol DS1104Z over VXI-11 (same interface as bemf_capture.Scope), for unattended runs: settings checked, invalid memory depths refused, reconnect on a timeout (port 5555 stays stuck until a power cycle, pitfalls.md). #90.
- `adc_sync.py` ⚡ (with --cmds): board current readings vs the AMC1301 module at the same instants, env `dt_f103_6427_cal_sync` (PB11 pulse at each reading on CH4, x10 probe), board / module sd, fit and residual per phase. With `dt_f103_6427_cal_vref`: VREFINT (rank 3) sd, correlation and ratiometric sd; `--no-scope` = board readings only. #64 #90 #106.
- `adc_burst.py`: F103 averaging test, env `dt_f103_6427_cal_burst`, motor disabled only: 600 consecutive injected conversions (every PWM period) read over SWD, sd of single readings vs means of N (ratio to sd/sqrt(N)). #106.
- `adc_pin_sync.py` ⚡ (with --cmds): F103 current-amp outputs probed at the ADC pins (CH1 PC5 / CH2 PC4, x1, ground U6 pin 4) at the board sampling instants (PB11 on CH4, envs `_cal_sync` / `_cal_vref`): board raw vs pin sd in LSB, correlation, fit, and the pin folded around each sampling instant (mean / sd vs time, PNG); `--ch3 phase` adds the phase B wire, `--pins A` / `B` probes one output only (other channel off), `--coup AC` when the DC level is out of the offset range. #106.
- `phoque_follow.py` ⚡: lowest current at which the Phoque2 bell follows the field (static vectors U, V, U per current, encoder step).
- `phoque/`: Phoque2 serial scripts as run on 21-22/12 (#124, COM7; results and commands in docs/test-log.md). ⚡: `align.py` (`EA`) and `deadtime.py` (`DC2`), both blocking: the overcurrent cut does not run; `openloop_turn.py` (one turn, pole pairs), `rotate.py`, `rotate_cmp.py` (with / without compensation, speed ripple per turn), `rotate_pi.py` (3 velocity PI settings), `kv_run.py` (KV from Vq / Iq per speed plateau). `session.py` ⚡: the whole session as ONE named sequence (one go): status, divider calibration (`EC`, phases energised at equal duty, no current), stored zero (`EZ`), dead time (`DC2`, blocking) and dead time from the dividers (static vectors + `EW`/`EU`), rotation, KV, inertia / friction (`EJ` torque step + coast, board log `EL`/`ED` over USB), velocity PI from J, check; `--steps bemf` (motor off): KV from the back-EMF dividers, bell turned with a drill. `--steps full`: first the designer's current sense (firmwares `phoque2_designer` / `_smp24`, flashed by the tool through `EB` + `dfu_cycle.py ... quiet`), then the bench firmware and the list above. Voltages computed before the go from `motor2.json` (`--plan-only` prints them and the go question); a step short of voltage raises it with `EM` / `L` by `--ustep` up to `--umax`. `cogging` step (iq vs angle one turn each way, profile CSV for the simulator); `--drill` appends `bemf`; `--kokoro` for the Kokoro voice (default Windows; `--prepare-voice` before the go then). `--mock`: rehearsal on a simulated board (`mock_board.py`, `MOCK_LACK=foc|align` tests the safety net). Needs the 22/12 firmware. No motor command: `drv_ok.py`, `ei_rest.py`, `hand_turn.py`, `scope_check.py`, `dfu_cycle.py` (flash by `EB`).
- ⚡ `phoque/wheel_halls.py <out>`: Phoque2 with the hoverboard wheel and its halls (env `phoque2_wheel`): finds the hall wiring, then runs at ±2 and ±5 rad/s; is the 2x electrical speed ripple of the F103 board there on another board? `--go` after the typed go, `--sim` rehearsal on the PC firmware, `--read` analysis only.
- `phoque/session_check.py <log>`: no board access; is a Phoque2 session complete and readable (files, samples, holes), dead time from its three methods, values against the reference ones. Run it before the owner leaves the bench.
  `kv_scope.py <ch> <name> <probe 1|10>`: KV on the scope, motor unplugged and turned by a drill (voice, 3 captures, `bemf_coast.py`); nothing sent to the board.
- `amc_scope.py`: AMC1301 current module on CH1-3 (x1): `--setup` 0.41 V/div = 1 A/div centred on the zero, `--zero` zero levels, `--spectrum` noise lines, `--log S --csv` channel means during static_vector.py plateaus. Scope only. #90.
- `bemf_capture.py`: back-EMF of the motor turned by hand (phases unplugged), Rigol DS1104Z over LAN (SCPI port 5555), CH1/CH2 to CSV; `--auto` for a DC scale check. Scope only, nothing sent to the board.
- `bemf_coast.py` ⚡: KV from the back-EMF of a free coast after ME0 (Rigol armed before, trigger forced after the coast: the whole coast from its start), per line AC / BC / AB, h5 / h7, hall speed cross-check; `--csv` analyses saved captures (also `bemf_capture.py` ones); scope gain / offset from `rigol_cal.json`. Virtual bench: `simfw_* serve=5555 scpi=5556` (virtual scope). #81.
- `trace_run.py` ⚡: time trace of one velocity run (for `plot_trace.py`); `--sensor "ST1;SV5"` picks the sensor (default ST0); `--after "XJ0.5"`: commands after ME1 (d axis current target).
- `reenable_test.py` ⚡: current filters after a pause / re-enable.
- `ff_test.py` ⚡: voltage feed-forward modes (XK), velocity steps.
- `zero_torque.py` ⚡: zero torque test (wheel turned by hand).
- `hall_calib.py` ⚡: hall edge calibration (rotor dragged slowly).
- `offset_trim.py` ⚡ (0 V) / `offset_ripple.py` ⚡: current sense offsets.
- `adc_noise.py` ⚡ (0 V): F103 current noise and offset per ADC clock / injected sample time (bench command `XN`), #67 step 4.
- `offset_drift.py` (⚡ 0 V with `--mode zero/both`): offset drift after a cold start, reads only (no XO).
- `zero_trace.py`: current sense zero over the 12 s after the start-up calibration (build `dt_f103_6427_cal_zerotrace`, motor never enabled; XZR reset), with or without probe activity (#84).
- `recal_test.py` ⚡ (0 V): replays the start-up offset calibration later (bench command `XZ`, motor disabled) and reads the 0 V error before / after: start-up moment or method; `--reset`: XZ right after a reset, ADC self-calibration replay (XZ1) (#84); `--startup N --xz-only [--port COM8]`: start-up error from the XZ shift only, motor never enabled (board without power, ESC1 on USB, #94). `--samples` (envs `dt_f103_6427_cal_cs`, `esc1_cs`): saves the 2000 raw readings of each calibration (start-up and XZ).
- `adc_smp_test.py` (ESC1, motor never enabled): ADC sample time of all channels written through the probe (no reflash), XZ captures A-B-A as found / `--smp` / as found, for calib_samples.py (#84).
- `calib_samples.py`: analysis of `recal_test.py --samples`: per calibration mean, reading sd, outliers, drift over the 2 s, lag-1 correlation; spread of the means vs noise alone (#84).
- `zero_long.py` (ESC1 `esc1_cs`, motor never enabled, main supply off): XZ back to back for N minutes, the 2000 raw readings of each (1 ms apart, ~95 % of the time covered), format of `recal_test.py --samples`; `zero_long_plot.py`: trace of the 100 ms / 1 s means, histogram (discrete levels?), Allan deviation (#84).
- `xa_learn.py` ⚡: running offset learning XA source 1 (SV5) at 2 rad/s in runs under the 30 s timeout, shift per run, iq sd turning vs 0 V (`--zero`), #67 step 5.
- `sampling_sweep.py` ⚡: GD32 driver sampling point sweep.
- `trap_test.py` ⚡: trapezoidal 120 modulation check (GD32).
- `bug_repro.py` ⚡: reproduces the dev bugs of docs/equiv-tests.md (F103).
- GD32 PhaseState: `phase_state.py` ⚡ (0 V), `phase_hilo.py` (phase states written in firmware), `phase_brake.py` ⚡ (under power).
- `idle_states.py`: F103 6PWM idle states (PHASE_OFF / HI / ON, MOE=0 over SWD), main supply off, #60.
- `break_check.py`: F103 TIM1 hardware break (enable, software and PB12 break, rearm), main supply off, #66.
- `sketch_break_test.py`: same checks on the Split_Hoverboard_SimpleFOC sketch (issue-66-break, RTT command b), #66.
- `ab_run.py`: flashes several ELFs in turn (F103), runs the same tool on each, diffs the chosen lines (dev vs branch).

## Analysis (PC only)
- `testlog.py N [N…]`: test-log entries citing simplefoc-work#N (`--list`, `--since`, `--branches` for entries not
  merged into main); `--check`: entries not reported in the issue body (body must cite `test-log <sha>`). Run it
  before a proposal and at the end of a bench session.
- `plot_trace.py`, `plot_ab.py`: figures from recordings.
- `compare_currents.py`, `fold_compare.py`: phase current waveform comparisons.
- `hall_bemf.py`: hall edge positions against the true electrical angle from `bemf_coast.py` free coasts (back-EMF zero crossings + board-time edges, clock offset fitted, line offsets removed), per direction, spacing harmonics, #77.
- `edge_spacing.py`: hall edge errors and speed / iq per wheel position from a `trace_run.py` recording (board-time edges), #68.
- `ripple_stats.py`: running ripple of `trace_run.py` captures (board or model): part locked to the electrical angle, velocity spectrum bands, edge interval per sector, #68.
- `stall_map.py`, `stall_sectors.py`: low speed stalls from the `lowspeed_campaign.py --edges` log.
- `wheel_polar.py`: polar map over one wheel turn (speed per 4° hall sector, stalls, median iq, fold on one electrical
  period) from `lowspeed_campaign.py --edges` logs and `trace_run.py` traces; groups = files of one power-up.

## Pin scan (unknown boards, simplefoc-work #39)
- `pin_scan.py` (supply disconnected, 3.3 V only), `scope_pin.py` (Rigol frequency → MCU pin).

## ADC settings (simplefoc-work #64, #67)
- `adc_sweep_swd.py`: injected ADC noise vs ADC clock and sample time, over SWD only (registers restored).
- `nan56_read.py`: #56, _atan2 fixes (cycles, vs dev) and NaN angle -> duty cycles on the F103, no peripheral (env nan56_f103).
- `lib/testbench/src/clock_f103_adc.c`: F103 64 MHz clock with the ADC at /6 (10.7 MHz) in every bench build (#64); `-D BENCH_F103_ADC_RESET` keeps the 32 MHz of the variant.
- `phase_sw61.py`: #61 / #62, 6PWM pin levels and timer registers after init and per PhaseState (src/phasecheck, envs sw61_* / init62_*), 3.3 V only.
