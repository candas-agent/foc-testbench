// a speed with an encoder
#include <SimpleFOC.h>

BLDCMotor motor(7);
BLDCDriver3PWM driver(PWM_A, PWM_B, PWM_C, ENABLE_PIN);
Encoder encoder(ENC_A, ENC_B, 2048);

void doA() { encoder.handleA(); }
void doB() { encoder.handleB(); }

void setup() {
  encoder.init();
  encoder.enableInterrupts(doA, doB);
  motor.linkSensor(&encoder);
  driver.init();
  motor.linkDriver(&driver);
  motor.controller = MotionControlType::velocity;
  motor.init();
  motor.initFOC();
}

void loop() {
  motor.loopFOC();
  motor.move(5);
}
