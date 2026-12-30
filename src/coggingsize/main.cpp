// Compilation and size of CoggingMeter (trial, Candas1/simplefoc-work#139). NOT for a bench run: the pins are those of no board, nothing is started.
#include <Arduino.h>
#include <SimpleFOC.h>
#include "../../test_native/motorid/library/cogging/CoggingMeter.h"

volatile bool never = false;
BLDCMotor motor = BLDCMotor(7);
BLDCDriver3PWM driver = BLDCDriver3PWM(PA8, PA9, PA10, PB12);
LowsideCurrentSense current_sense = LowsideCurrentSense(0.01f, 20.0f, PA0, PA1);
Encoder sensor = Encoder(PB6, PB7, 2048);
#ifndef COGGING_OFF
CoggingMeter cogging(motor);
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
  motor.init();
  motor.initFOC();
#ifndef COGGING_OFF
  cogging.start();
#endif
}
void loop() {
  if (!never) return;
  motor.loopFOC();
  motor.move();
#ifndef COGGING_OFF
  cogging.update();
  motor.feed_forward_current.q = cogging.compensation();
#endif
}
