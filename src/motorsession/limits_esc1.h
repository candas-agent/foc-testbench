// B-G431B-ESC1 and the hoverboard wheel 6427: limits of the bench session (session.h), written in the go question
#pragma once
const char* const BOARD = "esc1";
const float LIMIT_AMPS = 5;        // of the motor. The measurement uses 60 % of it
const float LOW_LIMIT_AMPS = 4;    // of the third measurement: R must not depend on the current
const float CUT_AMPS = 6.5f;       // speed control: any phase above it, motor off (the measurement cuts by itself at its limit)
const float SPEED_AMPS = 2;        // speed control. The wheel braked at speed sends its energy to the supply, see BUS_HIGH
const float ALIGN_VOLTS = .8f;     // held rotor: (0.8 - 0.28 lost in the dead time) / 0.166 ohm = 3.1 A
const float MAX_SPEED = 15;        // [rad/s], 140 rpm
const float BUS_MIN = 11, BUS_MAX_START = 13, BUS_LOW = 10, BUS_HIGH = 18;  // [V]
const float SENSOR_BANDWIDTH = 3;  // [Hz], of the calculated speed gains
const int PERIODS = 3;             // PWM periods per step: 120 us at 25 kHz
const bool LIBRARY_STEPS = true;   // the old measurement of the library, then the Halls: search, measurement, speed control

// what the wheel must give, wide: outside, something is wrong (wiring, supply, current gain) and nothing else is tried
const float R_LOW = .10f, R_HIGH = .25f, KV_LOW = 14, KV_HIGH = 21;
