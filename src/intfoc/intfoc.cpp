// See intfoc.h
#include "intfoc.h"

namespace ifoc {

const int16_t SINE_QUARTER[257] = {
#include "sine_table.inc"
};

Gain makeGain(int64_t num, int64_t den, int min_shift) {
  Gain g;
  if (num < 0 || den <= 0) return g;
  // binary long division: one more bit of the quotient per turn, until 14 bits are used
  int64_t mul = num / den, rem = num % den;
  int shift = 0;
  if (mul >= (1 << 14)) return g;
  while (mul < (1 << 13) && shift < 30) {
    rem *= 2;
    mul *= 2;
    if (rem >= den) { rem -= den; mul++; }
    shift++;
  }
  if (shift < min_shift) return g;
  g.mul = (int32_t)mul;
  g.shift = shift;
  g.valid = true;
  return g;
}

// ---------------------------------------------------------------- halls

bool HallAngle::configure(const int32_t lower[8]) {
  // sectors in the order of their angle: sector 0 starts at the smallest angle
  int n = 0;
  for (int code = 0; code < 8; code++) {
    sector_of_code_[code] = -1;
    if (lower[code] != HALL_UNUSED) n++;
  }
  if (n != 6) return false;
  for (int code = 0; code < 8; code++) {
    if (lower[code] == HALL_UNUSED) continue;
    int rank = 0;
    for (int other = 0; other < 8; other++)
      if (lower[other] != HALL_UNUSED && (uint16_t)lower[other] < (uint16_t)lower[code]) rank++;
    sector_of_code_[code] = (int8_t)rank;
    lower_[rank] = (angle_t)lower[code];
  }
  for (int s = 0; s < 6; s++) width_[s] = (angle_t)(lower_[(s + 1) % 6] - lower_[s]);
  return true;
}

void HallAngle::reset(int code) {
  const int32_t s = sector_of_code_[code & 7];
  sector_ = s < 0 ? 0 : s;
  count_ = 0;
  interval_ = 1;
  dir_ = 0;
  speed_ = 0;
}

speed_t HallAngle::speedNow() const {
  if (dir_ == 0) return 0;
  if (count_ < interval_) return dir_ * speed_;
  return dir_ * ((width_[sector_] * SPEED_ONE) / (count_ + 1));  // the edge is late: slower than the last sector
}

// ---------------------------------------------------------------- settings

bool Controller::configure(const Settings& s) {
  fault |= FAULT_SETTINGS;
  enabled_ = false;
  if (s.pwm_period < 16 || s.pwm_period * VOLT_PER_TICK > 32767 || s.control_hz <= 0 || s.bus_mV <= 0) return false;
  if (s.adc_uA_per_code_a == 0 || s.adc_uA_per_code_b == 0 || s.slow_every < 1 || s.pole_pairs < 1) return false;
  top_ = s.pwm_period * VOLT_PER_TICK;
  bus_mV_ = s.bus_mV;
  slow_every_ = s.slow_every;
  slow_in_fast_ = s.slow_in_fast_step;
  if (s.angle_lead_x16 < 0 || s.angle_lead_x16 > LEAD_X16_MAX) return false;
  lead_x16_ = s.angle_lead_x16;
  trip_periods_ = s.trip_periods;
  hall_fault_periods_ = s.hall_fault_periods;
  offset_log2_ = s.offset_periods_log2;
  if (offset_log2_ < 0 || offset_log2_ > 15) return false;        // sum of 2^15 codes of 12 bit: 2^27

  // currents: the unit is 1/8 code of phase A; phase B is brought to it, the sign of the amplifier removed
  const int32_t uA_a = absOf(s.adc_uA_per_code_a);
  uA_per_cur_ = uA_a / CUR_PER_CODE;
  if (uA_per_cur_ == 0) return false;
  sign_a_ = s.adc_uA_per_code_a < 0 ? -1 : 1;
  const int64_t gain_b = (int64_t)s.adc_uA_per_code_b * 16384 / uA_a;
  if (gain_b > 32000 || gain_b < -32000 || gain_b == 0) return false;   // phase B within 2 x phase A
  gain_b_q14_ = (int32_t)gain_b;

  i_limit_ = fromMilliAmp(s.current_limit_mA);
  i_trip_ = fromMilliAmp(s.trip_mA);
  u_limit_ = fromMilliVolt(s.voltage_limit_mV);
  if (i_limit_ < 0 || i_limit_ > 16384 || i_trip_ <= 0 || u_limit_ < 0 || u_limit_ > top_) return false;

  // current PI. [mV / A] x [A per cur_t] x [volt_t per mV]
  const int64_t volt_per_cur_num = (int64_t)uA_per_cur_ * top_, volt_per_cur_den = (int64_t)1000000 * bus_mV_;
  kp_ = makeGain(s.cur_kp_mV_per_A * volt_per_cur_num, volt_per_cur_den);
  // [V / (A s)] = [mV / (A ms)]: x 1000 / control_hz per period, x 4096 for the integral
  ki_ = makeGain(s.cur_ki_V_per_As * volt_per_cur_num * 1000 * 4096, volt_per_cur_den * s.control_hz);
  if (!kp_.valid || !ki_.valid) return false;
  // filter: share of the new sample = period / (time constant + period)
  filter_q12_ = (int32_t)((int64_t)4096 * 1000000 / ((int64_t)s.cur_filter_us * s.control_hz + 1000000));
  if (filter_q12_ < 1) return false;

  // speed: speed_t units of 1 rad/s of the wheel = pole pairs x 65536 x 256 / (2 pi x control_hz)
  speed_per_rad_s_x1024_ = (int32_t)((int64_t)s.pole_pairs * TURN * SPEED_ONE * 1024 * 1000000 / ((int64_t)6283185 * s.control_hz));
  if (speed_per_rad_s_x1024_ <= 0) return false;
  const int64_t cur_per_speed_den = (int64_t)uA_per_cur_ * speed_per_rad_s_x1024_;
  speed_kp_ = makeGain((int64_t)s.speed_kp_mA_per_rad_s * 1000 * 1024, cur_per_speed_den);
  speed_ki_ = makeGain((int64_t)s.speed_ki_mA_per_rad * 1000 * 1024 * 65536 * s.slow_every, cur_per_speed_den * s.control_hz);
  if (!speed_kp_.valid || !speed_ki_.valid) return false;
  const int64_t slow_us = (int64_t)1000000 * s.slow_every / s.control_hz;
  speed_filter_q12_ = (int32_t)(4096 * slow_us / ((int64_t)s.speed_filter_ms * 1000 + slow_us));
  if (speed_filter_q12_ < 1) return false;
  speed_limit_ = (speed_t)((int64_t)s.speed_limit_mrad_s * speed_per_rad_s_x1024_ / 1024000);

  if (!hall.configure(s.hall_lower)) return false;
  fault &= ~FAULT_SETTINGS;
  return true;
}

void Controller::resetLoops() {
  iq_filter_ = id_filter_ = 0;
  q_integral_ = d_integral_ = 0;
  speed_integral_ = 0;
  trip_count_ = 0;
  iq_ = id_ = 0;
  uq_ = ud_ = 0;
  if (mode_ == MODE_SPEED) iq_target_ = 0;
}

void Controller::enable(int hall_code) {
  hall.reset(hall_code);
  bad_codes_seen_ = hall.bad_codes;
  bad_run_ = 0;
  speed_filter_ = 0;
  speed_ = 0;
  offset_left_ = 1 << offset_log2_;
  offset_sum_a_ = offset_sum_b_ = 0;
  resetLoops();
  enabled_ = fault == FAULT_NONE;
}

void Controller::setMode(Mode m) {
  if (m == mode_) return;
  mode_ = m;
  resetLoops();
}
void Controller::setVoltage_mV(int32_t q, int32_t d) {
  uq_target_ = limit(fromMilliVolt(q), u_limit_);
  ud_target_ = limit(fromMilliVolt(d), u_limit_);
}
void Controller::setCurrent_mA(int32_t q, int32_t d) {
  iq_user_ = limit(fromMilliAmp(q), i_limit_);
  id_target_ = limit(fromMilliAmp(d), i_limit_);
  if (mode_ == MODE_CURRENT && speed_limit_ == 0) iq_target_ = iq_user_;
}
void Controller::setSpeed_mrad_s(int32_t w) {
  speed_target_ = (speed_t)limitWide((int64_t)w * speed_per_rad_s_x1024_ / 1024000, COMMAND_MAX);
}
int32_t Controller::speed_mrad_s() const {
  return (int32_t)((int64_t)speed_ * 1024000 / speed_per_rad_s_x1024_);
}

// ---------------------------------------------------------------- fast step

// Space vector PWM: the three phase voltages are shifted together so that the highest and the lowest are at the same
// distance from the two rails. alpha, beta in volt_t, top: the bus voltage in volt_t; compare values in timer ticks.
void spaceVector(volt_t alpha, volt_t beta, int32_t top, int32_t compare[3]) {
  const int32_t x = mulQ15(beta, 28378);            // beta x sqrt(3) / 2
  const int32_t half = alpha >> 1;
  const int32_t phase[3] = {alpha, x - half, -x - half};
  int32_t lo = phase[0], hi = phase[0];
  for (int k = 1; k < 3; k++) {
    if (phase[k] < lo) lo = phase[k];
    if (phase[k] > hi) hi = phase[k];
  }
  const int32_t shift = (top - lo - hi) >> 1;
  for (int k = 0; k < 3; k++) {
    int32_t t = phase[k] + shift;
    if (t < 0) t = 0; else if (t > top) t = top;
    compare[k] = (t + VOLT_PER_TICK / 2) / VOLT_PER_TICK;
  }
}

bool Controller::fastStep(int32_t adc_a, int32_t adc_b, int hall_code, int32_t compare[3]) {
  // angle of the rotor, taken ahead by the time the result needs to reach the motor
  const angle_t hall_angle = hall.step(hall_code);
  angle_ = (angle_t)(hall_angle + ((hall.speedOfLastSector() * lead_x16_) >> 12));
  if (hall.bad_codes != bad_codes_seen_) {
    bad_codes_seen_ = hall.bad_codes;
    if (bad_run_ < hall_fault_periods_) bad_run_++;       // stops there: a wire can stay off for days
    if (bad_run_ >= hall_fault_periods_) { fault |= FAULT_HALL; enabled_ = false; }
  } else {
    bad_run_ = 0;
  }

  if (slow_in_fast_ && ++slow_count_ >= slow_every_) {
    slow_count_ = 0;
    slowStep();
  }

  const int32_t middle = top_ / (2 * VOLT_PER_TICK);
  compare[0] = compare[1] = compare[2] = middle;
  if (!enabled_) return false;

  if (offset_left_ > 0) {  // zero of the currents: mean of the codes at 50 % duty
    offset_sum_a_ += adc_a;
    offset_sum_b_ += adc_b;
    if (--offset_left_ == 0) {
      offset_a_ = (offset_sum_a_ * CUR_PER_CODE) >> offset_log2_;
      offset_b_ = (offset_sum_b_ * CUR_PER_CODE) >> offset_log2_;
      const int32_t mid = 2048 * CUR_PER_CODE, max = OFFSET_MAX_CODES * CUR_PER_CODE;
      if (absOf(offset_a_ - mid) > max || absOf(offset_b_ - mid) > max) { fault |= FAULT_OFFSET; enabled_ = false; return false; }
      resetLoops();
    }
    return true;
  }

  // phase currents in cur_t, kept inside the range the products below are made for (a 12 bit ADC around its middle)
  const cur_t ia = limit((adc_a * CUR_PER_CODE - offset_a_) * sign_a_, CUR_MAX);
  const cur_t ib = limit(((adc_b * CUR_PER_CODE - offset_b_) * gain_b_q14_ + 8192) >> 14, CUR_MAX);
  if (absOf(ia) > i_trip_ || absOf(ib) > i_trip_ || absOf(ia + ib) > i_trip_) {
    if (++trip_count_ >= trip_periods_) { fault |= FAULT_OVERCURRENT; enabled_ = false; return false; }
  } else {
    trip_count_ = 0;
  }

  // Clarke (two measured phases), then Park
  const cur_t i_alpha = ia;
  const cur_t i_beta = mulQ15(ia + 2 * ib, 18919);  // (ia + 2 ib) / sqrt(3)
  const q15_t sn = sineOf(angle_), cs = cosineOf(angle_);
  cur_t id = dotQ15(i_alpha, cs, i_beta, sn);
  cur_t iq = dotQ15(i_beta, cs, -i_alpha, sn);
  if (filter_q12_ != 4096) {
    id_filter_ += (id - (id_filter_ >> 12)) * filter_q12_;
    iq_filter_ += (iq - (iq_filter_ >> 12)) * filter_q12_;
    id = id_filter_ >> 12;
    iq = iq_filter_ >> 12;
  }
  id_ = id;
  iq_ = iq;

  // two PI: voltage = kp x error + integral, both limited
  volt_t ud, uq;
  if (mode_ == MODE_VOLTAGE) {
    ud = ud_target_;
    uq = uq_target_;
  } else {
    const cur_t ed = id_target_ - id, eq = iq_target_ - iq;
    const int32_t integral_limit = u_limit_ << 12;
    d_integral_ = limit(d_integral_ + applyGain(ki_, ed), integral_limit);
    q_integral_ = limit(q_integral_ + applyGain(ki_, eq), integral_limit);
    ud = limit(applyGain(kp_, ed) + (d_integral_ >> 12), u_limit_);
    uq = limit(applyGain(kp_, eq) + (q_integral_ >> 12), u_limit_);
  }
  ud_ = ud;
  uq_ = uq;

  // inverse Park, then the compare values
  spaceVector(dotQ15(ud, cs, -uq, sn), dotQ15(ud, sn, uq, cs), top_, compare);
  return true;
}

// ---------------------------------------------------------------- slow step

void Controller::slowStep() {
  // wheel speed, filtered
  const int64_t delta = (int64_t)hall.speedNow() * 16 - speed_filter_;
  speed_filter_ += (int32_t)((delta * speed_filter_q12_ + 2048) >> 12);
  speed_ = speed_filter_ >> 4;
  if (!ready()) return;

  if (mode_ == MODE_SPEED) {
    const int32_t error = speed_target_ - speed_;
    const int32_t integral_limit = i_limit_ << 16;
    speed_integral_ = (int32_t)limitWide(speed_integral_ + applyGainWide(speed_ki_, error), integral_limit);
    iq_target_ = (cur_t)limitWide(applyGainWide(speed_kp_, error) + (speed_integral_ >> 16), i_limit_);
  } else if (mode_ == MODE_CURRENT && speed_limit_ > 0) {
    // above the speed limit, a torque that pushes further falls to zero over a quarter of the limit
    const int32_t over = absOf(speed_) - speed_limit_, band = speed_limit_ / 4 + 1;
    const bool pushing = (iq_user_ > 0) == (speed_ > 0);
    if (over <= 0 || !pushing) iq_target_ = iq_user_;
    else if (over >= band) iq_target_ = 0;
    else iq_target_ = (cur_t)((int64_t)iq_user_ * (band - over) / band);
  }
}

}  // namespace ifoc
