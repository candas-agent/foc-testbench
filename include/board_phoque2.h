#pragma once
// ---------------------------------------------------------------------------
// Phoque2 (STM32G431CB + DRV8323RS, robonomicon.eu) on the 5065 bench mount, Candas1/simplefoc-work#124.
// Same MCU as the B-G431B-ESC1: same bench firmware, built on the generic G431CB variant of STM32 core 2.12 (the
// Phoque2 variant is only in core 3.1.0, which SimpleFOC dev does not support yet). Pins and the board facts below
// come from the official variant (stm32duino Arduino_Core_STM32 3.1.0, variants/STM32G4xx/G431C(6-8-B)U_G441CBU/
// variant_PHOQUE2.h) and the Moddingear example (Arduino-FOC branch Phoque_example, Phoque.ino). See docs/phoque2.md.
// NOT TESTED ON HARDWARE YET. Motor limits are provisional (motor R and L not measured): lower than every other board.
// ---------------------------------------------------------------------------
#define BENCH_BOARD_NAME          "Phoque2"

// Power stage
#ifndef SUPPLY_VOLTAGE
#define SUPPLY_VOLTAGE      12.0f   // [V] only the value before the bus read (BENCH_SUPPLY_FROM_VBUS below)
#endif
// #124, owner 23/12 ("one firmware, everything recomputed from the supply voltage"): the bus voltage read at start-up
// is the supply value the firmware scales its voltages by (12 and 24 V with the same build). Out of this range (USB
// only, supply off at the reset) the motor is refused until a restart with the supply on. Board limit 36 V (TVS).
#define BENCH_SUPPLY_FROM_VBUS
#define BENCH_SUPPLY_MIN    9.0f    // [V]
#define BENCH_SUPPLY_MAX    30.0f   // [V]
#define BENCH_PWM_FREQUENCY 25000   // [Hz] as the ESC1
// TIM1 dead time (SimpleFOC default 2 % = 0.8 us at 25 kHz, also what the Moddingear example uses). The DRV8323 adds
// its own dead time (DEAD_TIME register, set in board_phoque2.cpp): which one wins in 6x PWM mode is to be checked in
// the DRV8323 datasheet (non vérifié) and asked to the board designer.
#define DEAD_ZONE           0.02f

// Driver: 6PWM on TIM1, the DRV8323RS is configured over SPI1 (board_phoque2.cpp) before the PWM init
#define DRIVER_PINS         PA10, PB15, PA9, PB14, PA8, PB13   // UH UL VH VL WH WL (variant_PHOQUE2.h A_PHASE_*)
#define PHOQUE_DRV_CS       PC14    // PIN_SS_DRIVER
#define PHOQUE_DRV_NFAULT   PC15    // PIN_NFAULT
#define PHOQUE_SPI1_MOSI    PB5
#define PHOQUE_SPI1_MISO    PB4
#define PHOQUE_SPI1_SCK     PA5

// Low side current sense: 3 mOhm shunts, DRV8323 current sense amplifiers at 40 V/V (Moddingear example:
// Phoque2_CurrentSense(3e-3f, 40.f), CSAGain_40) on A_CURRU PA2 (ADC1), A_CURRV PA7, A_CURRW PC4 (ADC2).
// Sign as in the Moddingear current sense ((v - offset) / R / G): to check with a static vector (DC) and the AMC1301
// module before any closed loop. Range +-11.25 A at 40 V/V (Phoque user manual, summary in mechanics/bench_5065_phoque).
#define CS_SHUNT            0.003f
#define CS_GAIN             40.0f
// 2 shunts: the library G4 low-side sense needs all its pins on ONE ADC; phase U (PA2) is on ADC1, V (PA7) and
// W (PC4) on ADC2, so U is left out and computed (-V-W). Three phases on two ADCs failed at init (21/12, board).
#define CS_PINS             _NC, PA7, PC4

// Bus voltage at start-up (VBUS_PIN, as esc1_vbus): A_VBUS PB0, VBUS_MUL_FACTOR 23 (variant), to check against a
// multimeter (#124 step 3)
#define VBUS_PIN            PB0
#define VBUS_GAIN           24.2f  // 23 (variant) x 1.052: board read 11.45 V for 12.05 V (multimeter, 21/12)
#define VBUS_TOLERANCE      0.15f

// Brake MOSFET (BRAKE_RESISTOR PB1, gate held low by board_phoque2.cpp: the comparator brake is not used)
#define PHOQUE_BRAKE_PIN    PB1
#define PHOQUE_LED_PIN      PB6     // active low
#define PHOQUE_TEMP_PIN     PB12    // NTC 100k B4250 (manual 6.2), ADC1 IN11

#ifndef PHOQUE_NO_HALLS  // env phoque2_enc: halls not wired, the encoder is the motor sensor
// Hall sensors on J5 (ENCODER_A PA6, ENCODER_B PA4, ENCODER_Z PB3), internal pull-ups (board pull-ups unknown).
// Alignment unknown: SA aligns them (THE MOTOR MOVES); the hall/encoder offset is measured by hand first
// (env phoque2, tools/phoque_hall_map.py).
#define HALL_A_PIN          PA6
#define HALL_B_PIN          PA4
#define HALL_C_PIN          PB3
#define HALL_PULLUP_INTERNAL
#ifdef PHOQUE_MOTOR_6427  // hoverboard wheel, wired colour for colour as on the F103 board (docs/phoque2.md): same zero there
#define SENSOR_ZERO_ANGLE   2.09f
#define SENSOR_DIRECTION    Direction::CCW   // other wirings: EZ<zero>,<direction> (tools/phoque/wheel_halls.py finds them)
#define PHOQUE_NO_ENC       // the encoder magnet is on the 5065 mount: encoder not read, the edge log keeps the FOC angle instead
#else
#define SENSOR_ZERO_ANGLE   0.0f    // placeholder until SA / phoque_hall_map.py
#define SENSOR_DIRECTION    Direction::CW
#endif
#define HALL_EDGE_N         256     // hall edge log, each edge also gets the encoder sample (board_phoque2.cpp)
#endif

// SC60228 magnetic encoder on its own SPI3, read once per loop: reference only, or (PHOQUE_ENC_MOTOR, env
// phoque2_enc) the motor sensor, linked and aligned only by the EA command (THE MOTOR MOVES), never at start-up
#ifdef PHOQUE_ENC_MOTOR
#define BENCH_BOARD_SENSOR
// EZ: encoder alignment of 21/12 23:50 (EA, 7 pole pairs, motor 2, wires yellow-yellow, black-blue, red-green):
// the SC60228 is absolute, so the zero stays valid while the magnet, the mount and the phase wiring are unchanged
#define PHOQUE_ENC_ZERO       3.7368f
#define PHOQUE_ENC_DIRECTION  Direction::CCW
#endif
#define PHOQUE_ENC_CS       PC6
#define PHOQUE_ENC_MISO     PC11
#define PHOQUE_ENC_SCK      PC10
#define PHOQUE_ENC_MOSI     PB5_ALT1  // not connected, the Arduino SPI class needs one (variant_PHOQUE2.h)

#ifdef PHOQUE_MOTOR_6427
// Hoverboard wheel 6427 (env phoque2_wheel, Candas1/simplefoc-work#77): does the 2x electrical speed ripple of the F103
// board come from the motor and its halls, or from that board? Motor values: docs/calibrations.md (DE-5000, scope KV).
#define POLE_PAIRS          15
#define PHASE_RESISTANCE    0.155f   // [Ohm]
#define KV_RATING           17.17f   // [rpm/V]
#define PHASE_INDUCTANCE    0.37e-3f // [H]
#define CURRENT_BANDWIDTH   100.0f   // [Hz] as the F103 board, whose runs these are compared with
#define ALIGN_VOLTAGE       0.5f     // [V] as the ESC1 with this motor: ~1.5 A after ~0.25 V of dead time at 12 V
#define PHOQUE_ALIGN_MAX_V  0.6f     // [V] EM ceiling of the alignment voltage (no current loop there): ~2 A
#define FOC_VOLTAGE_LIMIT   2.5f     // [V] back-EMF 0.32 V per rad/s: 5 rad/s with the dead time and 2 A
#define PHOQUE_SESSION_MAX_V 2.5f
#define CURRENT_LIMIT       2.0f     // [A] as the other boards with this motor
#define OVERCURRENT_A       4.0f     // [A]
#define VELOCITY_LIMIT      10.0f    // [rad/s]
#else
// Motor: 5065 320 KV outrunner, 12N14P assumed. Provisional values (docs/phoque2.md, provisional model): replace by
// the DE-5000 / bench values (#124 steps 1 and 6)
#define POLE_PAIRS          7   // library PP check 21/12 (initFOC at 0.6 V): est. 7.98 with friction lag (14 impossible: 45 deg per el. turn); vector steps of 8.4 deg were cogging-limited
#define PHASE_RESISTANCE    0.030f  // [Ohm] DE-5000 DCR 0.06 line-line, all pairs (21/12, 2-digit display: +-10 %)
#define KV_RATING           320.0f  // [rpm/V] label
#define PHASE_INDUCTANCE    14.0e-6f // [H] DE-5000 1 kHz line-line min 22.4 / max ~33 uH: Ld ~11, Lq ~16.5 uH (21/12)

// Limits: 1 V on this motor is ~33 A at standstill (1.5 R in the path, no dead-time loss). All far below the other boards; never raise without asking.
#define ALIGN_VOLTAGE       0.38f   // [V] max 0.38 V with the motor wired DIRECTLY (23/12: 0.38 V on a phase axis gave 1.9-2.2 A with the designer code). The 0.6 V of 21-23/12 was with the AMC module in series (+0.06 Ohm): direct, 0.6 V gives > 8 A. Owner: use the library routines (21/12)
#define BENCH_EA_CS_ALIGN           // EA also runs the library current sense alignment (initFOC with skip_align = false)
#define OPENLOOP_VOLTAGE    0.03f   // [V]
#define FOC_VOLTAGE_LIMIT   0.6f    // [V] back-EMF ~0.03 V per rad/s: enough for VELOCITY_LIMIT
// EM<foc>,<align> (#124, 22/12): run-time session voltages, never above this ceiling (the session tool raises them only
// within the maximum named in the go line; owner rule 22/12, CLAUDE.md)
// Ceiling with the supply read at start-up: 1.0 V up to 18 V, 1.5 V above (owner's OK for 1.5 V at 24 V, 23/12 08:56:
// the dead time takes ~0.47 V there). PHOQUE_SESSION_MAX_V defined by an env: that fixed value instead.
#define PHOQUE_SESSION_MAX_V_LOW   1.0f
#define PHOQUE_SESSION_MAX_V_HIGH  1.5f
#ifndef PHOQUE_SESSION_MAX_V
#define PHOQUE_SESSION_MAX_V (bench_supply_v > 18.0f ? PHOQUE_SESSION_MAX_V_HIGH : PHOQUE_SESSION_MAX_V_LOW)
#endif
#define CURRENT_LIMIT       3.0f    // [A] owner OK 21/12 (bell breaks away at 1.5-2 A); cut OVERCURRENT_A 4 A kept
#define OVERCURRENT_A       4.0f    // [A]
#ifndef VELOCITY_LIMIT  // phoque2_enc_fast: 30 rad/s (owner OK 23/12)
#define VELOCITY_LIMIT      10.0f   // [rad/s]
#endif
#endif  // PHOQUE_MOTOR_6427
#ifndef PHOQUE_ALIGN_MAX_V
#define PHOQUE_ALIGN_MAX_V  PHOQUE_SESSION_MAX_V
#endif

// Commands and messages: USB-C CDC (PIO_FRAMEWORK_ARDUINO_ENABLE_CDC in the env), any baud rate
#define BENCH_SERIAL_BAUD   115200

// Board hooks (board_phoque2.cpp): DRV8323 set-up before the driver init, encoder read every loop, E command (EB: restart into the USB DFU bootloader, no buttons)
#define BENCH_BOARD_HOOKS

// Recorder (R command, 24 bytes per sample, read over SWD: not used on this board) kept small: the board log
// (EL / EV / EJ, board_phoque2.cpp, 800 x 16 bytes, dumped over USB) needs the RAM
#define RECORD_SAMPLES      100
