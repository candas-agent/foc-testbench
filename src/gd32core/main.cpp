// Does a program that uses MagneticSensorPWM link with the GD32 Arduino core? (Candas1/simplefoc-work#150)
// api/Common.h of the core declares pulseIn() for C, wiring_pulse.cpp defines another function, with other types.
// gd32core_pwmsensor: as a user writes it, the link is expected to fail; gd32core_pwmsensor_shim: with the missing function added.
#include <SimpleFOC.h>
#ifdef PULSE_IN_SHIM
uint32_t pulseIn(uint32_t pin, uint32_t state, uint32_t timeout);
extern "C" unsigned long pulseIn(pin_size_t pin, uint8_t state, unsigned long timeout) {
  return pulseIn((uint32_t)pin, (uint32_t)state, (uint32_t)timeout);
}
#endif
MagneticSensorPWM sensor(PA0, 4, 904);
void setup() { sensor.init(); }
void loop() { sensor.update(); }
