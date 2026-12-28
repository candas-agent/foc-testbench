// BLDCDriver6PWM of SimpleFOC with a lighter setPwm() for the STM32, library not modified (simplefoc-work #134).
// The phase voltages are converted to timer ticks with one product each and limited as integers, then written straight to the
// compare registers. Only for six PWM outputs of one timer (complementary outputs); any other wiring uses the library's setPwm().
// Differences with the library: dc_a, dc_b, dc_c are not updated; the PWM period is read once, at init().
#pragma once
#include <SimpleFOC.h>
#include "drivers/hardware_specific/stm32/stm32_mcu.h"
#include "fast_units.h"

class FastDriver6PWM : public BLDCDriver6PWM, public fastfoc::TicksOutput {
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
    period16 = 16 * period;
    timer = t;
    setPhaseState(phase_state[0], phase_state[1], phase_state[2]);
    return true;
  }

  // factor calculated once: call it again after a change of voltage_power_supply or voltage_limit
  void fixSupply() { fixed_supply = false; updateFactor(); fixed_supply = true; }

  void setPhaseState(PhaseState sa, PhaseState sb, PhaseState sc) override {
    BLDCDriver6PWM::setPhaseState(sa, sb, sc);
    outputs = 0;
    for (int i = 0; i < 3; i++) {
      const PhaseState s = phase_state[i];
      if (s != PhaseState::PHASE_OFF) outputs |= s == PhaseState::PHASE_HI ? high[i] : s == PhaseState::PHASE_LO ? low[i] : high[i] | low[i];
    }
    all_on = sa == PhaseState::PHASE_ON && sb == PhaseState::PHASE_ON && sc == PhaseState::PHASE_ON;
  }

  void setPwm(float Ua, float Ub, float Uc) override {
    if (!timer) return BLDCDriver6PWM::setPwm(Ua, Ub, Uc);
    if (!fixed_supply) updateFactor();
    int32_t a = Ua * factor, b = Ub * factor, c = Uc * factor;  // 1/16 tick
    if (center_phases && all_on) {
      const int32_t lowest = a < b ? (a < c ? a : c) : (b < c ? b : c), highest = a > b ? (a > c ? a : c) : (b > c ? b : c);
      const int32_t shift = 8 * most - ((lowest + highest) >> 1);
      a += shift; b += shift; c += shift;
    }
    setTicks(a >> 4, b >> 4, c >> 4);
  }

  // same from compare values, without any float: 0 to periodTicks(). Only if attach() returned true; the limits are those of the
  // last setPwm() or fixSupply()
  void setTicks(int32_t a, int32_t b, int32_t c) override {
    a = limited(a); b = limited(b); c = limited(c);
    if (!all_on) {
      if (phase_state[0] == PhaseState::PHASE_OFF) a = 0;
      if (phase_state[1] == PhaseState::PHASE_OFF) b = 0;
      if (phase_state[2] == PhaseState::PHASE_OFF) c = 0;
    }
    LL_TIM_DisableUpdateEvent(timer);  // the three phases change in the same PWM period
    const uint32_t ccer = timer->CCER, wanted = (ccer & ~all_outputs) | outputs;
    if (ccer != wanted) timer->CCER = wanted;
    *ccr[0] = a;
    *ccr[1] = b;
    *ccr[2] = c;
    LL_TIM_EnableUpdateEvent(timer);
  }

  int32_t periodTicks() const override { return period; }
  bool ticksReady() const override { return timer != nullptr; }
  void refreshLimits() override { if (timer && !fixed_supply) updateFactor(); }

  // true: the driver centres the three phases itself, in ticks (SVPWM). The motor then keeps SinePWM, which saves its search of
  // the lowest and highest voltages in float. The three phases are at 50 % at rest, also in enable()
  bool center_phases = false;

 private:
  void updateFactor() {
    if (voltage_power_supply > 0) {
      factor = period16 / voltage_power_supply;
      most = voltage_limit < voltage_power_supply ? (int32_t)(voltage_limit * factor) >> 4 : period;
      if (most < 0) most = 0;
    } else {
      factor = 0;
      most = 0;
    }
  }
  int32_t limited(int32_t t) const { return t < 0 ? 0 : t > most ? most : t; }

  TIM_TypeDef* timer = nullptr;
  volatile uint32_t* ccr[3];
  uint32_t high[3] = {0, 0, 0}, low[3] = {0, 0, 0}, all_outputs = 0, outputs = 0;
  int32_t period = 0, most = 0;  // [ticks]
  float period16 = 0, factor = 0;  // [1/16 tick], [1/16 tick per volt]
  bool fixed_supply = false, all_on = false;
};
