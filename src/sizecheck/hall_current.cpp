#include <Arduino.h>
// Hall sensors and the control of the current, two amplifiers in the wires of the motor, commands on the serial port
#include <SimpleFOC.h>

BLDCMotor motor(15);
BLDCDriver3PWM driver(PWM_A, PWM_B, PWM_C, ENABLE);
HallSensor sensor(HALL_A, HALL_B, HALL_C, 15);
InlineCurrentSense current_sense(0.01f, 50.0f, CURRENT_A, CURRENT_B);
Commander command(Serial);

void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
void onMotor(char* cmd) { command.motor(&motor, cmd); }

void setup() {
  Serial.begin(115200);
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  motor.linkSensor(&sensor);
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  motor.controller = MotionControlType::velocity;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.init();
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
  motor.initFOC();
  command.add('M', onMotor, "motor");
}

void loop() {
  motor.loopFOC();
  motor.move();
  command.run();
}
