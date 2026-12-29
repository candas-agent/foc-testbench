// STM32F103 / GD32F103: the library looks up the ADC channel of PA1, then of PA0 (channel 0). NO PERIPHERAL: no PWM, ADC or pin
// is configured. State in the global `pa`, read by tools/pa0_check.py (simplefoc-work #102).
#include <Arduino.h>
#include <SimpleFOC.h>
uint32_t _getADCChannelFromPinMap(PinName pin);  // current_sense/hardware_specific/stm32/stm32_adc_utils.cpp
volatile struct { uint32_t magic, state, pa1, pa0; } pa;  // state: 1 asks for PA1, 2 asks for PA0, 3 has both
void setup() {
  pa.magic = 0;
  pa.pa1 = pa.pa0 = 0xffffffff;
  pa.state = 1;
  pa.magic = 0x5041300A;
  pa.pa1 = _getADCChannelFromPinMap(PA_1);
  pa.state = 2;
  pa.pa0 = _getADCChannelFromPinMap(PA_0);
  pa.state = 3;
}
void loop() {}
