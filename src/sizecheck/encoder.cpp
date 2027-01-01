#include <Arduino.h>
// a position with an encoder, commands on the serial port
#include <SimpleFOC.h>

BLDCMotor motor(7);
BLDCDriver3PWM driver(PWM_A, PWM_B, PWM_C, ENABLE);
Encoder encoder(ENC_A, ENC_B, 2048);
Commander command(Serial);

void doA() { encoder.handleA(); }
void doB() { encoder.handleB(); }
void onMotor(char* cmd) { command.motor(&motor, cmd); }

void setup() {
  Serial.begin(115200);
  motor.useMonitoring(Serial);
  encoder.init();
  encoder.enableInterrupts(doA, doB);
  motor.linkSensor(&encoder);
  driver.init();
  motor.linkDriver(&driver);
  motor.controller = MotionControlType::angle;
  motor.init();
  motor.initFOC();
  command.add('M', onMotor, "motor");
}

void loop() {
  motor.loopFOC();
  motor.move();
  motor.monitor();
  command.run();
}
