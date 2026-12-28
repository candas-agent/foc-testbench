// BLDCDriver6PWM of SimpleFOC with a lighter setPwm() for the STM32, library not modified (simplefoc-work #134).
// The phase voltages are converted to timer ticks with one product each and limited as integers, then written straight to the
// compare registers. Only for six PWM outputs of one timer (complementary outputs); any other wiring uses the library's setPwm().
// Differences with the library: dc_a, dc_b, dc_c are not updated; the PWM period is read once, at init().
#pragma once
#include <SimpleFOC.h>
#include "drivers/hardware_specific/stm32/stm32_mcu.h"

class FastDriver6PWM : public BLDCDriver6PWM {
 public:
  using BLDCDriver6PWM::BLDCDriver6PWM;

  int init() override {
    const int ok = BLDCDriver6PWM::init();
    if (ok) attach();
    return ok;
  }

  // keeps the registers and the period of the timer configured in params. False: the library's setPwm() is used
  bool attach() {
    STM32DriverParams* p = (STM32DriverParams*)params;
    timer = nullptr;
    if (p->interface_type != _HARDWARE_6PWM || p->num_timers != 1) return false;
    TIM_TypeDef* t = p->timers_handle[0]->Instance;
    all_outputs = 0;
    for (int i = 0; i < 3; i++) {
      if (p->channels[2 * i] < 1 || p->channels[2 * i] > 4) return false;
      ccr[i] = &t->CCR1 + (p->channels[2 * i] - 1);
      high[i] = p->llchannels[2 * i];  // bits of the CCER register
      low[i] = p->llchannels[2 * i + 1];
      all_outputs |= high[i] | low[i];
    }
    period = t->ARR + 1;
    timer = t;
    return true;
  }

  void setPwm(float Ua, float Ub, float Uc) override {
    if (!timer) return BLDCDriver6PWM::setPwm(Ua, Ub, Uc);
    int32_t ticks[3] = {0, 0, 0};
    if (voltage_power_supply > 0) {
      const float ticks_per_volt = period / voltage_power_supply;
      const int32_t most = voltage_limit < voltage_power_supply ? (int32_t)(voltage_limit * ticks_per_volt) : (int32_t)period;
      ticks[0] = limited(Ua * ticks_per_volt, most);
      ticks[1] = limited(Ub * ticks_per_volt, most);
      ticks[2] = limited(Uc * ticks_per_volt, most);
    }
    uint32_t outputs = 0;
    for (int i = 0; i < 3; i++) {
      const PhaseState s = phase_state[i];
      if (s == PhaseState::PHASE_OFF) ticks[i] = 0;
      else outputs |= s == PhaseState::PHASE_HI ? high[i] : s == PhaseState::PHASE_LO ? low[i] : high[i] | low[i];
    }
    LL_TIM_DisableUpdateEvent(timer);  // the three phases change in the same PWM period
    const uint32_t ccer = timer->CCER, wanted = (ccer & ~all_outputs) | outputs;
    if (ccer != wanted) timer->CCER = wanted;
    *ccr[0] = ticks[0];
    *ccr[1] = ticks[1];
    *ccr[2] = ticks[2];
    LL_TIM_EnableUpdateEvent(timer);
  }

 private:
  static int32_t limited(int32_t t, int32_t most) { return t > most ? (most > 0 ? most : 0) : t < 0 ? 0 : t; }

  TIM_TypeDef* timer = nullptr;
  volatile uint32_t* ccr[3];
  uint32_t high[3], low[3], all_outputs = 0;
  float period = 0;  // [ticks]
};
