#include <Arduino.h>
// as a hoverboard: 6 PWM, Hall sensors, the current measured under the low transistors
#include <SimpleFOC.h>

BLDCMotor motor(15);
BLDCDriver6PWM driver(PA8, PB13, PA9, PB14, PA10, PB15);
HallSensor sensor(HALL_A, HALL_B, HALL_C, 15);
LowsideCurrentSense current_sense(0.01f, 50.0f, CURRENT_A, CURRENT_B);

void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }

void setup() {
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  motor.linkSensor(&sensor);
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  motor.controller = MotionControlType::torque;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.init();
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
  motor.initFOC();
}

void loop() {
  motor.loopFOC();
  motor.move(1);
}
