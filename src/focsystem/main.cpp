// Size of FocSystem.h (Candas1/simplefoc-work#147): the same program with it (FOCSYSTEM_OBJECT) or with the plain library.
// To compile only: everything waits behind a flag that nothing sets, no pin is touched if it is flashed.
#include "FocSystem.h"

static volatile bool go = false;

BLDCMotor motor = BLDCMotor(15);
BLDCDriver3PWM driver = BLDCDriver3PWM(PA8, PA9, PA10, PB12);
HallSensor sensor = HallSensor(PB6, PB7, PB8, 15);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, PA0, PA1);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
void startSensor() { sensor.init(); sensor.enableInterrupts(doA, doB, doC); }
Commander command = Commander(Serial);
void doMotor(char* cmd) { command.motor(&motor, cmd); }
#ifdef FOCSYSTEM_OBJECT
FocSystem foc(motor, driver, Serial);
#endif

void setup() {
  while (!go) {}
  Serial.begin(115200);
  driver.voltage_power_supply = 26;
  motor.voltage_limit = 4;
  motor.current_limit = 3;
  motor.voltage_sensor_align = 0.8f;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.controller = MotionControlType::velocity;
#ifdef FOCSYSTEM_OBJECT
  foc.linkSensor(sensor, startSensor);
  foc.linkCurrentSense(current_sense);
  foc.begin();
#else
  motor.useMonitoring(Serial);
  startSensor();
  motor.linkSensor(&sensor);
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
  motor.init();
  motor.initFOC();
#endif
  command.add('M', doMotor, "motor");
}

void loop() {
#ifdef FOCSYSTEM_OBJECT
  foc.run();
#else
  motor.loopFOC();
  motor.move();
#endif
  command.run();
}
