# FOC test bench - instructions for Claude

@~/.claude/simplefoc-conventions.md

Bench firmware and tools to measure SimpleFOC changes on hoverboard boards (see README.md). This repository holds
code, tools and measurements only; topics live in simplefoc-work issues. Traps of the tools and boards:
docs/pitfalls.md. Tools index: tools/README.md (check it before a multi-step procedure).

## Safety rules
- Never start/enable the motor without the user's explicit confirmation in the current session, and only when the
  user says they are next to the bench. Flashing does not need a confirmation, with the main supply on or off (owner's
  decision 2026-12-16: flashed under bus voltage many times, never an issue): before each flash, check that the motor
  is disabled (`dbg.enabled` 0, `ME0` first) and not turning; never flash during a ⚡ tool run. The ELF given to the
  tools must be the flashed one (`dbg.magic` 0: wrong ELF or not running, not a reading). Never enable the motor or run
  a ⚡ tool in the user's absence.
- Every bench session starts by flashing each board it uses with the firmware of that session, even if the notes say it
  is already there (owner's rule 2026-12-23): between sessions a board can keep a test firmware without a motor console
  (e.g. armbits_*). Then check `dbg.magic` or the start-up text before the first measurement.
- One go line can cover a whole named test sequence (owner's decision 2026-12-22): the go names the sequence and its
  limits; each step starts only if the previous one succeeded, and the sequence stops with the motor disabled on any
  failed step or protection (overcurrent, speed, temperature, driver fault, heartbeat). Anything outside the named
  sequence (new step, new limits, rewiring, reflash, rerun) needs a new go. Steps the overcurrent cut cannot stop
  (alignment, dead-time calibration, `XM`) must be named in the go question.
- Session voltages are computed before the go, not found by trial (owner's decision 2026-12-22): from the measured
  motor and board values (LCR R, measured flux, measured dead time and static vectors; not the library's
  characterisation outputs, #110), shown in the go question with the current limit and cut. If a step still fails for
  lack of voltage, the tool raises it by small steps through a run-time command (no reflash) up to a maximum named in
  the go question, and stops if that is not enough or on any protection. A voltage that no current loop or cut
  protects (alignment, static vectors) never goes above the one giving the current limit.
- Never raise ALIGN_VOLTAGE, OPENLOOP_VOLTAGE, FOC_VOLTAGE_LIMIT or CURRENT_LIMIT without asking: phase resistance
  ~0.17 Ohm, 1 V is ~6 A.
- Keep the safety features (run timeout, overcurrent cut, heartbeat) enabled; never weaken them without asking.
- The firmware starts with the motor disabled; `ME0` after each test (in open loop the current flows at target 0).
  On an error or unexpected behaviour: `ME0` before investigating.
- Multi-step bench runs (speed steps, multimeter points, plateaus...): the bench computer announces each step
  aloud through its speaker (`tools/speech.py`, as in sensorless_steps.py), so the person at the bench knows which
  step is running without looking at the screen. New tools use it, with a `--no-voice` option.
- Speak to the person at the bench the same way for everything they must do or know while away from the screen (owner's
  request 2026-12-21): what to wire or read on a meter, "ready, your go is needed", results of a step, errors and
  stops, end of the session. Short French sentences, plain words, no command names; the same text is also written in
  the thread. From a session: `python tools/speech.py "texte"`; with Kokoro a new sentence takes about 20 s on the bench laptop,
  then it is kept, so never as a live alarm. The Windows voice is the default (owner's decision 2026-12-22: Kokoro set
  aside, nothing deleted, when to use it decided later); `BENCH_VOICE=kokoro` brings Kokoro back, and then tools call
  `speak.prepare([...])` with ALL their sentences before the motor starts. The voice never replaces the go: it is still typed by the owner after the question.
- Calibration (`DC<amps>`) keeps a DC current for seconds: max 2 A unless the user says otherwise. `XM`
  (characteriseMotor) is blocking, the overcurrent cut does not run: ask first.
- What moves the motor: `ME1`, `DC`, `SA`, `V<rad/s>`, `pio test -f test_motor`, and the tools campaign.py,
  ol_run.py, zero_torque.py, hall_calib.py, lowspeed_campaign.py, perf_run.py, common_tests.py, reenable_test.py, trace_run.py,
  bug_repro.py, ff_test.py, trap_test.py, xa_learn.py, adc_noise.py, static_vector.py, phoque_follow.py, phoque/wheel_halls.py, coast_down.py, bemf_coast.py, recal_test.py, sensorless_steps.py, r3_steps.py, xu_steps.py, motor_session.py --go, the ⚡ scripts of tools/phoque/ (session.py, align.py, deadtime.py...), Phoque2 `EA`, `EJ`, phoque2_designer `U`/`V`/`W`, adc_sync.py with --cmds (bench_cmd.py with those commands). `test_static` flashes the board.

## Measuring instruments
- **Rigol DS1104Z** (LAN 169.254.58.x, SCPI 5555; the address changes after a power cycle): it reads up to ~1 % low.
  Its measured gain / zero per channel and V/div are in `tools/rigol_cal.json` (2 and 5 V/div, 16/12, #81). Any tool
  that turns scope voltages into a result applies it (bemf_coast.py does); a V/div missing from the file means an
  uncorrected result: say so, or calibrate it first (lab supply + multimeter on the same point, then tips on their
  ground clips). Redo after a Self-Cal or a probe change. Traps: docs/pitfalls.md (Rigol).
- All calibrations (scope, board Vbus / current readings, reference motor values): docs/calibrations.md; add a
  line there when one is redone.

## Boards
- **GD32F130 split board** (envs `gd32f130`, `gd32*`): 26 V, no ideal diode (energy goes back to the supply: low
  speeds), bus voltage read at start-up only, RTT only (`--port rtt --env gd32f130`), R_ds_on current sense. Driver
  from Candas1 `dev-gd32`. DEAD_ZONE 0.01335 = 60 cycles (0.83 us). Flash with OpenOCD (pitfalls.md).
- **Gen 1 hoverboard mainboard** (STM32F103RC / GD32F103RC, envs `*_f103`): plain SimpleFOC (`BENCH_NO_DEADTIME`),
  right motor, RTT, power button bridged. `ALIGN_VOLTAGE` 0.8 V (~1.5 A). 64 MHz.
- **B-G431B-ESC1** (env `esc1`): 12 V, serial 115200 through the ST-Link, `pio test` suites.
  Flash at 4 wait states since 2026-12-26 (`lib/testbench/src/clock_g431_esc1.c`; the core variant has 8): loop times
  measured before are longer, compare with `-D BENCH_ESC1_FLASH_8WS`. Not in the envs without lib/testbench (armbits_*, dacloop_*).
- **Phoque2** (env `phoque2`, STM32G431CB + DRV8323RS): 5065 outrunner on the printed mount (PR #1), on-board SC60228
  encoder, USB-C serial, Moddingear core/library forks. Status and next steps: docs/phoque2.md. Phase resistance of a
  few tens of mΩ: never copy the limits of the Moddingear example.

## Workflow
- Build in the cloud: push first, then from Bash
  `gh workflow run build.yml --repo candas-agent/foc-testbench -f envs='["perf_dev_f103","<env>"]'`,
  `gh run watch <id> --exit-status`, `gh run download <id> -D .pio/cloud/<id>`; give the tools `--elf`.
  F103: `.venv/Scripts/pyocd.exe flash -t stm32f103rc <elf>`. Only envs whose libraries are pushed.
- Pin every library to the exact commit measured. Bench-only library fixes not yet in `dev` (e.g. #94 calibrateOffsets)
  go on a `bench/<feature>` branch = the PR branch + the fix commits; update it by merging the PR branch in, never by
  rebasing (old pins must stay reachable). PR branches stay clean. Envs made for one PR can be removed once it is merged: the test
  log keeps the commits.
- "Same behaviour" claims: on-target test against dev (docs/equiv-tests.md), the dev build on both sides must give
  100 % identical results. `equiv_pwm_*` firmwares: main supply off only.
- `XR1` (plain SimpleFOC) for bug reproduction, always `XR0` after.
- The dbg / Sample layouts are mirrored in tools/board_mem.py: update both together and bump DBG_MAGIC.
- Branch cleanup is automatic, never ask about it (owner's decision 2026-12-22): GitHub deletes a PR branch when its PR
  is merged (setting "Automatically delete head branches"); on the bench computer, run `python tools/git_prune.py` at
  the start of each session. It removes only clean worktrees and local branches whose commits are all on origin/main
  and that did not change for 12 h; never main, bench/*, backup/*, unmerged work or untracked files. foc-testbench only:
  Arduino-FOC / drivers branches can be pinned by envs, their cleanup still needs the owner's OK.
- Record every result in docs/test-log.md (date, env, commits, numbers) and commit after each experiment. Older months
  are in docs/test-log/YYYY-MM.md; at the start of a month, move the previous month there.
