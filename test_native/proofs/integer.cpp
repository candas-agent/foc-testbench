// What is proved on the all-integer firmware (src/intfoc). Instead of running it from the start, each proof takes ANY
// internal state that respects valid() and does one step: no overflow, and valid() still true after. Together with a
// valid() start, this covers a run of any length.
#define private public
#include "intfoc.cpp"
using namespace ifoc;

#ifdef REACH   // second build: this must FAIL, or the proof above it covers nothing
#define END __CPROVER_assert(false, "end reached")
#else
#define END ((void)0)
#endif

int32_t any_int();
Controller any_controller();
int32_t in(int32_t lo, int32_t hi) { int32_t v = any_int(); __CPROVER_assume(v >= lo && v <= hi); return v; }
bool within(int32_t v, int32_t lim) { return v >= -lim && v <= lim; }

bool validGain(const Gain& g) { return g.mul >= 0 && g.mul < 16384 && g.shift >= 1 && g.shift <= 30; }

bool validHall(const HallAngle& h) {
  bool ok = h.sector_ >= 0 && h.sector_ < 6 && h.count_ >= 0 && h.count_ <= HallAngle::STOPPED && h.dir_ >= -1 && h.dir_ <= 1 &&
            h.interval_ >= 1 && h.interval_ <= HallAngle::STOPPED + 1 && h.speed_ >= 0 && h.speed_ <= 65535 * 256 &&
            (int64_t)h.speed_ * h.interval_ <= (int64_t)65535 * 256;
  for (int i = 0; i < 8; i++) ok = ok && h.sector_of_code_[i] >= -1 && h.sector_of_code_[i] < 6;
  for (int i = 0; i < 6; i++) ok = ok && h.width_[i] >= 0 && h.width_[i] <= 65535;
  return ok;
}

// what configure() must guarantee
bool validSettings(const Controller& c) {
  return c.top_ >= 128 && c.top_ <= 32767 && (c.sign_a_ == 1 || c.sign_a_ == -1) && within(c.gain_b_q14_, 32000) &&
         validGain(c.kp_) && validGain(c.ki_) && c.filter_q12_ >= 1 && c.filter_q12_ <= 4096 && c.u_limit_ >= 0 && c.u_limit_ <= c.top_ &&
         c.i_limit_ >= 0 && c.i_limit_ <= 16384 && c.i_trip_ > 0 && c.offset_log2_ >= 0 && c.offset_log2_ <= 15 &&
         c.lead_x16_ >= 0 && c.lead_x16_ <= 127 && c.slow_every_ >= 1;
}
bool validState(const Controller& c) {
  return validHall(c.hall) && (!c.ready() || (c.offset_a_ >= 13184 && c.offset_a_ <= 19584 && c.offset_b_ >= 13184 && c.offset_b_ <= 19584)) &&
         within(c.iq_target_, 16384) && within(c.id_target_, 16384) && within(c.uq_target_, c.u_limit_) && within(c.ud_target_, c.u_limit_) &&
         within(c.iq_filter_ >> 12, 32768) && within(c.id_filter_ >> 12, 32768) &&
         within(c.q_integral_, c.u_limit_ << 12) && within(c.d_integral_, c.u_limit_ << 12) &&
         c.trip_count_ >= 0 && (!c.enabled_ || c.trip_count_ == 0 || c.trip_count_ < c.trip_periods_) && c.bad_run_ >= 0 && c.bad_run_ <= 1000000000 &&
         c.offset_left_ >= 0 && c.offset_left_ <= 32768 && c.offset_sum_a_ >= 0 && c.offset_sum_b_ >= 0 &&
         c.offset_sum_a_ <= (32768 - c.offset_left_) * 4095 && c.offset_sum_b_ <= (32768 - c.offset_left_) * 4095;
}

void space_vector() {
  int32_t top = in(128, 32767), compare[3];
  spaceVector(in(-65535, 65535), in(-65535, 65535), top, compare);
  for (int k = 0; k < 3; k++)
    __CPROVER_assert(compare[k] >= 0 && compare[k] <= (top + 4) / 8, "duty between 0 and 100 %");
  END;
}

void hall_step() {
  Controller c = any_controller();
  __CPROVER_assume(validHall(c.hall));
  c.hall.step(any_int());
  __CPROVER_assert(validHall(c.hall), "hall state stays valid");
  END;
}

// one control period, slow step apart
void fast_step() {
  Controller c = any_controller();
  __CPROVER_assume(validSettings(c) && validState(c));
  c.slow_in_fast_ = false;
  if (c.enabled_) c.enabled_ = true;   // a bool left free can be neither 0 nor 1
  const int32_t bad_run = c.bad_run_;
  int32_t a = in(0, 4095), b = in(0, 4095), compare[3];
  c.fastStep(a, b, any_int(), compare);
  for (int k = 0; k < 3; k++) __CPROVER_assert(compare[k] >= 0 && compare[k] <= (c.top_ + 4) / 8, "duty between 0 and 100 %");
  // bad_run_ apart: it counts without limit while a hall wire is off (see bad_hall_count)
  __CPROVER_assert(c.bad_run_ == 0 || c.bad_run_ == bad_run + 1 || c.bad_run_ == bad_run, "bad hall codes are counted");
  c.bad_run_ = 0;
  __CPROVER_assert(validState(c), "state stays valid");
  END;
}

// a phase current above the trip level: the count goes up by one and the outputs go off when it reaches trip_periods_,
// whatever the rest of the state
void overcurrent_cut() {
  Controller c = any_controller();
  __CPROVER_assume(validSettings(c) && validState(c) && c.enabled_ && c.offset_left_ == 0 && c.i_trip_ < CUR_MAX);
  c.slow_in_fast_ = false;
  c.enabled_ = true;
  int32_t a = in(0, 4095), b = in(0, 4095), compare[3];
  const int32_t ia = a * 8 - c.offset_a_, count = c.trip_count_;
  __CPROVER_assume(ia > c.i_trip_ || -ia > c.i_trip_);
  const bool on = c.fastStep(a, b, any_int(), compare);
  __CPROVER_assert(!on || c.trip_count_ == count + 1, "each period of overcurrent counts");
  __CPROVER_assert(!on || c.trip_count_ < c.trip_periods_, "outputs off at the last one");
  __CPROVER_assert(on == c.enabled_, "outputs off means disabled");
  END;
}

// the slow step, for any speed target
void slow_step() {
  Controller c = any_controller();
  __CPROVER_assume(validSettings(c) && validHall(c.hall) && validGain(c.speed_kp_) && validGain(c.speed_ki_));
  __CPROVER_assume(c.speed_filter_q12_ >= 1 && c.speed_filter_q12_ <= 4096 && within(c.speed_filter_, 65535 * 256 * 16));
  __CPROVER_assume(within(c.iq_user_, c.i_limit_) && within(c.iq_target_, 16384) && within(c.speed_integral_, c.i_limit_ << 16));
  __CPROVER_assume(c.speed_limit_ >= 0 && c.speed_limit_ <= 65535 * 256 && within(c.speed_target_, 1 << 30));
  c.slowStep();
  __CPROVER_assert(within(c.iq_target_, 16384), "current target stays limited");
  __CPROVER_assert(within(c.speed_filter_, 65535 * 256 * 16) && within(c.speed_integral_, c.i_limit_ << 16), "speed state stays limited");
  END;
}

// the bad hall code counter, after any time with a wire off
void bad_hall_count() {
  Controller c = any_controller();
  __CPROVER_assume(validHall(c.hall) && c.bad_run_ >= 0 && c.lead_x16_ == 24);
  c.slow_in_fast_ = false;
  c.enabled_ = false;
  int32_t compare[3];
  c.fastStep(2048, 2048, 0, compare);
  END;
}

// any speed command, with the pole pairs and rate of the 6427 wheel at 16 kHz
void speed_command() {
  Controller c = any_controller();
  c.speed_per_rad_s_x1024_ = 2563373;
  const int32_t mrad_s = any_int();
  c.setSpeed_mrad_s(mrad_s);
  __CPROVER_assert(mrad_s < 0 || c.speed_target_ >= 0, "a positive command is not turned into a negative one");
  END;
}
