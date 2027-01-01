// Does the library compile for an STM32F3? (Candas1/simplefoc-work#150) Build only, no board.
#include <SimpleFOC.h>
BLDCMotor motor(7);
BLDCDriver3PWM driver(PA8, PA9, PA10);
void setup() { driver.init(); motor.linkDriver(&driver); motor.init(); }
void loop() { motor.loopFOC(); motor.move(); }
