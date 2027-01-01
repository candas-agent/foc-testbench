#include <Arduino.h>
// the smallest program: a motor without sensor
#include <SimpleFOC.h>

BLDCMotor motor(7);
BLDCDriver3PWM driver(PWM_A, PWM_B, PWM_C, ENABLE);

void setup() {
  driver.voltage_power_supply = 12;
  driver.init();
  motor.linkDriver(&driver);
  motor.controller = MotionControlType::velocity_openloop;
  motor.voltage_limit = 3;
  motor.init();
}

void loop() {
  motor.move(5);
}
