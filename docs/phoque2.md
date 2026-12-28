# Phoque2 on the 5065 bench mount

## Status and handoff (2026-12-06)

Work spread over two branches:
- **Mechanics**: PR [candas-agent/foc-testbench#1](https://github.com/candas-agent/foc-testbench/pull/1), branch
  `mechanics/bench-5065-phoque`, folder `mechanics/bench_5065_phoque/` (OpenSCAD model, STL, README with the
  measurements, screws, materials, Phoque / Power Shield notes, 6354 variant notes). Not merged.
- **Firmware**: branch `claude/great-brahmagupta-p7zr9b` (this file, env `phoque2`, `boards/PHOQUE2.json`,
  `src/phoque2/main.cpp`). No PR yet.

Where things are:
- Printed: the owner was printing `plaque_arriere` (PLA) on 2026-12-06; `porte_aimant` to print in PETG, `cadre` in
  PLA. Nothing assembled or measured yet. Magnet glued with **epoxy** (cyanoacrylate sticks badly to PETG).
- Firmware step 1 builds (cloud runs 47678438174, 47678763147), **never run on the board**. Not flashed.
- Hall sensors: no connector yet (motor connector is not JST-ZH): encoder and sensorless first.
- Power Shield ([Moddingear/Phoque-PowerShield](https://github.com/Moddingear/Phoque-PowerShield)) to be stacked
  with 4 mm M3 male-female brass standoffs (mechanics README).

Decisions taken with the owner:
- Board: Phoque2 (same MCU as the ESC1, own SPI for the SC60228, separate J5 hall/ABZ input). Phoque3 has no
  Arduino/SimpleFOC support; Phoque1 shares the SC60228 pins with its ABZ input.
- Screws: countersunk M3 only on the magnet holder (head measured 5.5-6 mm, 8 mm long with head), cylinder head
  everywhere else; brass inserts in the posts and the arm ends, set flush or slightly proud (metal clamping loop in
  the power path).
- Mount split in two parts (frame + rear plate) to print without support.
- Pole pairs: unknown (12N14P -> 7 assumed). Can be measured with the halls by hand (sector changes per turn / 6) or
  from SimpleFOC's PP check at initFOC.

Open measurements: 5065 front hub diameter, orientation of the hole patterns (`bolt_angle`, `rotor_bolt_ang`), depth
of the M3 holes of the 5065 can (hand test: count turns, 0.5 mm per turn, 3.7 mm = ~7.5 turns), M4 screw length of
the 5065 front, phase resistance of both motors, magnet holder fit on the Ø14 boss (adjust `boss_d + 0.3`).

Next steps, in order (safety rules of CLAUDE.md apply: owner at the bench, motor disabled at start, limits asked):
1. Flash step 1, magnet check (below): continuity, noise at 1.5 mm and 2.0 mm (one `cale` per post), error flags.
2. Measure the phase resistance (multimeter 4-wire or a low DC current), then closed loop on the SC60228 with an
   alignment voltage giving ≤ 2 A; add run timeout, overcurrent cut, heartbeat, nFAULT (PC15), temperature, like
   lib/testbench. Eccentricity: angle error vs time at constant open-loop speed (once-per-turn component).
   SimpleFOC drivers `CalibratedSensor` can measure/compensate it.
3. Sensorless (MXLEMMING observer, in the drivers fork) in parallel, compared with the SC60228.
4. Brake with the Power Shield (`phoque_brake`), threshold above the max supply voltage.
5. 6354 variant of the mount (all measurements in the mechanics README).

Environment notes for the next session (Claude's cloud container):
- PlatformIO registry and GitHub artifact storage were blocked by the network policy: build with the GitHub
  workflow; the owner downloads the artifact (`gh run download <id> -n phoque2`). robonomicon.eu was blocked too
  (the owner declined to allow it): the manuals were shared as PDF uploads, their content is summarised here and in
  the mechanics README.
- OpenSCAD: `apt-get install -y openscad xvfb`, PNG renders with `xvfb-run -a openscad --render ...`.

## Bench firmware (env phoque2_bench, #124)
The ESC1 bench firmware (src/main.cpp + lib/testbench, same STM32G431) with `include/board_phoque2.h` and
`lib/testbench/src/board_phoque2.cpp`: DRV8323RS set over SPI1 before the PWM (CSA gain 40, gate drive of the
Moddingear example, CSA calibration), halls on J5 as the motor sensor (SmoothingSensor, SA to align), SC60228 read every
loop as the reference (`enc_pos`, `enc_t_us`; each hall edge also stores the last encoder sample: `hall_edge_enc_t`,
`hall_edge_enc_pos`), nFAULT low = motor disabled. `E`: encoder + DRV8323 status, `E0`/`E1`: encoder read off/on.
USB-C serial for the commands, dbg over SWD as on the other boards. Core 2.12 generic G431CB variant (HSI + PLL,
USB on HSI48): the Phoque2 variant exists only in core 3.1.0, which SimpleFOC dev does not support yet.
Motor limits are provisional (R 0.012 estimated): ALIGN/OPENLOOP 0.03 V, FOC limit 0.6 V, 2 A, cut 4 A, 10 rad/s.
To check first on the board: USB enumerates, DRV status clean (`E`), current sign with a static vector and the
AMC1301 module, Vbus vs multimeter.

## Hoverboard wheel 6427 on this board (env phoque2_wheel, not run on the board yet)

Question: is the speed ripple at 2x the electrical frequency of the F103 board (0.038 rad/s at +-2 rad/s, model
0.024-0.032) in the motor and its halls, or in that board? Same wheel, halls and velocity loop here.

- Phases as on the F103 board: yellow = U, blue = V, green = W. Halls on J5: yellow = A (PA6), blue = B (PA4), green = Z
  (PB3). Another order is found by the tool, the result keeps its meaning (sizes, not phases).
- **PA6 and PA4 accept 3.6 V at most** (STM32G431 datasheet, TT_a; PB3 not read): 2.2 kOhm from each hall signal to 3.3 V,
  nothing to 5 V, no capacitor. The manual lists no pull-up nor filter on J5. Before plugging the signals: multimeter on each
  hall wire while turning the wheel by hand, 0 to 3.3 V, never more.
- Supply 12 V, wheel off the ground. Limits: 1.1 A in the runs, tool stop 2.5 A, cut 4 A, 2.5 V in closed loop.
  `ALIGN_VOLTAGE` 0.5 V, ceiling 0.6 V.
- Sequence, one go: `python tools/phoque/wheel_halls.py <out>` prints the go line, `--go` runs it (about 4 min), `--sim`
  rehearses it. The dead-time calibration (`DC1.5`) blocks: the overcurrent cut does not run.
- Commands of this build: `EH<s>` means of speed, iq, id, uq, ud per electrical angle over s seconds, `EHD` dumps them; `EG`
  hall edge log (motor off); `EZ<zero>,<1|-1>` hall zero and direction (motor off, no motion, lost at the reset).

## What Moddingear added for this board (21/12)
- Board variant PHOQUE2 (and PHOQUE1): merged in stm32duino (#3047, #3088), released in core **3.1.0** (HSE 8 MHz
  PLL by default, `PHOQUE_PLL_HSI` option, USB on HSI48). Our env `phoque2` still pins his core fork 309332a.
- SimpleFOC on core 3: his fork dev (e40c42d) = upstream dev + 14 commits; upstream PRs simplefoc/Arduino-FOC #601
  (HALv2 port, needed for core 3), #602 (stm32 findtimer, inverted channels), #597 (shared timestep), #598
  (Commander parse once), #554 (opamp internal channel), #546 (ADC interrupts), #586 (Phoque example). #550 (core 3
  compatibility, no HardwareTimer) merged 4/10.
- Drivers: Phoque_CurrentSense (regular ADC group + DMA, sample centring, Vbus/temperature/back-EMF in the same
  sequence; drivers PR #102 open), phoque_brake (COMP4 + DAC3, PR #105 open), drv832x (merged), SC60228 (merged),
  STM32G4 CORDIC sin/cos.
- Board facts from the variant: back-EMF dividers 10 k to the phase, 1 k to 3.3 V, 1 k to ground (Vpin = (V + 33) / 21,
  0..36 V), on comparators and ADC (PA0, PA1, PA3); NTC 100 k B 4250 with 22 k; CAN transceiver powered by PC13.

## Phoque2 pins (variant_PHOQUE2.h, Moddingear core fork)
| Function | Pins |
|---|---|
| PWM (6PWM, TIM1) | UH PA10, UL PB15, VH PA9, VL PB14, WH PA8, WL PB13 (the manual table swaps high/low, the variant is right) |
| DRV8323RS SPI1 | MOSI PB5, MISO PB4 (680 Ω pull-up), SCK PA5, CS PC14, nFAULT PC15 |
| Current sense (DRV amps, 5/10/20/40 V/V, 3 mΩ) | U PA2, V PA7, W PC4 |
| Back-EMF dividers | U PA0, V PA1, W PA3 (Vpin = Vout/21 + 3.3·10/21) |
| SC60228 SPI3 | MISO PC11, SCK PC10, CS PC6 (MOSI not connected, PB5_ALT1 for the Arduino SPI class) |
| Bus voltage | PB0 (×23), COMP4 input |
| Brake MOSFET gate | PB1 (COMP4 output, DAC3 ch2 threshold) |
| NTC 100 k, potentiometer, LED | PB12, PB2, PB6 (active low) |
| J5 ABZ / halls | A PA6 (TIM3_CH1), B PA4 (TIM3_CH2), Z PB3 (TIM3_ETR); pin 1 3.3 V or 5 V (jumper) |
| USB, CAN, UART J7, I2C J1 | PA11/PA12; PB8/PB9 (PC13 powers the transceiver, PB8 = BOOT0); LPUART1 PB10/PB11; PB7/PA15 |

Board: Phoque2 (STM32G431CB + DRV8323RS, robonomicon.eu), mount: [mechanics/bench_5065_phoque](../mechanics/bench_5065_phoque/README.md).
Env `phoque2`, firmware `src/phoque2/main.cpp`.

## Build setup
- Board file `boards/PHOQUE2.json`, variant `variant_PHOQUE2` from the Moddingear STM32 core fork
  (`Moddingear/Arduino_Core_STM32` @ 309332a, STM32 core 3.0.1-dev), platform `ststm32@20.1.0`.
- SimpleFOC `Moddingear/Arduino-FOC` dev @ e40c42d (has `stm32_handle_types.h` needed by the Phoque current sense),
  drivers `Moddingear/Arduino-FOC-drivers` dev @ d559eb3 (`Phoque2_CurrentSense`, `phoque_brake`, `DRV832xDriver6PWM`,
  `MagneticSensorSC60228`). simplefoc/Arduino-FOC-drivers dev only has `phoque2a` (other pinout), not `phoque2`.
- Flags from the Moddingear `Phoque_example` (`build_opt.h`), plus `-D STM32G4 -D ARDUINO_PHOQUE`.
- Reference sketch: `examples/hardware_specific_examples/Phoque/Phoque.ino` on the `Phoque_example` branch of
  Moddingear/Arduino-FOC. **Do not copy its limits**: `voltage_sensor_align = 3` V and `voltage_limit` 4-6 V are tens
  of amps on the 5065 / 6354 (phase resistance of a few tens of mΩ).
- Build in the cloud (the PlatformIO registry is not reachable from Claude's container):
  `gh workflow run build.yml --repo candas-agent/foc-testbench --ref <branch> -f envs='["phoque2"]'`.

## Flashing
- SWD on J2 with the ST-Link (`pio run -e phoque2 -t upload`, or STM32CubeProgrammer with `firmware.elf`).
- Or USB DFU without probe: board powered, hold BOOT and press RESET, then STM32CubeProgrammer (USB) or
  `dfu-util -a 0 -s 0x08000000:leave -D firmware.bin` (Windows: WinUSB driver for the DFU device).
- The serial port is the USB-C CDC (any baud rate).

## Step 1: magnet check (motor not driven)
The firmware does not initialise the gate driver nor the PWM (DRV8323 input pull-downs keep the MOSFETs off) and holds
the brake MOSFET gate low. USB power is enough; the motor phases may stay connected.
- `V`: bus voltage (0 on USB power only) and raw temperature ADC.
- `A20`: angle stream at 20 Hz (`t_ms angle_deg raw turns vel_rad_s err df1 df2 parity_even`), `A0` stops. Turn the can
  slowly by hand: the angle must be continuous over 0-360°, one mechanical turn = one wrap, `err` stays 0.
- `N2000` with the can still: noise std in counts (12 bit, 1 count = 0.088°). Compare a few air gaps (washers `cale`
  0.5 mm). Moddingear's example says ~2 mm magnet-to-IC is optimal: the mount gives 1.5 mm, one washer per post
  gives 2.0 mm.
- `S`: read count, error flags, parity mismatches (the parity convention and the meaning of df1/df2 must be checked
  against the SC60228 datasheet).
- Halls (Candas1/simplefoc-work#124): hall cable on J5 (A PA6, B PA4, C on Z PB3, internal pull-ups; jumper on J5 pin 1
  at the hall supply voltage). `H` prints the hall state (must change 6 times per electrical turn, never 0 or 7).
  `H1` logs every hall edge with the encoder angle; `tools/phoque_hall_map.py --port COM<n> --seconds 60 --log
  hall.txt`, turning the can slowly by hand, at least one full turn each way: pole pairs, hall/encoder offset, error
  of each hall boundary against the 60 deg grid, hysteresis per direction, spread between poles. Encoder resolution:
  0.088 deg mechanical = 0.6 deg electrical at 7 pole pairs, so errors below ~0.5 deg el. are not resolved.
- Eccentricity (magnet off-axis) shows as a once-per-turn error: needs a constant speed, so step 2 (open loop at a
  constant electrical speed, angle error vs time).

## Provisional model (#124, estimates, nothing measured)
For the simulator (Arduino-FOC-sim `tests/motors.yaml` format), until the bench values exist:

    phoque_5065:
      about: 5065 320 KV outrunner (12N14P assumed) on a Phoque2, 26 V, magnet holder on the can, no load
      source: estimated (typical 5065 320 KV datasheet values, can as a thin shell 150 g, r 25 mm), not measured
      model: {pp: 7, R: 0.012, L: 10.0e-6, kv: 320, J: 1.0e-4, tc: 0.005, B: 1.0e-5, vbus: 26}

Board side (to confirm with the designer): 3 low-side shunts 3 mOhm, DRV8323 amplifiers 5/10/20/40 V/V, 6PWM TIM1.
What these numbers already say (to keep in mind for the limits of the bench firmware):
- 1 V on a phase is ~80 A at standstill (R ~0.012): never voltage mode at standstill; current mode only, alignment
  in current.
- PWM step at 26 V and 25 kHz center-aligned (ARR 3400 at 170 MHz): 7.6 mV = ~0.6 A. A dead time of 0.5 us is
  0.33 V lost per phase = tens of amps of error if uncompensated in voltage mode.
- Electrical time constant L/R ~0.8 ms, mechanical speed at 26 V ~870 rad/s (8300 rpm): the velocity limit of the
  bench must be set far below that.

## Next steps (not implemented yet)
2. Closed loop on the SC60228 at low voltage: measure the phase resistance first, alignment voltage chosen from it
   (≤ 2 A), run timeout, overcurrent cut on the phase currents, heartbeat, driver nFAULT (PC15), temperature.
3. Sensorless (MXLEMMING observer, in the drivers fork) in parallel, compared with the SC60228.
4. Brake with the Power Shield: `phoque_brake.init(threshold)`, threshold above the maximum supply voltage
   (below 36 V, TVS), the 2.8 Ω PCB resistor takes ~9 A at 26 V: short brakes only.
