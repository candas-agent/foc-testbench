// Compilation and size of the MotorCharacteriser of the drivers library (Candas1/simplefoc-work#139). NOT for a bench run:
// the pins are those of no board, so nothing is started. MOTORCHAR_OFF: the same program without the measurement, for the difference.
#include <Arduino.h>
#include <SimpleFOC.h>
#ifdef MOTORCHAR_SHARED_LOSS
#include "../../test_native/motorid/library/deadtime/MotorCharacteriser.h"
#include "../../test_native/motorid/library/deadtime/MotorCharacteriser.cpp"
#else
#include "utilities/motorcharacteriser/MotorCharacteriser.h"
#endif

volatile bool never = false;
BLDCMotor motor = BLDCMotor(15);
BLDCDriver3PWM driver = BLDCDriver3PWM(PA8, PA9, PA10, PB12);
LowsideCurrentSense current_sense = LowsideCurrentSense(0.01f, 20.0f, PA0, PA1);
HallSensor sensor = HallSensor(PB6, PB7, PB8, 15);
#ifndef MOTORCHAR_OFF
MotorCharacteriser meter(motor);
#endif

void setup() {
  if (!never) return;
  sensor.init();
  motor.linkSensor(&sensor);
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  current_sense.init();
  motor.linkCurrentSense(&current_sense);
#ifdef MOTORCHAR_MONITOR
  motor.useMonitoring(Serial);
#endif
  motor.init();
  motor.initFOC();
#ifndef MOTORCHAR_OFF
  meter.run();
#ifndef MOTORCHAR_QUIET
  meter.print();
#endif
#endif
#ifdef MOTORCHAR_COMPENSATION
  motor.deadtime_compensation = .4f;
#endif
  motor.tuneCurrentController(200);
}
void loop() {
  if (!never) return;
  motor.loopFOC();
  motor.move();
#ifdef MOTORCHAR_MONITOR
  motor.monitor();
#endif
}
