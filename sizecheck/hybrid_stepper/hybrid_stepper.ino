// a stepper motor on a driver of three half bridges, with a magnetic sensor on the SPI bus
#include <SimpleFOC.h>

HybridStepperMotor motor(50);
BLDCDriver3PWM driver(PWM_A, PWM_B, PWM_C, ENABLE_PIN);
MagneticSensorSPI sensor(AS5147_SPI, SENSOR_CS);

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
