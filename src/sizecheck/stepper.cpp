#include <Arduino.h>
// a stepper motor with a magnetic sensor on the I2C bus
#include <SimpleFOC.h>

StepperMotor motor(50);
StepperDriver4PWM driver(PWM_A, PWM_B, PWM_C, PWM_D, ENABLE);
MagneticSensorI2C sensor(AS5600_I2C);

void setup() {
  sensor.init();
  motor.linkSensor(&sensor);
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
