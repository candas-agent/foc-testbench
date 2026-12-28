# Pitfalls

Traps that cost time on this bench, with the way around them. One line each; details in the test log.

## Flashing and debugging
- **GD32F130: pyOCD `-t cortex_m` does not program the flash and reports no error.** Flash with the OpenOCD of
  `tool-openocd-gd32`: `-f interface/stlink.cfg -c "set CPUTAPID 0" -f target/stm32f1x.cfg -c "program {elf} verify reset exit"`.
- **SWD lost** (GD32F130, no NRST on the header): a firmware wrote a wrong alternate function on PA13 / PA14. Recovery:
  `tools/catch_halt.py` while only the board 3.3 V is replugged (the ST-Link stays on USB), then OpenOCD `init`,
  `halt`, `stm32f1x mass_erase 0` without reset. BOOT0 (pin 44) as last resort.
- **GD32E230K8 board (#39): SWD does not answer** (original firmware probably disables it), and `catch_halt.py`
  cannot work on the ST-Link 3.3 V: plugging the board 3.3 V resets the ST-Link (inrush, USB disconnect sound),
  so the probe is never ready when the MCU starts. Use a separate 3.3 V supply, NRST (QFN32 pin 4) or BOOT0 (pin 31).
- **Rigol DS1104Z** (LAN, SCPI port 5555, #81): reads ~1.2 % low at 2 V/div with the x10 probes (within its +-3 % of
  full scale; CH3 also -0.1 V offset): per channel gain / offset in tools/rigol_cal.json (2 V/div: 0.987-0.989; 5 V/div: 0.989 / 0.998 / 0.992), applied by bemf_coast.py; redo
  after a Self-Cal or a probe change. Ran uncalibrated for years until the Self-Cal of 2026-12-15 (range-dependent DC
  errors before). It refuses a hidden channel as the trigger source (keeps the old one: keep CH4 displayed). Its
  link-local address changes after a power cycle (.172 -> .173): find it again before blaming the tool. **A command
  it cannot do stops its SCPI interpreter** (17/12, reproduced: `:ACQ:MDEP 12000` with 4 channels on, valid depths are
  then 3k/30k/300k/3M/6M; also `:CHANn:IMP?`, no 50 Ohm input on the DS1104Z): on the raw socket (port 5555) until a
  power cycle, over VXI-11 a new connection answers at once. New scope tools use tools/rigol_visa.py (VXI-11, every
  setting checked with :SYST:ERR?, depths validated). Probe ratio x1 / x10 is a switch
  on each probe and a setting on the scope: check both.
- **Rigol channel offset is limited** (17/12, #106): `:CHAN1:OFFS -2.1` at 5 mV/div (x1) made the scope stop answering
  `:SYST:ERR?` (VXI-11 reconnect needed). To look at mV of noise on a ~2 V DC level, use AC coupling
  (`adc_pin_sync.py --coup AC`). `adc_pin_sync.py` also failed twice on `:ACQ:MDEP` (channel count seen as 2 then 3
  for the same setup): not fixed, pass a depth valid for the channels left on.
- **pyOCD hangs when the Rigol is on USB** (WinUSB, probe enumeration): pin_scan.py and other pyOCD tools block.
  Unplug the Rigol USB, or write the variables with OpenOCD `mww`.
- **No rigid header pins on SMD parts for probing** (17/12, #106): pins soldered on R25L / R30L (F103 6427 current-amp
  feedback, 2k2) were levered off by the probes and took part of both resistors: amp outputs stuck at 4095, current
  sense dead. Solder a thin flexible wire (wire-wrap) with a dab of hot glue / Kapton as strain relief, or use a micro-grip.
- **Scope ground**: the GND pin of the split board serial connector is not a clean ground for the scope (1.8 V of
  noise against the SWD G). Clip on a sure ground; check it first by reading the 3.3 V pin (flat 3.3 V expected).
- **pyOCD stops `delayMicroseconds()` on STM32** (20/12, #110): when a pyOCD session closes (board_mem, static_vector...)
  it writes DEMCR = 0; TRCENA off stops the DWT cycle counter, and the STM32 core's `delayMicroseconds()` (a CYCCNT
  loop) never returns. `_delay()` (SysTick) is not affected. Seen as `XM` hanging in its inductance step on the ESC1.
  The bench firmware restarts the counter before each X command (`dwtOn()` in bench.cpp); any other code that calls
  `delayMicroseconds()` after a pyOCD session needs the same.
- **ST-Link 54FF67065072495023531087**: a SWD read hung on it (25/11), so it was removed from the bench. Use the
  530066000700004E51544E4E probe; check which one pyOCD lists before flashing.
- **F103 mainboard: a flash can switch the board off** (22/12, 3946 on 26 V): the firmware holds the power latch (PA5), the
  reset before the erase releases it, SWD is lost and the supply reads 0 A. Keep the power button bridged during the
  whole flash, or flash on the ST-Link 3.3 V with the main supply unplugged. Do not erase after a halt
  only (no reset) to keep PA5: the interrupts stay on, the erased vector table gives a HardFault and the erase times out.
- **F103 env without lib/testbench: ADC at 32 MHz** (max 14 MHz, #64): the variant never sets the ADC prescaler. On the
  GD32F103 3946 all the codes are then odd (22/12). Add `__HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6)` before the ADC init.
- Only one tool on the ST-Link at a time (pyOCD, OpenOCD or an upload).
- Disconnect the ST-Link 3.3 V when the board is supplied.
- GD32F130 bus voltage is read at start-up only: when the 26 V arrives with the board already on, reset by software
  (`pyocd reset -t cortex_m -m sw`) to read it.
- With R_ds_on current sense, the phase currents read while the motor is disabled are meaningless (tens of A).

- EFeru firmware (hoverboard-firmware-hack-FOC) on 3.3 V only: the power button input (PA1, ADC) reads "pressed", so `main()` waits forever at "Loop until button is released" and the main loop never runs (the watchdog is fed in `HAL_Delay`). Driving PA1 low does not help on the GD32F103; switch ADC2 regular rank 1 to channel 17 by SWD (`selftest58.py release`, simplefoc-work#58).

## Building
- **PowerShell 5.1 loses the quotes** of `gh workflow run ... -f envs='["a","b"]'`: start cloud builds from Bash.
- Any change of `platformio.ini` wipes every local `.pio/build`: build in the cloud.
- The GD32F130 linker script (`ld/gd32f130_fastloop.ld`) is not tracked by the build: delete
  `.pio/build/<env>/firmware.elf` after changing it. Link fails if `__fast_end` > 0x08008000 (32 KB without wait states).
- **No `lib_archive`** globally: it overrides `"libArchive": false` of SimpleFOC and testbench, and the weak hardware
  functions get replaced by the empty generic ones.
- **LTO (`-flto`) breaks SimpleFOC**: weak hardware functions dropped (STM32 current sense).
- GD32: the PlatformIO library finder pulls FreeRTOS: `lib_ignore` it.
- Cloud builds give the same machine code as local builds (only 3 newlib path strings differ).

## SimpleFOC and cores
- GD32 core `GD_PIN_AF_GET` (mask 0xFF overlaps the channel field): pinMode / analogRead through the pinmap on a pin
  with a channel != 0 writes a wrong AF on the next pins. Never use it.
- GD32 core `micros()` can go back by up to 1 ms: `gd32_micros.c` on the bench.
- GD32F130 `analogRead` / `_readRegularADCVoltage` ≈ 0.8 ms per read (slow flash): never every loop.
- STM32F103 on hoverboards runs at 64 MHz (HSI, no crystal), not 72.
- F103 board at rest (driver disabled): the R_ds_on current sense reads ~-11 to -12 A (MOSFETs off), and `dbg.vbus` is
  NaN (no start-up read, the run-time PC2 read is printed by `X`). Neither is a fault; check currents while running.
- STM32F1 + SimpleFOC dev: no `SIMPLEFOC_STM32_ADC_INTERRUPT` (currents freeze, simplefoc#594).
- `_sin` / `_cos` of a negative angle return 0 on STM32 (dev): open loop with a negative angle applies no voltage.
  A PC build does not show it (the conversion wraps): check the start angle, and that the 3 commanded voltages differ (#124, 23/12).
- A long serial answer (`ED` log dump, ~0.1 s) blocks the control loop: motor off first, or the overcurrent cut trips while turning (#124, 23/12).
- Commander: a command longer than `MAX_COMMAND_LENGTH` (20 characters) is dropped without a message: keep
  bench commands short (hence `SJ` / `SG` / `SU` instead of one long observer command).
- In trapezoidal modes the R_ds_on reading of the floating phase means nothing: the bench overcurrent cut trips.

## GitHub CI (Arduino-FOC forks)
- An example folder must have the sketch's name, otherwise arduino-lint breaks every workflow.
- The GD32 Arduino core package has no checksum: GD32 CI uses PlatformIO.
- Teensy and ESP32 jobs fail on upstream dev too (Python 3.9 missing on the runners): not our change.

## Scripts on this PC
- `python` is not on the PATH: use `.venv/Scripts/python.exe` (bench) or `~/.platformio/penv/Scripts/python.exe`.
- `python -I` ignores `PYTHONIOENCODING`: call `sys.stdout.reconfigure(encoding="utf-8")` before printing accents.

- `time.time()` on the Vaio (Windows) moves in 15.6 ms steps: several dbg reads (~3 ms apart) get the same time.
  Time stamps used as data (integrals, edge times, rates) must come from `time.perf_counter()`. charac_run.py
  fluxzero read KV +2.4 to +4.5 % because of it (Candas1/simplefoc-work#92, fixed 2026-12-16); deadlines and waits
  are fine either way.

## Phoque2 build
- USB bootloader (DFU) needs the MAIN supply: the BOOT button powers the CAN transceiver, which pulls BOOT0 (PB8) high
  (user manual 7.2 / 7.4). On USB only, BOOT is ignored and the old firmware restarts. Order: USB unplugged, hold BOOT,
  bus on, plug USB, release after 3 s (the old firmware never runs under bus voltage).
- The manual's PWM table lists the high side on CHxN (PB13-15); the variant (high = PA8-10) is what SimpleFOC uses.
- simplefoc/Arduino-FOC-drivers dev has `phoque2a` (other pinout), not `phoque2`: use the Moddingear drivers fork dev.
- The Phoque current sense needs `current_sense/hardware_specific/stm32/stm32_handle_types.h`, only in the Moddingear
  Arduino-FOC fork (dev), not in simplefoc dev.
- `Phoque_CurrentSense.hpp` tests `STM32G4` before any include: build with `-D STM32G4` (and `-D ARDUINO_PHOQUE`,
  the board JSON extra flags are not applied by the core builder).
- The Moddingear Phoque example aligns at 3 V and runs at 4-6 V: tens of amps on the 5065 / 6354.

- F103 6427: the run-time Vbus (`X`) reads 23.4-23.7 V with 26 V on the supply (owner, 2026-12-13): the bus divider is
  not calibrated, about -9 %. Expect ~23.5 V as "26 V present" on this board.
