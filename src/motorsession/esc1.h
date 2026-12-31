// B-G431B-ESC1 and the hoverboard wheel 6427: motor, driver, current sensing, Halls of the bench session (session.h)
#pragma once
#include "limits_esc1.h"

BLDCMotor motor = BLDCMotor(15);
BLDCDriver6PWM driver = BLDCDriver6PWM(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
LowsideCurrentSense current_sense = LowsideCurrentSense(.003f, -64.0f / 7.0f, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);
HallSensor sensor = HallSensor(A_HALL1, A_HALL2, A_HALL3, 15);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }

// divider 169k + 18k. The low side current sensing of the library converts it with the currents, at each trigger
float busVolts() { return _readADCVoltageLowSide(A_VBUS, current_sense.params) * (187.0f / 18.0f); }
// not wired: the pull-ups give the same on the three pins
bool sensorSeen() { return digitalRead(A_HALL1) != digitalRead(A_HALL2) || digitalRead(A_HALL2) != digitalRead(A_HALL3); }
bool boardFault() { return false; }
void prepareBoard() { for (int pin : {A_HALL1, A_HALL2, A_HALL3}) pinMode(pin, INPUT_PULLUP); }
void prepareReadings() {}
void boardCommand(const char*) {}
void useSensor() {
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  motor.linkSensor(&sensor);
  motor.controller = MotionControlType::torque;
  motor.sensor_direction = Direction::UNKNOWN;  // set by the first initFOC(), without sensor
  motor.zero_electric_angle = NOT_SET;
  motor.torque_controller = TorqueControlType::voltage;
}
