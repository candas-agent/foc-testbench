// Experimental FOC firmware for hoverboard boards without FPU (STM32F103 / GD32F103), all in integers.
// From the ADC codes to the timer compare values nothing is converted to amps, volts or radians, and nothing is a
// float. The scales are in fixed.h. This file knows no register: the board file gives the ADC codes and the hall
// levels to fastStep() at each PWM period and writes the three compare values it returns.
//
//   fastStep()   every PWM period: hall angle, currents, Clarke, Park, two PI, inverse Park, space vector PWM,
//                over-current cut. Every `slow_every` periods it also runs slowStep().
//   slowStep()   wheel speed, speed PI, speed limit.
//   Settings     in mA, mV, mrad/s..., converted once by configure().
#pragma once
#include "fixed.h"
#include "hall.h"

namespace ifoc {

enum Mode : uint8_t { MODE_VOLTAGE, MODE_CURRENT, MODE_SPEED };
// FAULT_OFFSET: the zero of a current is far from the middle of the ADC (amplifier or wiring fault)
enum Fault : uint8_t { FAULT_NONE = 0, FAULT_OVERCURRENT = 1, FAULT_HALL = 2, FAULT_SETTINGS = 4, FAULT_OFFSET = 8 };

struct Settings {
  // board
  int32_t pwm_period = 2000;          // [timer ticks] compare value of 100 % duty (center aligned 16 kHz at 64 MHz)
  int32_t control_hz = 16000;         // [Hz] rate of fastStep()
  int32_t bus_mV = 26000;             // [mV] supply voltage
  int32_t adc_uA_per_code_a = -29841; // [uA per ADC code] phase A, signed (inverting amplifier: negative)
  int32_t adc_uA_per_code_b = -28270; // [uA per ADC code] phase B
  int32_t slow_every = 16;            // [periods] slowStep() once every so many fastStep()
  bool slow_in_fast_step = true;      // false: fastStep() does not call slowStep(), the board file calls it at that rate
  // motor and sensor
  int32_t pole_pairs = 15;
  int32_t hall_lower[8] = {HALL_UNUSED, HALL_UNUSED, HALL_UNUSED, HALL_UNUSED, HALL_UNUSED, HALL_UNUSED, HALL_UNUSED, HALL_UNUSED};
  int32_t angle_lead_x16 = 24;        // [periods x 16], 0 to 127: the angle is taken this far ahead (time from the sample to the
                                      // middle of the PWM period that applies the result: 1.5)
  // current loop
  int32_t cur_kp_mV_per_A = 250;      // [mV / A]
  int32_t cur_ki_V_per_As = 100;      // [V / (A s)]
  int32_t cur_filter_us = 0;          // [us] time constant of the filter on the d and q currents, 0: none
  int32_t voltage_limit_mV = 15000;   // [mV] limit of the d and of the q voltage
  int32_t current_limit_mA = 4000;    // [mA] limit of the q current target
  int32_t trip_mA = 12000;            // [mA] a phase current above it during trip_periods: outputs off
  int32_t trip_periods = 3;
  int32_t hall_fault_periods = 160;   // [periods] in a row with a code the halls cannot give: outputs off (10 ms)
  // speed loop (mechanical speed of the wheel)
  int32_t speed_kp_mA_per_rad_s = 600;   // [mA / (rad/s)]
  int32_t speed_ki_mA_per_rad = 5000;    // [mA / rad]
  int32_t speed_filter_ms = 20;          // [ms] time constant of the filter on the measured speed
  int32_t speed_limit_mrad_s = 0;        // [mrad/s] in current mode the torque falls to zero between this speed and
                                         // 1.25 x it, 0: no limit
  // offsets
  int32_t offset_periods_log2 = 11;   // the zero of the currents is the mean of 2^n periods at 50 % duty (2048: 128 ms)
};

// Space vector PWM. alpha, beta: voltage vector in volt_t; top: bus voltage in volt_t; compare: timer ticks.
void spaceVector(volt_t alpha, volt_t beta, int32_t top, int32_t compare[3]);

class Controller {
 public:
  // Converts the settings. false: a setting does not fit the integer ranges (fault FAULT_SETTINGS, outputs stay off).
  bool configure(const Settings& s);

  // Outputs on at 50 % duty while the zero of the currents is measured, then control. The motor must be at rest.
  void enable(int hall_code);
  void disable() { enabled_ = false; }
  bool enabled() const { return enabled_; }
  bool ready() const { return enabled_ && offset_left_ == 0; }
  uint8_t fault = FAULT_NONE;
  void clearFault() { fault &= FAULT_SETTINGS; }

  // Targets, in physical units; they can be set at any time.
  void setMode(Mode m);
  void setVoltage_mV(int32_t q, int32_t d = 0);
  void setCurrent_mA(int32_t q, int32_t d = 0);
  void setSpeed_mrad_s(int32_t w);

  // One PWM period. adc_a, adc_b: ADC codes of the phase currents sampled with the low sides on; hall_code: the three
  // hall levels; compare: the three timer compare values to apply (0..pwm_period). false: outputs must be off.
  bool fastStep(int32_t adc_a, int32_t adc_b, int hall_code, int32_t compare[3]);
  void slowStep();

  // What the controller sees, in physical units (for a console or a log: divisions, not for the fast step).
  int32_t iq_mA() const { return toMilliAmp(iq_); }
  int32_t id_mA() const { return toMilliAmp(id_); }
  int32_t uq_mV() const { return toMilliVolt(uq_); }
  int32_t ud_mV() const { return toMilliVolt(ud_); }
  int32_t speed_mrad_s() const;
  angle_t angle() const { return angle_; }

  // internal values, in their scales (tests, traces)
  cur_t iq_ = 0, id_ = 0;              // measured (after the filter when there is one)
  cur_t iq_target_ = 0, id_target_ = 0;
  volt_t uq_ = 0, ud_ = 0;
  speed_t speed_ = 0;                  // filtered, electrical, signed
  angle_t angle_ = 0;
  int32_t offset_a_ = 2048 * CUR_PER_CODE, offset_b_ = 2048 * CUR_PER_CODE;  // [cur_t] zero of each phase
  HallAngle hall;

 private:
  int32_t toMilliAmp(cur_t i) const { return (int32_t)((int64_t)i * uA_per_cur_ / 1000); }
  int32_t toMilliVolt(volt_t u) const { return (int32_t)((int64_t)u * bus_mV_ / top_); }
  cur_t fromMilliAmp(int32_t mA) const { return (cur_t)limitWide((int64_t)mA * 1000 / uA_per_cur_, COMMAND_MAX); }
  volt_t fromMilliVolt(int32_t mV) const { return (volt_t)limitWide((int64_t)mV * top_ / bus_mV_, COMMAND_MAX); }
  void resetLoops();

  bool enabled_ = false;
  Mode mode_ = MODE_CURRENT;
  // converted settings
  int32_t top_ = 16000;                // [volt_t] bus voltage = 100 % duty
  int32_t bus_mV_ = 26000;
  int32_t uA_per_cur_ = 3730;          // [uA] of one cur_t unit
  int32_t sign_a_ = 1;                 // +1 or -1: polarity of the current amplifiers
  int32_t gain_b_q14_ = 16384;         // phase B code -> phase A scale, signed, x 16384
  Gain kp_, ki_;                       // cur_t error -> volt_t; ki_ per period, result x 4096
  static const int32_t LEAD_X16_MAX = 127;      // fastest hall speed (65535 x 256) x lead fits in 32 bit
  static const int32_t COMMAND_MAX = 1 << 30;   // larger commands are cut there before going to 32 bit
  static const int32_t OFFSET_MAX_CODES = 400;  // the zero of a current must be within this of the ADC middle
  int32_t filter_q12_ = 4096;          // share of the new sample in the filtered current, x 4096 (4096: no filter)
  volt_t u_limit_ = 0;
  cur_t i_limit_ = 0, i_trip_ = 0;
  int32_t trip_periods_ = 3, lead_x16_ = 24, slow_every_ = 16, hall_fault_periods_ = 160;
  uint32_t bad_codes_seen_ = 0;
  int32_t bad_run_ = 0;
  int32_t speed_per_rad_s_x1024_ = 0;  // speed_t units of 1 rad/s of the wheel, x 1024
  Gain speed_kp_, speed_ki_;           // speed_t error -> cur_t; speed_ki_ per slow step, result x 65536
  int32_t speed_filter_q12_ = 4096;
  speed_t speed_limit_ = 0;
  int32_t offset_log2_ = 11;
  // targets and states
  volt_t uq_target_ = 0, ud_target_ = 0;
  cur_t iq_user_ = 0;
  speed_t speed_target_ = 0;
  int32_t iq_filter_ = 0, id_filter_ = 0;      // [cur_t x 4096]
  int32_t q_integral_ = 0, d_integral_ = 0;    // [volt_t x 4096]
  int32_t speed_integral_ = 0;                 // [cur_t x 65536]
  int32_t speed_filter_ = 0;                   // [speed_t x 16]
  int32_t trip_count_ = 0, slow_count_ = 0;
  bool slow_in_fast_ = true;
  int32_t offset_left_ = 0, offset_sum_a_ = 0, offset_sum_b_ = 0;
};

}  // namespace ifoc
