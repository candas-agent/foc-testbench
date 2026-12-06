# Phoque2 on the 5065 bench mount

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
