// LowsideCurrentSense of SimpleFOC with a lighter getPhaseCurrents() for the STM32F1, library not modified (simplefoc-work #134).
// The library looks for the pin in a list, converts the ADC value to volts, subtracts the zero, then multiplies by the gain, in
// float. Here the zero is subtracted from the ADC value as integers and one product gives the amperes. raw16() gives the current
// without any float. The zero is rounded to 1/16 ADC step. Other families, or init() failed: the library's function is used.
#pragma once
#include <SimpleFOC.h>
#include "fast_units.h"
#if defined(STM32F1xx)
#include "current_sense/hardware_specific/stm32/stm32_mcu.h"
#include "current_sense/hardware_specific/stm32/stm32_adc_utils.h"
extern uint32_t adc_val[5][4];  // values kept by the ADC interrupt of the library
extern Stm32AdcInterruptConfig adc_interrupt_config[5];
#endif

class FastLowsideCurrentSense : public LowsideCurrentSense, public fastfoc::RawCurrents {
 public:
  using LowsideCurrentSense::LowsideCurrentSense;

  int init() override {
    const int ok = LowsideCurrentSense::init();
    if (ok) attach();
    return ok;
  }

  // the library can swap the pins and invert the gains between two readings of this function
  int driverAlign(float voltage, bool modulation_centered = false) override {
    attached = false;
    const int r = LowsideCurrentSense::driverAlign(voltage, modulation_centered);
    attach();
    return r;
  }

  // keeps the address of each ADC value, its zero and its gain. False: the library's getPhaseCurrents() is used
  bool attach() {
    attached = false;
#if defined(STM32F1xx)
    if (!params) return false;
    const Stm32CurrentSenseParams* p = (const Stm32CurrentSenseParams*)params;
    const int adc = _adcToIndex(p->adc_handle);
    const volatile uint32_t* values = adc_interrupt_config[adc].use_adc_interrupt ? adc_val[adc] : &p->adc_handle->Instance->JDR1;
    const int pins[3] = {pinA, pinB, pinC};
    const float gains[3] = {gain_a, gain_b, gain_c}, zeros[3] = {offset_ia, offset_ib, offset_ic};
    for (int i = 0; i < 3; i++) {
      source[i] = nullptr;
      if (!_isset(pins[i])) continue;
      for (int n = 0, rank = 0; n < 3; n++) {
        if (p->pins[n] == pins[i]) { source[i] = values + rank; break; }
        if (_isset(p->pins[n])) rank++;
      }
      if (!source[i]) return false;
      zero16[i] = (int32_t)(zeros[i] / p->adc_voltage_conv * 16.0f + 0.5f);
      amps16[i] = p->adc_voltage_conv * gains[i] / 16.0f;
      used_gain[i] = gains[i];
      used_zero[i] = zeros[i];
    }
    attached = true;
#endif
    return attached;
  }

  // no more check of the zeros and gains in getPhaseCurrents(): call attach() after a change of offset_i* or gain_*
  void fixCalibration() { attach(); fixed_calibration = true; }

  PhaseCurrent_s getPhaseCurrents() override {
    if (attached && !fixed_calibration && changed()) attach();
    if (!attached) return LowsideCurrentSense::getPhaseCurrents();
    PhaseCurrent_s i;
    i.a = source[0] ? raw16(0) * amps16[0] : 0;
    i.b = source[1] ? raw16(1) * amps16[1] : 0;
    i.c = source[2] ? raw16(2) * amps16[2] : 0;
    return i;
  }

  // only after attach() returned true and if the phase is measured: current in 1/16 ADC step (sign of the ADC, not of the gain)
  int32_t raw16(int phase) const { return (int32_t)(*source[phase] << 4) - zero16[phase]; }
  float ampsPerRaw16(int phase) const override { return amps16[phase]; }
  // for FastBLDCMotor: phases A and B only
  bool rawReady() const override { return attached && source[0] && source[1] && !source[2]; }
  void readRaw16(int32_t* a, int32_t* b) const override { *a = raw16(0); *b = raw16(1); }
  bool refreshCalibration() override {
    if (!attached || !changed()) return false;
    noInterrupts();  // the zeros are used in the interrupt
    attach();
    interrupts();
    return true;
  }
  bool measured(int phase) const { return attached && source[phase]; }

 private:
  // compared as bits: a float compare, or memcmp(), costs more than the reading itself without FPU
  static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
  static bool same(float a, float b) { return bits(a) == bits(b); }
  bool changed() const {
    return (source[0] && !(same(offset_ia, used_zero[0]) && same(gain_a, used_gain[0]))) ||
           (source[1] && !(same(offset_ib, used_zero[1]) && same(gain_b, used_gain[1]))) ||
           (source[2] && !(same(offset_ic, used_zero[2]) && same(gain_c, used_gain[2])));
  }

  const volatile uint32_t* source[3] = {nullptr, nullptr, nullptr};
  int32_t zero16[3] = {0, 0, 0};
  float amps16[3] = {0, 0, 0}, used_gain[3] = {0, 0, 0}, used_zero[3] = {0, 0, 0};
  bool attached = false, fixed_calibration = false;
};
