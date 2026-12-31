// The B-G431B-ESC1 board for FocSystem.h: its driver and current sense with their pins and gain, and its supply voltage, measured.
// The library is not changed. Trial, simulation only (Candas1/simplefoc-work#147).
//
//   Esc1Board board;                                 // global, before the FocSystem
//   FocSystem foc(motor, board, Serial);             // in place of the driver; no linkCurrentSense()
//   board.driver, board.current_sense                // for their settings (pwm_frequency, dead_zone, voltage_limit...)
#pragma once
#include "FocSystem.h"

#ifndef ARDUINO_B_G431B_ESC1
#error "Esc1Board.h: only for the board B-G431B-ESC1 (disco_b_g431b_esc1)"
#endif

class Esc1Board : public FocBoard {
 public:
  BLDCDriver6PWM driver = BLDCDriver6PWM(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
  // op-amps x16 behind the resistors of the board: as in the example of the library
  LowsideCurrentSense current_sense = LowsideCurrentSense(shunt, amp_gain, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);

  Esc1Board() {
    // 3S to 6S batteries: 9 to 25.2 V; a little more on each side
    supply_min = 8;
    supply_max = 28;
    current_sense.skip_align = true;  // which amplifier is on which phase, and its sign, are known
  }

  BLDCDriver& boardDriver() override { return driver; }
  LowsideCurrentSense& boardCurrentSense() override { return current_sense; }
  float currentGain() override { return 1.0f / shunt / amp_gain; }

  float supplyVoltage() override {
    const float divider = 187.0f / 18.0f;  // 169 k over 18 k
    // once started the current sense owns the ADC, and converts this pin too: analogRead() would stop it
    if (current_sense.initialized) return _readADCVoltageLowSide(A_VBUS, current_sense.params) * divider;
    uint32_t sum = 0;  // not analogRead(): its resolution is a setting of the program
    for (int k = 0; k < 16; k++) sum += adc_read_value(digitalPinToPinName(A_VBUS), 12);
    return sum / 16.0f * (3.3f / 4096.0f) * divider;
  }

 private:
  static constexpr float shunt = 0.003f, amp_gain = -64.0f / 7.0f;  // [Ohm], the sign is the one of the wiring
};
