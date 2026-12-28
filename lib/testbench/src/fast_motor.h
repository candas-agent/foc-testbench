// BLDCMotor of SimpleFOC with the current loop in integers when its driver, current sense and sensor allow it (fast_units.h).
// Library not modified, same settings, same Commander, same modes: exploration of simplefoc-work #134, never tried on a motor.
//
//   motor.linkDriver(&driver); motor.linkCurrentSense(&current_sense); motor.linkSensor(&sensor);   // as usual
//   motor.useIntegers(&driver, &current_sense, &sensor);                                            // the same objects
//
// loopFOC() then works in integers for: foc_current (two sensors, PI without derivative and ramp) and voltage, closed loop, sine
// PWM or SVPWM, if the sampling time Ts of the current PIs and filters is set (SIMPLEFOC_FOC_INTERRUPT sets it). In any other
// case it is the library's loopFOC(). integers() tells which one runs.
// The settings stay the library's variables, in float, that Commander writes directly: move() compares them with a copy, converts
// them if one has changed, and gives the whole new set to loopFOC() at once. The targets are converted at each move().
// current, voltage and electrical_angle are only for the display: move() updates them once every display_every calls.
//
// setMoveRate(1000), after initFOC(): move() can be called as often as wanted, it works 1000 times per second, counted by the
// interrupt, and its PIDs and filters get this fixed sampling time.
#pragma once
#include "fast_units.h"

class FastBLDCMotor : public BLDCMotor {
 public:
  using BLDCMotor::BLDCMotor;

  void useIntegers(fastfoc::TicksOutput* ticks, fastfoc::RawCurrents* currents, fastfoc::IntegerAngle* angle) {
    out = ticks; in = currents; position = angle;
  }
  bool integers() const { return active != nullptr; }
  const fastfoc::FastUnits& units() const { return scale; }

  int display_every = 10;                           // [move()]
  // false: loopFOC() does not run in the interrupt, each move() works, as in the library
  bool setMoveRate(float hertz) {
#ifdef SIMPLEFOC_FOC_INTERRUPT
    if (!foc_interrupt_attached || !(hertz > 0) || driver->pwm_frequency <= 0) return false;
    const float period = (float)foc_interrupt_every / driver->pwm_frequency;
    const int32_t every = fastfoc::FastUnits::rounded(1 / (hertz * period));
    move_every = every < 1 ? 1 : every;
    move_due = fast_loops;
    motion_downsample = 0;
    PID_velocity.Ts = LPF_velocity.Ts = P_angle.Ts = LPF_angle.Ts = move_every * period;
    return true;
#else
    return false;
#endif
  }

  void enable() override { clearLoops(); BLDCMotor::enable(); }

  void loopFOC() override {
#ifdef SIMPLEFOC_FOC_INTERRUPT
    if (foc_interrupt_running) fast_loops++;
#endif
    const Set* s = active;
    if (!s) { BLDCMotor::loopFOC(); return; }
#ifdef SIMPLEFOC_FOC_INTERRUPT
    if (foc_interrupt_attached && !foc_interrupt_running) return;
#endif
    if (motor_status == FOCMotorStatus::motor_calibrating) return;
    const uint16_t turned = position->electricalPosition();
    if (!enabled) return;
    fastStep(*s, turned);
  }

  void move(float new_target = NOT_SET) override {
    if (move_every) {
      const int32_t late = (int32_t)(fast_loops - move_due);
      if (late < 0) { if (_isset(new_target)) target = new_target; return; }
      move_due += late < move_every ? move_every : late + move_every;  // the mean rate is exact, unless loop() was blocked
    }
    if (motion_cnt < motion_downsample) { BLDCMotor::move(new_target); return; }
    if (active) {                                   // loopFOC() did not
      sensor->update();
      if (++shown >= display_every) { shown = 0; display(); }
    }
    BLDCMotor::move(new_target);
    if (out) takeSettings();
  }

 private:
  struct Set {                                      // everything loopFOC() needs, converted
    fastfoc::Gain kp_q, ki_q, kp_d, ki_d;           // ki: error of two steps -> voltage x 4096
    int32_t filter_q, filter_d;                     // part of the new sample, x 16384
    int32_t limit_q, limit_d;                       // [voltage] of the PIs
    int32_t top;                                    // [voltage] driver limit
    int32_t gain_b, sign_a, volt_shift;             // phase B -> unit of phase A, x 16384
    int32_t direction, zero;                        // [angle]
    bool current_loop, svpwm, centered;
  };
  static const int32_t VOLT_MOST = 22000;           // |u| of each axis, feed forward included

  void fastStep(const Set& s, uint16_t turned) {
    using namespace fastfoc;
    angle = (uint16_t)((s.direction < 0 ? -(int32_t)turned : turned) - s.zero);
    const int32_t sn = sineOf(angle), cs = cosineOf(angle);
    int32_t uq, ud;
    if (s.current_loop) {
      int32_t raw_a, raw_b;
      in->readRaw16(&raw_a, &raw_b);
      const int32_t ia = limit((raw_a * s.sign_a) >> 1, 16383), ib = limit(((raw_b >> 1) * s.gain_b + 8192) >> 14, 16383);
      const int32_t beta = mulQ15(ia + 2 * ib, 18919);  // / sqrt(3)
      filtered_q += (dotQ15(beta, cs, -ia, sn) - iq) * s.filter_q;
      filtered_d += (dotQ15(ia, cs, beta, sn) - id) * s.filter_d;
      iq = (filtered_q + 8192) >> 14;
      id = (filtered_d + 8192) >> 14;
      const int32_t eq = target_iq - iq, ed = target_id - id;
      integral_q = limit(integral_q + s.ki_q(eq + last_eq), s.limit_q << 12);
      integral_d = limit(integral_d + s.ki_d(ed + last_ed), s.limit_d << 12);
      last_eq = eq; last_ed = ed;
      uq = limit(s.kp_q(eq) + ((integral_q + 2048) >> 12), s.limit_q) + forward_q;
      ud = limit(s.kp_d(ed) + ((integral_d + 2048) >> 12), s.limit_d) + forward_d;
    } else {
      uq = target_uq + forward_q;
      ud = forward_d;
    }
    uq = limit(uq, VOLT_MOST); ud = limit(ud, VOLT_MOST);
    voltage_q = uq; voltage_d = ud;
    // inverse Park and Clarke, then the three phases placed between 0 and the driver limit
    const int32_t alpha = dotQ15(ud, cs, -uq, sn), x = mulQ15(dotQ15(ud, sn, uq, cs), 28378), half = alpha >> 1;
    const int32_t a = alpha, b = x - half, c = -x - half;
    int32_t shift = s.top >> 1;
    if (s.svpwm || !s.centered) {
      const int32_t low = a < b ? (a < c ? a : c) : (b < c ? b : c), high = a > b ? (a > c ? a : c) : (b > c ? b : c);
      shift = s.centered ? (s.top - low - high) >> 1 : -low;
    }
    out->setTicks((a + shift) >> s.volt_shift, (b + shift) >> s.volt_shift, (c + shift) >> s.volt_shift);  // limits included
  }

  void clearLoops() {
    filtered_q = filtered_d = iq = id = last_eq = last_ed = integral_q = integral_d = 0;
  }
  void display() {
    if (active->current_loop) { current.q = scale.toAmps(iq); current.d = scale.toAmps(id); }
    voltage.q = scale.toVolts(voltage_q); voltage.d = scale.toVolts(voltage_d);
    electrical_angle = fastfoc::FastUnits::toRadians(angle);
  }

  // ---------- in the main loop
  static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
  enum { WATCHED = 25 };
  void takeSettings() {
    const bool new_calibration = in && in->refreshCalibration();
    const uint32_t now[WATCHED] = {                 // bits: comparing floats is slow without FPU
      bits(PID_current_q.P), bits(PID_current_q.I), bits(PID_current_q.D), bits(PID_current_q.output_ramp), bits(PID_current_q.limit), bits(PID_current_q.Ts),
      bits(PID_current_d.P), bits(PID_current_d.I), bits(PID_current_d.D), bits(PID_current_d.output_ramp), bits(PID_current_d.limit), bits(PID_current_d.Ts),
      bits(LPF_current_q.Tf), bits(LPF_current_q.Ts), bits(LPF_current_d.Tf), bits(LPF_current_d.Ts), bits(zero_electric_angle),
      bits(driver->voltage_limit), bits(driver->voltage_power_supply),
      (uint32_t)torque_controller, (uint32_t)controller, (uint32_t)foc_modulation, (uint32_t)modulation_centered, (uint32_t)sensor_direction,
      (uint32_t)motor_status * 4 + (out->ticksReady() ? 2 : 0) + (in && in->rawReady() ? 1 : 0)};
    bool changed = new_calibration;
    for (int i = 0; i < WATCHED; i++) if (now[i] != seen[i]) changed = true;
    if (changed) {
      memcpy(seen, now, sizeof(now));
      Set* next = active == &sets[0] ? &sets[1] : &sets[0];
      fastfoc::FastUnits next_scale;
      const bool ok = convert(next, next_scale);
      const bool same_scale = active && ok && next_scale.amps == scale.amps && next_scale.volts == scale.volts;
      noInterrupts();                               // the state and the settings change together
      if (!same_scale) {
        if (active) toLibrary();
        scale = next_scale;
        if (ok) { fromLibrary(); convertTargets(true); }
      }
      active = ok ? next : nullptr;
      interrupts();
#ifdef SIMPLEFOC_FOC_INTERRUPT
      foc_interrupt_uses_sensor = !ok;
#endif
      if (ok) loopfoc_time_us = (uint32_t)(PID_current_q.Ts * 1e6f + 0.5f);
    }
    if (active) convertTargets(changed);
  }
  void convertTargets(bool all) {                   // what loopFOC() of the library does with them
    if (torque_controller == TorqueControlType::voltage)
      target_uq = scale.fromVolts(_constrain(current_sp, -voltage_limit, voltage_limit));
    else
      target_iq = scale.fromAmps(_constrain(current_sp, -current_limit, current_limit) + feed_forward_current.q);
    const uint32_t now[3] = {bits(feed_forward_current.d), bits(feed_forward_voltage.q), bits(feed_forward_voltage.d)};
    if (!all && now[0] == forward[0] && now[1] == forward[1] && now[2] == forward[2]) return;
    memcpy(forward, now, sizeof(now));
    target_id = scale.fromAmps(feed_forward_current.d);
    forward_q = scale.fromVolts(feed_forward_voltage.q);
    forward_d = scale.fromVolts(feed_forward_voltage.d);
  }

  bool convert(Set* s, fastfoc::FastUnits& scale) {
    using namespace fastfoc;
    if (!in || !position || !out->ticksReady() || motor_status != FOCMotorStatus::motor_ready) return false;
    if (controller == MotionControlType::angle_openloop || controller == MotionControlType::velocity_openloop) return false;
    if (foc_modulation != FOCModulationType::SinePWM && foc_modulation != FOCModulationType::SpaceVectorPWM) return false;
    s->current_loop = torque_controller == TorqueControlType::foc_current;
    if (!s->current_loop && torque_controller != TorqueControlType::voltage) return false;
    out->refreshLimits();
    const float ts = PID_current_q.Ts;
    if (!_isset(ts) || !(ts > 0) || driver->voltage_limit > driver->voltage_power_supply) return false;
    if (!in->rawReady() || !scale.set(in->ampsPerRaw16(0), out->periodTicks(), driver->voltage_power_supply)) return false;
    position->setPeriod(ts);
    s->svpwm = foc_modulation == FOCModulationType::SpaceVectorPWM;
    s->centered = modulation_centered;
    s->volt_shift = scale.volt_shift;
    s->top = scale.fromVolts(driver->voltage_limit);
    s->direction = sensor_direction;
    s->zero = FastUnits::fromRadians(zero_electric_angle);
    const float gain_b = in->ampsPerRaw16(1) / fabsf(in->ampsPerRaw16(0)) * 16384.0f;
    if (!(fabsf(gain_b) < 32768.0f)) return false;
    s->gain_b = FastUnits::rounded(gain_b);
    s->sign_a = in->ampsPerRaw16(0) < 0 ? -1 : 1;
    if (!s->current_loop) return true;
    if (PID_current_d.Ts != ts || LPF_current_q.Ts != ts || LPF_current_d.Ts != ts) return false;
    return convertAxis(scale, PID_current_q, LPF_current_q, &s->kp_q, &s->ki_q, &s->filter_q, &s->limit_q) &&
           convertAxis(scale, PID_current_d, LPF_current_d, &s->kp_d, &s->ki_d, &s->filter_d, &s->limit_d);
  }
  bool convertAxis(const fastfoc::FastUnits& scale, const PIDController& pid, const LowPassFilter& filter, fastfoc::Gain* kp, fastfoc::Gain* ki, int32_t* part, int32_t* lim) {
    if (pid.D != 0 || (_isset(pid.output_ramp) && pid.output_ramp > 0)) return false;
    const float gain = scale.amps * scale.volts_inv;
    *lim = _isset(pid.limit) ? scale.fromVolts(fabsf(pid.limit)) : 16384;
    if (!(filter.Tf >= 0)) return false;
    *part = fastfoc::FastUnits::rounded(16384.0f * filter.Ts / (filter.Tf + filter.Ts));
    return *part > 0 && fastfoc::makeGain(pid.P * gain, 14, kp) && fastfoc::makeGain(pid.I * pid.Ts * 0.5f * gain * 4096.0f, 13, ki);
  }

  // the integrals and the filters go on when the calculation changes: a lost integral would be a jump of the voltage
  struct PidState : PIDController {
    static float& integral(PIDController& p) { return p.*(&PidState::integral_prev); }
    static float& error(PIDController& p) { return p.*(&PidState::error_prev); }
    static float& output(PIDController& p) { return p.*(&PidState::output_prev); }
  };
  struct FilterState : LowPassFilter {
    static float& value(LowPassFilter& f) { return f.*(&FilterState::y_prev); }
  };
  void fromLibrary() {
    iq = scale.fromAmps(FilterState::value(LPF_current_q)); id = scale.fromAmps(FilterState::value(LPF_current_d));
    filtered_q = iq * 16384; filtered_d = id * 16384;
    integral_q = scale.fromVolts(PidState::integral(PID_current_q)) * 4096; integral_d = scale.fromVolts(PidState::integral(PID_current_d)) * 4096;
    last_eq = scale.fromAmps(PidState::error(PID_current_q)); last_ed = scale.fromAmps(PidState::error(PID_current_d));
  }
  void toLibrary() {
    FilterState::value(LPF_current_q) = scale.toAmps(iq); FilterState::value(LPF_current_d) = scale.toAmps(id);
    PidState::integral(PID_current_q) = scale.toVolts(integral_q) / 4096; PidState::integral(PID_current_d) = scale.toVolts(integral_d) / 4096;
    PidState::error(PID_current_q) = scale.toAmps(last_eq); PidState::error(PID_current_d) = scale.toAmps(last_ed);
    PidState::output(PID_current_q) = scale.toVolts(voltage_q); PidState::output(PID_current_d) = scale.toVolts(voltage_d);
  }

  fastfoc::TicksOutput* out = nullptr;
  fastfoc::RawCurrents* in = nullptr;
  fastfoc::IntegerAngle* position = nullptr;
  fastfoc::FastUnits scale;
  Set sets[2];
  const Set* volatile active = nullptr;             // nullptr: the library's loopFOC()
  uint32_t seen[WATCHED] = {}, forward[3] = {};
  volatile uint32_t fast_loops = 0;                 // counted by the interrupt
  uint32_t move_due = 0;
  int32_t move_every = 0;                           // [fast loops], 0: each call of move()
  int shown = 0;
  volatile int32_t target_iq = 0, target_id = 0, target_uq = 0, forward_q = 0, forward_d = 0;
  // state of the fast loop
  int32_t filtered_q = 0, filtered_d = 0;           // [current x 16384]
  int32_t iq = 0, id = 0, last_eq = 0, last_ed = 0;
  int32_t integral_q = 0, integral_d = 0;           // [voltage x 4096]
  int32_t voltage_q = 0, voltage_d = 0;
  uint16_t angle = 0;
};
