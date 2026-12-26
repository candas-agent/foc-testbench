// The same controller as src/intfoc, written with floating point in amps, volts and radians: the reference the
// integer firmware is compared with. Same structure, same settings, same hall estimator (counting periods is integer
// by nature); every calculation after it is in double, with the real sine and cosine.
#pragma once
#include <cmath>
#include "../../src/intfoc/intfoc.h"

struct FloatFoc {
  ifoc::Settings s;
  ifoc::HallAngle hall;
  ifoc::Mode mode = ifoc::MODE_CURRENT;
  bool enabled = false;
  int offset_left = 0, slow_count = 0;
  double sum_a = 0, sum_b = 0, off_a = 2048, off_b = 2048;
  double iq = 0, id = 0, uq = 0, ud = 0, iq_target = 0, id_target = 0, iq_user = 0, uq_target = 0, ud_target = 0;
  double fq = 0, fd = 0, int_q = 0, int_d = 0, speed = 0, speed_target = 0, speed_int = 0;  // speed: wheel [rad/s]
  double angle = 0;

  static double lim(double x, double l) { return x > l ? l : x < -l ? -l : x; }
  bool configure(const ifoc::Settings& set) { s = set; return hall.configure(s.hall_lower); }
  void reset() { fq = fd = int_q = int_d = speed_int = 0; if (mode == ifoc::MODE_SPEED) iq_target = 0; }
  void enable(int code) {
    hall.reset(code);
    offset_left = 1 << s.offset_periods_log2;
    sum_a = sum_b = speed = 0;
    reset();
    enabled = true;
  }
  bool ready() const { return enabled && offset_left == 0; }
  void setMode(ifoc::Mode m) { if (m != mode) { mode = m; reset(); } }
  void setVoltage_mV(int q, int d = 0) { uq_target = q * 1e-3; ud_target = d * 1e-3; }
  void setCurrent_mA(int q, int d = 0) {
    iq_user = lim(q * 1e-3, s.current_limit_mA * 1e-3);
    id_target = d * 1e-3;
    if (mode == ifoc::MODE_CURRENT && s.speed_limit_mrad_s == 0) iq_target = iq_user;
  }
  void setSpeed_mrad_s(int w) { speed_target = w * 1e-3; }
  double radPerSecOf(ifoc::speed_t v) const {  // wheel speed of an electrical speed in speed_t
    return v / 256.0 / 65536.0 * 2 * M_PI * s.control_hz / s.pole_pairs;
  }

  void slowStep() {
    const double dt = (double)s.slow_every / s.control_hz;
    speed += (radPerSecOf(hall.speedNow()) - speed) * dt / (s.speed_filter_ms * 1e-3 + dt);
    if (!ready()) return;
    const double i_max = s.current_limit_mA * 1e-3;
    if (mode == ifoc::MODE_SPEED) {
      const double e = speed_target - speed;
      speed_int = lim(speed_int + s.speed_ki_mA_per_rad * 1e-3 * dt * e, i_max);
      iq_target = lim(s.speed_kp_mA_per_rad_s * 1e-3 * e + speed_int, i_max);
    } else if (mode == ifoc::MODE_CURRENT && s.speed_limit_mrad_s > 0) {
      const double w_max = s.speed_limit_mrad_s * 1e-3, over = std::fabs(speed) - w_max, band = w_max / 4;
      const bool pushing = (iq_user > 0) == (speed > 0);
      iq_target = over <= 0 || !pushing ? iq_user : over >= band ? 0 : iq_user * (band - over) / band;
    }
  }

  bool fastStep(int adc_a, int adc_b, int code, int compare[3]) {
    const double two_pi = 2 * M_PI, ts = 1.0 / s.control_hz;
    const ifoc::angle_t ha = hall.step(code);
    angle = two_pi * (ha / 65536.0 + hall.speedOfLastSector() / 256.0 * (s.angle_lead_x16 / 16.0) / 65536.0);
    if (++slow_count >= s.slow_every) { slow_count = 0; slowStep(); }
    compare[0] = compare[1] = compare[2] = s.pwm_period / 2;
    if (!enabled) return false;
    if (offset_left > 0) {
      sum_a += adc_a; sum_b += adc_b;
      if (--offset_left == 0) { const double n = 1 << s.offset_periods_log2; off_a = sum_a / n; off_b = sum_b / n; reset(); }
      return true;
    }
    const double ia = (adc_a - off_a) * s.adc_uA_per_code_a * 1e-6, ib = (adc_b - off_b) * s.adc_uA_per_code_b * 1e-6;
    const double al = ia, be = (ia + 2 * ib) / std::sqrt(3.0), sn = std::sin(angle), cs = std::cos(angle);
    double d = al * cs + be * sn, q = be * cs - al * sn;
    if (s.cur_filter_us > 0) {
      const double k = ts / (s.cur_filter_us * 1e-6 + ts);
      fd += (d - fd) * k; fq += (q - fq) * k;
      d = fd; q = fq;
    }
    id = d; iq = q;
    const double u_max = s.voltage_limit_mV * 1e-3;
    if (mode == ifoc::MODE_VOLTAGE) { ud = lim(ud_target, u_max); uq = lim(uq_target, u_max); }
    else {
      const double ed = id_target - d, eq = iq_target - q, kp = s.cur_kp_mV_per_A * 1e-3, ki = s.cur_ki_V_per_As * ts;
      int_d = lim(int_d + ki * ed, u_max); int_q = lim(int_q + ki * eq, u_max);
      ud = lim(kp * ed + int_d, u_max); uq = lim(kp * eq + int_q, u_max);
    }
    const double ua = ud * cs - uq * sn, ub = ud * sn + uq * cs, vbus = s.bus_mV * 1e-3;
    const double ph[3] = {ua, -ua / 2 + std::sqrt(3.0) / 2 * ub, -ua / 2 - std::sqrt(3.0) / 2 * ub};
    const double lo = std::fmin(ph[0], std::fmin(ph[1], ph[2])), hi = std::fmax(ph[0], std::fmax(ph[1], ph[2]));
    for (int k = 0; k < 3; k++) {
      const double duty = lim((ph[k] - (lo + hi) / 2) / vbus, 0.5) + 0.5;
      compare[k] = (int)std::lround(duty * s.pwm_period);  // the timer has whole ticks
    }
    return true;
  }
};
