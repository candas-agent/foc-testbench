// Build only: does the library compile for this board, current sense included (platformio.ini, boardcheck_* envs).
#include <SimpleFOC.h>

BLDCMotor motor(7);
BLDCDriver3PWM driver(9, 5, 6, 8);
InlineCurrentSense sense(0.01f, 50.0f, A0, _NC, A3);

PhaseCurrent_s readCurrents() { return {0, 0, 0}; }
GenericCurrentSense generic(readCurrents);

void setup() {
  driver.init();
  motor.linkDriver(&driver);
  sense.linkDriver(&driver);
  sense.init();
  generic.phases = CurrentPhases::PhasesAC;
  motor.linkCurrentSense(&sense);
  motor.init();
}

void loop() { motor.loopFOC(); motor.move(0); }
