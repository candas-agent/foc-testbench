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
- Eccentricity (magnet off-axis) shows as a once-per-turn error: needs a constant speed, so step 2 (open loop at a
  constant electrical speed, angle error vs time).

## Next steps (not implemented yet)
2. Closed loop on the SC60228 at low voltage: measure the phase resistance first, alignment voltage chosen from it
   (≤ 2 A), run timeout, overcurrent cut on the phase currents, heartbeat, driver nFAULT (PC15), temperature.
3. Sensorless (MXLEMMING observer, in the drivers fork) in parallel, compared with the SC60228.
4. Brake with the Power Shield: `phoque_brake.init(threshold)`, threshold above the maximum supply voltage
   (below 36 V, TVS), the 2.8 Ω PCB resistor takes ~9 A at 26 V: short brakes only.
