// Build only (Candas1/simplefoc-work#153): does HallFusionSensor (trial, drivers library) compile for the boards, and its size
// against HallSensor (PLAIN_HALL). Not made to be flashed: no pin of a board, the motor is never enabled.
#include <SimpleFOC.h>
#ifndef PLAIN_HALL
#include "encoders/hall_fusion/HallFusionSensor.h"
#endif

BLDCMotor motor = BLDCMotor(15, 0.155f, 17.17f, 0.00037f);
BLDCDriver6PWM driver = BLDCDriver6PWM(PA8, PB13, PA9, PB14, PA10, PB15);
LowsideCurrentSense current_sense = LowsideCurrentSense(0.01f, 20.0f, PA0, PA1, PA2);
#ifdef PLAIN_HALL
HallSensor sensor = HallSensor(PB6, PB7, PB8, 15);
#else
HallFusionSensor sensor = HallFusionSensor(PB6, PB7, PB8, 15, motor);
#endif
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }

void setup() {
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  motor.linkSensor(&sensor);
  motor.linkDriver(&driver);
  motor.linkCurrentSense(&current_sense);
  motor.torque_controller = TorqueControlType::foc_current;
}

void loop() {
  motor.loopFOC();
  motor.move();
}
