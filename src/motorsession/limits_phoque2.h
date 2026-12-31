// Phoque2 and the 5065 outrunner: limits of the bench session (session.h), written in the go question
#pragma once
const char* const BOARD = "phoque2";
const float LIMIT_AMPS = 10;       // of the motor. The measurement uses 60 % of it
const float LOW_LIMIT_AMPS = 8;    // of the third measurement: R must not depend on the current
const float CUT_AMPS = 11;         // any phase above it, motor off. The current sensing ends at 13.75 A
const float SPEED_AMPS = 0;        // no speed control in this session
const float ALIGN_VOLTS = .38f;    // the first rise of the voltage stops at 1.5 times this: (0.57 - 0.31 lost, dead time, 2026-12-23) / 0.033 ohm = 7.9 A
const float MAX_SPEED = 250;       // [rad/s], 2400 rpm, measured by the encoder. 175 expected. Slower (lower voltage), the test is refused or less precise
const float BUS_MIN = 11, BUS_MAX_START = 13, BUS_LOW = 10, BUS_HIGH = 18;  // [V]
const float SENSOR_BANDWIDTH = 0;
const int PERIODS = 3;             // PWM periods per step: 120 us at 25 kHz
const bool LIBRARY_STEPS = false;  // after the measurements without sensor: the encoder with its stored zero, two measurements

// what the motor must give, wide: outside, something is wrong (wiring, supply, current gain) and nothing else is tried
const float R_LOW = .02f, R_HIGH = .06f, KV_LOW = 240, KV_HIGH = 350;
