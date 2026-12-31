// The bench session of src/motorsession on the simulated board (session_sim.py): same steps, same protections, simulated pins
#include <SimpleFOC.h>
BLDCMotor motor = BLDCMotor(15);
BLDCDriver6PWM driver = BLDCDriver6PWM(9, 5, 6, 7, 10, 11);
LowsideCurrentSense current_sense = LowsideCurrentSense(27.43f, A0, A1, A2);
HallSensor sensor = HallSensor(2, 3, 4, 15);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
float busVolts() { return _readADCVoltageLowSide(A3, current_sense.params) * 10; }
// not wired: the pins all read the same
bool sensorSeen() { return digitalRead(2) != digitalRead(3) || digitalRead(3) != digitalRead(4); }
bool boardFault() { return false; }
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
#include "../../../src/motorsession/limits_esc1.h"
#include "../../../src/motorsession/session.h"

void setup() {
  Serial.begin(115200);
  SimpleFOCDebug::enable(&Serial);
  driver.voltage_power_supply = 12;
  driver.pwm_frequency = 25000;
  driver.dead_zone = .02f;
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
  sessionSetup();
}
void loop() { sessionLoop(); }
