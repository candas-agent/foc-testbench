// Compilation and size of the MotorCharacteriser of the drivers library (Candas1/simplefoc-work#139). NOT for a bench run:
// the pins are those of no board, so nothing is started. MOTORCHAR_OFF: the same program without the measurement, for the difference.
#include <Arduino.h>
#include <SimpleFOC.h>
#include "utilities/motorcharacteriser/MotorCharacteriser.h"

volatile bool never = false;
#ifdef MOTORCHAR_STEPPER
StepperMotor motor = StepperMotor(50);
StepperDriver4PWM driver = StepperDriver4PWM(PA8, PA9, PA10, PA11, PB12);
InlineCurrentSense current_sense = InlineCurrentSense(0.01f, 50.0f, PA0, PA1);
#else
BLDCMotor motor = BLDCMotor(15);
BLDCDriver3PWM driver = BLDCDriver3PWM(PA8, PA9, PA10, PB12);
LowsideCurrentSense current_sense = LowsideCurrentSense(0.01f, 20.0f, PA0, PA1);
#endif
#if defined(TRIAL_I2C)
MagneticSensorI2C sensor = MagneticSensorI2C(AS5600_I2C);
#elif defined(TRIAL_SPI)
MagneticSensorSPI sensor = MagneticSensorSPI(AS5048_SPI, PB6);
#else
HallSensor sensor = HallSensor(PB6, PB7, PB8, 15);
#endif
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
