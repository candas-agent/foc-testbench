#pragma once
// ---------------------------------------------------------------------------
// B-G431B-ESC1 (STM32G431, ST-Link V3 on board with virtual COM port)
// ---------------------------------------------------------------------------
#define BENCH_BOARD_NAME          "B-G431B-ESC1"

// Power stage
#define SUPPLY_VOLTAGE      12.0f   // [V] set the REAL measured supply voltage, the compensation volts are scaled with it
#define BENCH_PWM_FREQUENCY 25000   // [Hz]
#define DEAD_ZONE           0.02f   // dead-time as a fraction of the PWM period (SimpleFOC default)

// Driver: 6PWM, pins from the board variant
#define DRIVER_PINS         A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL

// Low side current sense with the STM32G4 op-amps
// gain calculation: https://community.simplefoc.com/t/b-g431b-esc1-current-control/521/21
#define CS_SHUNT            0.003f
#define CS_GAIN             (-64.0f / 7.0f)
#define CS_PINS             A_OP1_OUT, A_OP2_OUT, A_OP3_OUT

// Commands and messages: ST-Link virtual COM port
#define BENCH_SERIAL_BAUD   115200

// Bus voltage (env esc1_vbus, BENCH_ESC1_VBUS, to be checked against a multimeter): divider 169k + 18k on A_VBUS
// (PA0, ADC12_IN1), ratio 187 / 18 (SimpleFOC forum, B-G431B-ESC1 ADC reading of Temp, pot, VBUS). Start-up read
// only (dbg.vbus, before the current sense takes the ADC): the library has no regular ADC read for the G4 at this
// commit (_readRegularADCVoltage does not link) and analogRead at run time would reconfigure the current sense ADC.
// Supply check before an unattended flash: reset the MCU (motor disabled at start-up), then read dbg.vbus.
#ifdef BENCH_ESC1_VBUS
#define VBUS_PIN            A_VBUS
#define VBUS_GAIN           (187.0f / 18.0f)
#define VBUS_TOLERANCE      0.15f
#endif

// Recorder (R command): samples stored in RAM, 16 bytes each
#ifdef BENCH_CALIB_SAMPLES
#define RECORD_SAMPLES      400   // room for cal_buf (8 KB, #84) in the 32 KB of RAM
#else
#define RECORD_SAMPLES      800
#endif
