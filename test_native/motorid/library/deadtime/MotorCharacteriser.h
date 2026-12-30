#pragma once

#include <SimpleFOC.h>
#include "communication/SimpleFOCDebug.h"

/**
 * Motor characteriser
 *
 * Measures phase resistance, Ld, Lq, KV, inertia and friction with the driver, the current sensing and, if there is
 * one, the sensor already linked to the motor. The motor turns, and must turn freely, alone or with its load.
 *
 *   motor.init();
 *   motor.initFOC();
 *   MotorCharacteriser meter(motor);
 *   if (meter.run()) motor.tuneCurrentController(200);   // about 5 s
 *
 * See the README next to this file: what it needs, what it does with each setting, what a refusal means, its limits.
 *
 * 1. Rotor held: voltage ramp up to the test current, twelve voltage levels -> resistance and what the dead time takes;
 *    then voltage steps on each axis -> Ld, Lq and the delay of a new voltage.
 * 2. Rotor turning: a current vector ahead of the rotor, then behind it, several times -> flux, inertia, friction.
 *    Where the rotor is: the sensor, or without sensor a vector that turns slowly faster; in both cases the back-EMF
 *    as soon as it is seen.
 */
class MotorCharacteriser {
 public:
  enum Step : uint8_t { REST, RAMP, HOLD, LEVELS, PULSES, STILL, TURN, COAST, DONE, REFUSED } at = REFUSED;
  enum Why : uint8_t {
    OK,
    NOT_READY,
    OVERCURRENT,
    NO_CURRENT,
    BAD_FIT,
    NOT_FOLLOWED,
    HALVES_DIFFER,
    TOO_SLOW,
    SENSE_WRONG
  } why = OK;
  float R = 0, Ld = 0, Lq = 0, flux = 0, inertia = 0, dry = 0, viscous = 0, dead_volts = 0,
        knee = 0;  // dead_volts: lost by each phase; knee: current where half of it is lost
  // right within this, about 95 % of the times, from the spread between parts of the test. Not seen: gain of the
  // current sensors, bus voltage
  float R_margin = 0, Ld_margin = 0, Lq_margin = 0, flux_margin = 0, inertia_margin = 0, dry_margin = 0,
        viscous_margin = 0;
  float delay = 0;             // steps between a new voltage and the reading that shows it, less one
  float sensor_lag = 0;        // what the sensor says is this much late [s], counted from the reading of the currents
  float zero_shift = NOT_SET;  // error of the zero found by initFOC [rad, electrical]; added to
                               // motor.zero_electric_angle over 2 degrees
  float seconds = 0, held_seconds = 0;
  uint8_t tries = 0;
  explicit MotorCharacteriser(BLDCMotor& m) : motor(m) {}

  // the reason of a refusal, in words
  const char* reason() const {
    switch (why) {
      case OK:
        return at == DONE ? "measured" : "in progress";
      case NOT_READY:
        return "initFOC() did not succeed, or no driver or current sense";
      case OVERCURRENT:
        return "current above the limit";
      case NO_CURRENT:
        return "not enough current: phase or current sensor open, or voltage limits too low";
      case BAD_FIT:
        return "readings that no motor explains";
      case NOT_FOLLOWED:
        return "the rotor did not turn or was not followed";
      case HALVES_DIFFER:
        return "the two halves of the test disagree";
      case TOO_SLOW:
        return "step() came too late: more PWM periods per step";
      case SENSE_WRONG:
        return "current not where the voltage puts it: check the current sensors";
    }
    return "";
  }
  // results with their margins, on the debug output of the library: SimpleFOCDebug::enable(), and nothing at all with
  // SIMPLEFOC_DISABLE_DEBUG. Small units: it prints two decimals
  void print() const {
#ifndef SIMPLEFOC_DISABLE_DEBUG
    if (at != DONE) {
      SimpleFOCDebug::print(F("CHAR: Refused: "));
      SimpleFOCDebug::println(reason());
      return;
    }
    line(F("CHAR: R [mOhm]: "), R, R_margin, 1e3f);
    line(F("CHAR: Ld [uH]: "), Ld, Ld_margin, 1e6f);
    line(F("CHAR: Lq [uH]: "), Lq, Lq_margin, 1e6f);
    line(F("CHAR: KV [rpm/V]: "), motor.KV_rating, flux_margin / flux * motor.KV_rating, 1);
    line(F("CHAR: Inertia [mg.m2]: "), inertia, inertia_margin, 1e6f);
    line(F("CHAR: Dry friction [mN.m]: "), dry, dry_margin, 1e3f);
    line(F("CHAR: Viscous friction [uN.m.s]: "), viscous, viscous_margin, 1e6f);
#endif
  }

  // blocking, about 5 s. limit: current limit for the measurement only [A], instead of motor.current_limit; periods:
  // PWM periods per step, instead of what this MCU can hold
  bool run(float limit = NOT_SET, int periods = 0) {
    if (periods < 1) periods = fastest();
    const float us = periods * 1e6f / motor.driver->pwm_frequency;
    start(us * 1e-6f, limit);
    uint32_t next = _micros();
    float part = 0;  // part of a microsecond kept for the next step
    while (step()) {
      part += us;
      const uint32_t whole = (uint32_t)part;
      part -= whole;
      next += whole;
      while ((int32_t)(_micros() - next) < 0) {
      }
    }
    return at == DONE;
  }
  // not blocking: start(), then step() every step_seconds, locked to the PWM, until it returns false
  void start(float step_seconds, float limit = NOT_SET) {
    top = _isset(limit) ? limit : motor.current_limit;
    amps = .6f * top;
    ts = step_seconds;
    seconds = 0;
    tries = 0;
    zero = last = {0, 0};
    noise = 0;
    why = OK;
    escaped = waits = 0;
    if (!motor.current_sense || !motor.driver || motor.motor_status != FOCMotorStatus::motor_ready) {
      why = NOT_READY;
      at = REFUSED;
      return;
    }
    block = max(4, (int)(.001f / ts + .5f));
    T = block * ts;
    with_sensor = motor.sensor != nullptr && _isset(motor.zero_electric_angle);
    pid_d = motor.PID_current_d;
    pid_q = motor.PID_current_q;
    tf_d = motor.LPF_current_d.Tf;
    tf_q = motor.LPF_current_q.Tf;
    compensation = motor.deadtime_compensation;
    motor.deadtime_compensation = 0;  // the measurement needs the voltages as they are
    motor.enable();
    motor.setPhaseVoltage(0, 0, 0);
    v1 = v2 = {0, 0};
    next(REST);
  }
  // once per step. false: finished
  bool step() {
    if (at >= DONE) return false;
    if (at == COAST) {
      k++;
      seconds += ts;
      if (k * ts > .4f * (tries + waits)) {
        motor.enable();
        motor.setPhaseVoltage(0, 0, 0);
        v1 = v2 = last = {0, 0};
        ramp();
      }
      return true;
    }
    ABCurrent_s i = motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents());
    const float t = k * ts;
    k++;
    seconds += ts;
    if (at == REST) {
      zero.alpha += i.alpha;
      zero.beta += i.beta;
      if (k > 1) noise += (i.alpha - last.alpha) * (i.alpha - last.alpha);
      last = i;
      if (t > .15f) {
        zero.alpha /= k;
        zero.beta /= k;
        noise = _sqrt(noise / (2 * k));
        last = {0, 0};
        placed = low_seen = false;
        ramp();
      }
      return true;
    }
    i.alpha -= zero.alpha;
    i.beta -= zero.beta;
    const float size2 = i.alpha * i.alpha + i.beta * i.beta;
    if (size2 > top * top)
      return at == TURN ? gently(OVERCURRENT)
             : at == RAMP && tries && ++waits < 8
                 ? again()
                 : stop(OVERCURRENT);  // in the ramp after a pause: the rotor still turns and makes this current
                                       // itself, wait longer
    // voltage that made the current go from the last reading to this one
    const ABCurrent_s mid = {(i.alpha + last.alpha) / 2, (i.beta + last.beta) / 2},
                      was = {v1.alpha + delay * (v2.alpha - v1.alpha), v1.beta + delay * (v2.beta - v1.beta)};
    float ud = 0, uq = 0, th = 0;
    switch (at) {
      case RAMP:  // first 120 degrees away and at 40 % of the current, so that the rotor comes gently; then in place,
                  // from nothing up to the full current: the rotor no longer moves, so the voltages are those of the
                  // current alone
        volts *= 1 + ts / .12f;
        ud = volts;
        th = placed ? 0 : 2 * _PI / 3;
        {
          const float most = tries ? 1.5f * (R * amps + 1.5f * dead_volts)
                                   : min(.6f * motor.voltage_limit, 1.5f * motor.voltage_sensor_align);
          if (volts < most)
            capped = 0;
          else {
            volts = most;
            capped += ts;
          }
        }
        if (capped > .3f) {
          if (placed) return stop(NO_CURRENT);
          next(HOLD);
        }  // never far above a voltage known to be safe. A rotor that still swings takes a part of it: go on
        if (size2 < .06f * amps * amps) {
          if (!low_seen) low = volts;
        } else if (t > .02f)
          low_seen = true;  // voltage of a quarter of the current: the dead time takes a large part of it. The first
                            // time only: a rotor that swings brings the current back down.
        if (size2 > (placed ? 1 : .16f) * amps * amps && (!tries || volts > low)) next(HOLD);
        break;
      case HOLD:  // the voltage, unlike a current loop, damps the swings of the rotor
        ud = volts;
        th = placed ? 0 : 2 * _PI / 3 * max(0.f, 1 - t / .4f);
        if (t > (placed ? .2f : .6f)) {
          if (placed && i.alpha < .92f * _sqrt(size2)) {
            if (tries && t < 2) break;
            return stop(SENSE_WRONG);
          }
          if (tries)
            next(STILL);
          else if (placed) {
            clear();
            next(LEVELS);
          }  // rotor in place: the current must be along the voltage, else a sensor is dead, swapped or inverted
          else {
            placed = true;
            low_seen = false;
            ramp();
          }
        }
        break;
      case LEVELS: {
        static const uint8_t part[12] = {15, 11, 8, 5, 2, 0, 0, 2, 5, 8, 11, 15};
        const int all = (int)(.06f / ts), l = (int)((k - 1) / all), in = (int)((k - 1) % all);
        if (l >= 24) {
          if (!resistance()) return stop(BAD_FIT);
          clear();
          axis = 0;
          next(PULSES);
          ud = volts - .4f * R * amps;
          break;
        }
        ud = low + (volts - low) * part[l % 12] / 15;
        if (in == 0) mu = mi = mn = 0;
        if (in >= all / 2) {
          mu += was.alpha;
          mi += mid.alpha;
          mn += 1;
        }
        if (in == all - 1) {
          const float y = mu / mn, c = mi / mn;
          if (c < .02f * amps) return stop(NO_CURRENT);
          add3(work.level[l / 6], 1, c, -1 / c, y);
        }
        break;
      }
      case PULSES: {  // half a pulse: 2.5 ms, to one side then the other, along the magnets; then across, 1.25 ms: this
                      // one shakes the rotor
        const int half = max(axis ? 5 : 8, (int)((axis ? .00125f : .0025f) / ts + .5f)), n = (int)((k - 1) / half),
                  up = n & 1 ? 1 : -1;
        if (n >= PULSE) {
          k = 0;
          if (axis) {
            if (!inductance()) return stop(BAD_FIT);
            next(STILL);
          }
          axis++;
          ud = volts;
          break;
        }
        const int m = k < 2 ? 0 : (int)((k - 2) / half),
                  nth = m % PULSE - 8;  // the interval that this reading ends; the first pulses are not used
        if (nth >= 0) {
          const float s = m & 1 ? 1 : -1;
          const ABCurrent_s lost = loss(mid);
          float* p = work.pulse[axis][nth * PARTS / (PULSE - 8)];
          const float v = axis ? v1.beta : v1.alpha, before = axis ? v2.beta : v2.alpha,
                      y = s * (v - (axis ? R * mid.beta + lost.beta : R * mid.alpha + lost.alpha)),
                      x = s * (v - before), d = s * (axis ? i.beta - last.beta : i.alpha - last.alpha);
          p[0] += y;
          p[1] += x;
          p[2] += d;
          if ((k - 2) % half == 0) {
            p[3] += y;
            p[4] += x;
            p[5] += d;
          }  // whole pulse; only the interval after the change
        }
        {
          const float swing = .25f * R * amps;
          ud = axis ? volts : volts - 1.5f * swing + swing * up;
          uq = axis ? swing * up : 0;
        }
        break;
      }
      case STILL:
        ud = volts;
        if (t > (tries ? .5f : .15f)) begin();
        break;
      default:
        return turn(i, mid, was);
    }
    // low resistance: a rotor that swings adds its own current to that of a steady voltage, and a rotor that moved
    // during the ramp left the voltage too high. Above the test current the voltage acts like a resistance, and comes
    // down
    if (at == RAMP || at == HOLD || at == STILL) {
      const float size = _sqrt(size2), most = (at == RAMP || placed ? 1 : .5f) * amps;
      if (size > most) {
        const Direction dir = direction(th);
        const float back = .5f * volts / amps * (1 - most / size), c = dir.c, s = dir.s;
        ud -= back * (c * i.alpha + s * i.beta);
        uq -= back * (c * i.beta - s * i.alpha);
        if (at != STILL) volts *= 1 - (size / most - 1) * ts / .02f;
      }
    }
    last = i;
    apply(uq, ud, th);
    return true;
  }

 private:
  static const int N = 7, HIST = 24, BINS = 8, W = 12, H = 3, PARTS = 8, PULSE = 168;
  static constexpr float SWING = .04f, SPEED_GAIN = .07f,
                         SMOOTH = .6f;  // N: iq, id x iq, 1, speed, cos, sin | change of speed
  struct Row {
    float d, q, e, turned, me;
  };
  struct Sums {
    float m[N * (N + 1) / 2], num, den;
    int n;
  };
  BLDCMotor& motor;
  float top, amps, ts, T, from_s, volts, low = 0, noise, mu, mi, mn;
  uint32_t from_us;
  long k;
  int block, axis;
  bool with_sensor, placed, low_seen;
  ABCurrent_s zero, last, v1, v2;
  int bins, per_bin;
  long rows;
  PIDController pid_d{0, 0, 0, 0, 0}, pid_q{0, 0, 0, 0, 0};
  float tf_d, tf_q, compensation;
  // turning
  float capped = 0, drift, pos0, shifted, id_ref, iq_ref, level, peak, push, away, full, room, low_emf, w, th, est,
        speed, acc, gap2, beta, want, emf_max, emf_top, emf, emf_at, slow, shift, seen, accel, me, turned;
  int cnt, sure, lost, turns;
  long since, flipped;
  bool closed, going;
  ABCurrent_s sv, si, i0;
  uint8_t escaped = 0, waits = 0;
  float reading, zfrom, zsum[5][5];
  long zn;
  // the large tables last: the variables before them are then reached with shorter instructions
  Row row[HIST];
  // sums of the step in progress: one step at a time, the same memory for all
  union {
    float level[4][4][4];
    float pulse[2][PARTS][6];
    Sums bin[BINS];
  } work;

#ifndef SIMPLEFOC_DISABLE_DEBUG
  static void line(const __FlashStringHelper* name, float value, float margin, float unit) {
    SimpleFOCDebug::print(name);
    SimpleFOCDebug::print(value * unit);
    SimpleFOCDebug::println(F(" +- "), margin * unit);
  }
#endif
  struct Direction {
    float c, s;
  };
  __attribute__((noinline)) static Direction direction(float angle) {
    angle = _normalizeAngle(angle);
    return {_cos(angle), _sin(angle)};
  }
  __attribute__((noinline)) void ramp() {  // from nothing
    volts = .002f * motor.driver->voltage_power_supply;
    next(RAMP);
  }
  void next(Step s) {
    at = s;
    k = 0;
    capped = 0;
  }
  bool stop(Why w) {
    why = w;
    at = REFUSED;
    finished();
    return false;
  }
  void finished() {
    motor.disable();
    motor.PID_current_d = pid_d;
    motor.PID_current_q = pid_q;
    motor.LPF_current_d.Tf = tf_d;
    motor.LPF_current_q.Tf = tf_q;
    motor.deadtime_compensation = compensation;
  }  // the gains of the program come back
  // noinline: these are used in many places, one copy of each keeps the program small
  __attribute__((noinline)) static float both(float a, float b) { return _sqrt(a * a + b * b); }
  __attribute__((noinline)) static float wrap(float x) { return x - _2PI * floorf(x / _2PI + .5f); }
  __attribute__((noinline)) void apply(float uq, float ud, float angle) {
    motor.setPhaseVoltage(uq, ud, angle);
    v2 = v1;
    v1 = {motor.Ualpha, motor.Ubeta};
  }
  void clear() { memset(&work, 0, sizeof work); }
  static void add3(float (&g)[4][4], float a, float b, float c, float y) {
    const float x[4] = {a, b, c, y};
    for (int p = 0; p < 4; p++)
      for (int q = 0; q < 4; q++) g[p][q] += x[p] * x[q];
  }
  // what the dead time takes: same function as the compensation of the library
  ABVoltage_s loss(const ABCurrent_s& i) const { return _deadTimeLoss(i, dead_volts, knee); }
  // least squares: m = symmetric sums (n unknowns, last column = right side), solved in place, scaled
  // S: size of a row
  template <int S>
  static bool solve(float (&m)[S][S], int n, float* x) {
    return solve(m[0], S, n, x);
  }
  __attribute__((noinline)) static bool solve(float* m, int S, int n, float* x) {
    for (int p = 0; p < n; p++) {  // x: first the scales
      const float square = m[p * S + p];
      if (square <= 0) return false;
      x[p] = 1 / _sqrt(square);
    }
    for (int p = 0; p < n; p++) {
      float* row = m + p * S;
      for (int q = 0; q < n; q++) row[q] *= x[p] * x[q];
      row[S - 1] *= x[p];
    }
    for (int p = 0; p < n; p++) {
      const float* from = m + p * S;
      if (from[p] < 1e-5f) return false;
      for (int q = 0; q < n; q++) {
        if (q == p) continue;
        float* row = m + q * S;
        const float f = row[p] / from[p];
        for (int c = p; c < n; c++) row[c] -= f * from[c];
        row[S - 1] -= f * from[S - 1];
      }
    }
    for (int p = 0; p < n; p++) x[p] = m[p * S + S - 1] / m[p * S + p] * x[p];
    return true;
  }
  // voltage = R i + 4/3 dead_volts (1 - 3/2 knee / i): phase A carries all the current, B and C half of it. x: 4/3
  // dead_volts, R, 2 dead_volts knee
  static bool line(const float (&sums)[4][4], float (&x)[3]) {
    float m[4][4];
    memcpy(m, sums, sizeof m);
    if (!solve(m, 3, x)) return false;
    if (x[0] <= 0 || x[2] <= 0) {
      memcpy(m, sums, sizeof m);
      x[2] = 0;
      if (!solve(m, 2, x)) return false;
      if (x[0] < 0) x[0] = 0;
    }
    return x[1] > 0;
  }
  bool resistance() {
    float all[4][4], x[3], mean = 0, spread = 0, one[4];
    for (int a = 0; a < 16; a++) {
      all[a / 4][a % 4] = 0;
      for (int g = 0; g < 4; g++) all[a / 4][a % 4] += work.level[g][a / 4][a % 4];
    }
    if (!line(all, x)) return false;
    R = x[1];
    dead_volts = .75f * x[0];
    knee = x[0] > 0 ? max(.003f * amps, x[2] / x[0] / 1.5f) : amps;
    for (int g = 0; g < 4; g++) {
      float m[4][4], y[3];
      for (int a = 0; a < 16; a++) m[a / 4][a % 4] = all[a / 4][a % 4] - work.level[g][a / 4][a % 4];
      if (!line(m, y)) return false;
      one[g] = y[1];
      mean += y[1] / 4;
    }  // all but one part
    for (float y : one) spread += (y - mean) * (y - mean);
    R_margin = both(3.2f * _sqrt(.75f * spread), .004f * R);
    return true;
  }
  // over a pulse: voltage - R i - loss = L x change of current. Twice: on the whole pulse, and on the interval just
  // after the change, which gives the delay
  static bool pulses(const float* p, float& late) {
    const float det = p[1] * p[5] - p[4] * p[2];
    if (fabsf(det) < 1e-12f) return false;
    late = (p[0] * p[5] - p[3] * p[2]) / det;
    return true;
  }
  bool inductance() {
    float l[2], late[2], margin[2];
    for (int a = 0; a < 2; a++) {
      float all[6] = {};
      for (auto& p : work.pulse[a])
        for (int c = 0; c < 6; c++) all[c] += p[c];
      if (!pulses(all, late[a])) return false;
    }
    delay = _constrain((late[0] + late[1]) / 2, 0, 2);
    for (int a = 0; a < 2; a++) {
      float y = 0, d = 0, mean = 0, spread = 0, one[PARTS];
      for (auto& p : work.pulse[a]) {
        y += p[0] - delay * p[1];
        d += p[2];
      }
      if (d <= 0) return false;
      l[a] = y / d * ts;
      for (int g = 0; g < PARTS; g++) {
        const float* p = work.pulse[a][g];
        one[g] = (y - p[0] + delay * p[1]) / (d - p[2]) * ts;
        mean += one[g] / PARTS;
      }
      for (float x : one) spread += (x - mean) * (x - mean);
      margin[a] = 2.4f * _sqrt(spread * (PARTS - 1) / PARTS);
    }
    Ld = l[0];
    Lq = l[1];
    Ld_margin = both(margin[0], .025f * Ld);
    Lq_margin = both(margin[1], .025f * Lq);
    if (Ld <= 0 || Lq <= 0 || Ld_margin > .3f * Ld || Lq_margin > .3f * Lq) return false;
    motor.phase_resistance = R;
    motor.axis_inductance = {Ld, Lq};
    motor.phase_inductance = (Ld + Lq) / 2;
    held_seconds = seconds;
    return motor.tuneCurrentController(.025f / ts) == 0;  // gains of the library for this step
  }
  // PWM periods per step that this MCU can hold: what a step takes, with some room
  int fastest() {
    const uint32_t from = _micros();
    for (int n = 0; n < 32; n++) {
      const DQCurrent_s c = motor.current_sense->getFOCCurrents(n * .1f);
      if (motor.sensor) motor.sensor->update();
      motor.PID_current_d(c.d);
      motor.PID_current_q(c.q);
      loss({c.d, c.q});
      motor.setPhaseVoltage(0, 0, n * .1f);
    }
    motor.PID_current_d.reset();
    motor.PID_current_q.reset();
    return _constrain((int)((_micros() - from) / 32 * 2.f * motor.driver->pwm_frequency * 1e-6f) + 1, 1, 8);
  }
  void begin() {
    from_us = _micros();
    from_s = seconds;
    tries++;
    if (tries > 7) {
      stop(NOT_FOLLOWED);
      return;
    }
    drift = pos0 = shifted = id_ref = iq_ref = slow = shift = 0;
    accel = 2400.f / (1 << tries);
    w = th = est = speed = acc = beta = want = emf = emf_at = me = turned = level = zfrom = 0;
    zn = 0;
    memset(zsum, 0, sizeof zsum);
    if (with_sensor) {
      motor.sensor->update();
      reading = motor.electricalAngle();
    }
    gap2 = 1;
    cnt = sure = lost = turns = 0;
    want = 1;
    since = rows = 0;
    peak = amps / (1 << escaped);
    push = away = full = 0;
    room = min(motor.voltage_limit, motor.driver->voltage_limit / 2);
    closed = false;
    going = false;
    sv = si = {0, 0};
    i0 = last;
    seen = 3 * (.05f * dead_volts + .02f * R * amps + .03f + 1.4f * Lq * noise / T);
    emf_top =
        max(1.5f * seen, .65f * min(motor.voltage_limit, motor.driver->voltage_limit / 2) - R * amps - dead_volts);
    emf_max = min(emf_top, .12f * motor.driver->voltage_power_supply);
    bins = 0;
    per_bin = 32;
    memset(work.bin, 0, sizeof work.bin);
    motor.PID_current_d.reset();
    motor.PID_current_q.reset();
    next(TURN);
  }
  // the current got away while turning: once more with half of the current, twice at most. The rotor is held again
  // first, which shows a dead sensor
  bool gently(Why w) {
    if (++escaped > 2) return stop(w);
    return again();
  }
  bool again() {
    if (seconds > 30) return stop(NOT_FOLLOWED);
    motor.disable();
    next(COAST);
    return true;
  }  // the rotor may still turn fast: no voltage at all until it slows down
  bool turn(const ABCurrent_s& i, const ABCurrent_s& mid, const ABCurrent_s& was) {
    const float most = min(2400.f, .35f / ts);
    {
      const ABCurrent_s lost_v = loss(mid);
      sv.alpha += was.alpha - lost_v.alpha - R * mid.alpha;
      sv.beta += was.beta - lost_v.beta - R * mid.beta;
      si.alpha += mid.alpha;
      si.beta += mid.beta;
      cnt++;
    }
    if (cnt == block) {
      const float half = fabsf(w) * T / 2, sinc = 1 - half * half / 6, scale = 1 / (block * sinc);
      const float ea = sv.alpha * scale - Lq * (i.alpha - i0.alpha) / (T * sinc),
                  eb = sv.beta * scale - Lq * (i.beta - i0.beta) / (T * sinc);
      const ABCurrent_s y = {si.alpha * scale, si.beta * scale};
      const float size = _sqrt(ea * ea + eb * eb),
                  pos = size > 0 ? _atan2(-ea, eb) : 0;  // the rotor is 90 degrees behind its back-EMF; _atan2(0, 0) can be NaN
      sv = si = {0, 0};
      i0 = i;
      cnt = 0;
      since++;
      const float err = wrap(pos - est), before = speed;
      drift = size > seen ? drift + .3f * (wrap(pos - pos0) / T - drift) : 0;
      pos0 = pos;  // speed of the back-EMF: Halls give none before their second step
      const bool by_sensor =
          with_sensor &&
          (!closed ||
           size < 1.5f * seen);  // the back-EMF is not clear: the sensor, and how far it is from the back-EMF
      if (by_sensor) {
        if (fabsf(speed) < 5)
          shift *= .95f;
        else if (size > seen)
          shift += .2f * wrap(pos - reading - shift); /* rotor stopped: no back-EMF, only the current that sets in */
        est = wrap(reading + shift);
        {
          const float now = motor.sensor_direction * motor.pole_pairs * motor.sensor->getVelocity();
          speed = since > 4 ? speed + SMOOTH * (now - speed) : 0;
        }
        gap2 = 0;
      } else if (!closed && gap2 > .6f && size > seen) {
        est = pos;
        speed = w;
        gap2 = .5f;
      }  // first sight of the back-EMF
      else if (size > seen / 2) {
        // prediction from the current: how much an ampere accelerates the rotor is learnt on the way, so the gains stay
        // small and the noise too
        const float iq = motor.current_sense->getDQCurrents(y, _normalizeAngle(est)).q;
        if (closed) push = max(0.f, push + .15f * SPEED_GAIN * err / (T * T) * iq / (amps * amps));
        est += .35f * err;
        speed += SPEED_GAIN * err / T + push * iq * T;
        acc += ((speed - before) / T - acc) / 8;
        gap2 += (err * err - gap2) / 16;
      } else
        gap2 = 1;
      if (!closed) {
        sure = size > seen && gap2 < .05f && max(speed, drift) > 0 &&
                       (with_sensor ? size > 2 * seen && fabsf(shift) < 1.2f : speed > .3f * w)
                   ? sure + 1
                   : 0;
        if (sure > (with_sensor ? 3 : 20)) {
          closed = true;
          est = pos;
          if (with_sensor && speed < .5f * drift) speed = drift;
          slow = size / speed;
          since = 0;
          beta = with_sensor ? 0 : wrap(th - pos);
          if (!with_sensor) {
            const Direction dir = direction(beta);
            id_ref = level * dir.c;
            iq_ref = level * dir.s;
          }
          want = 1;
          emf_max = min(emf_top, max(emf_max, 1.5f * size));
          flipped = 0;
        } else if (with_sensor && since * T > 2) {
          if (escaped < 2) escaped++;
          return again();
        }  // a large inductance leaves no voltage to reach a clear back-EMF: less current
        else if (w >= most || seconds > 45)
          return again();
      } else {
        lost = !by_sensor && (gap2 > .15f || size < seen / 2) ? lost + 1 : 0;
        if (lost > 8) return again();
        const DQCurrent_s r = motor.current_sense->getDQCurrents(y, _normalizeAngle(pos));
        if (since * T > .06f)
          save(r, size, pos);  // not the start: the back-EMF is weak, its angle uncertain, and the friction took the
                               // error (-7 % with an encoder)
        // light rotor: each run up or down must last long enough to be followed. First more speed, then less current
        const float rise = slow * fabsf(acc) * SWING;
        if (since > 8 && rise > emf_top) peak = max(.15f * amps, .95f * peak);
        const float soon = size * max(0.f, 1 + acc * .011f / max(speed, 1.f));  // the torque needs time to change side
        if (want > 0 && (soon > emf_top || full > .8f * room || speed > most ||
                         (soon > emf_max && (since - flipped) * T > 5 * SWING))) {
          want = -1;
          turns++;
          flipped = since;
          low_emf = max(1.5f * seen, .45f * size);
        } else if (want < 0 && soon < low_emf) {
          want = 1;
          flipped = since;
        }
        if ((turns >= 3 && want > 0 && since * T > .8f) || since * T > 6) {
          if (!turns) return again();
          return finish();
        }
      }
      if (closed) {
        if (speed * slow > .4f * size) slow += (size / speed - slow) / 16;
        emf = slow * speed;
        emf_at = est;
      } else {
        slow += (size - slow) / 4;
        {
          const float miss = (gap2 < .3f ? slow : 0) - emf;
          emf += _constrain(miss, -.3f * seen, .3f * seen) + .3f * miss;
        }
        emf_at = est;
      }  // steady value: fed back block by block, it would make the current swing
      est = wrap(est + speed * T);
    }
    if (closed) {
      beta -= _constrain(beta, -60 * ts, 60 * ts);
      w = speed;
      th = est - speed * T + speed * (cnt + block * .5f) * ts + beta;
    }  // est: already one block ahead of the last middle
    else if (with_sensor) {
      th = reading + shift;
      w = max(speed, 0.f);
    } else if (level >= peak) {
      w += accel * ts;
      th = wrap(th + w * ts);
    }
    level = min(peak, level + amps * ts / .1f);
    th = wrap(th);
    const DQCurrent_s c = motor.current_sense->getDQCurrents(i, _normalizeAngle(th));
    // current asked: across the magnets, one way then the other, and a little along them; the vector that turns alone:
    // all along d of its own frame
    DQCurrent_s ask = {level, 0};
    if (closed || with_sensor) {
      const Direction dir = direction(beta);
      const float most_change = amps * ts / .004f, cb = dir.c, sb = dir.s;
      id_ref += _constrain(.3f * level - id_ref, -most_change, most_change);
      iq_ref += _constrain(.95f * want * level - iq_ref, -most_change, most_change);
      ask = {cb * id_ref + sb * iq_ref, cb * iq_ref - sb * id_ref};
    }
    const float lw = (Ld + Lq) / 2 * w;
    float ud = motor.PID_current_d(ask.d - c.d), uq = motor.PID_current_q(ask.q - c.q);
    const bool pushes = both(ud, uq) > 2 * (R * amps + 1.5f * dead_volts) + seen;
    ud -= lw * ask.q;
    uq += lw * ask.d;
    if (emf > seen / 3) {
      const Direction dir =
          direction(emf_at + _PI_2 + (closed ? speed : w) * (cnt + block * .5f + 1.5f) * ts - th - w * ts * 1.5f);
      ud += emf * dir.c;
      uq += emf * dir.s;
    }  // the back-EMF just seen is given in advance
    full = both(ud, uq);  // a large inductance takes more voltage than the back-EMF at speed
    // the current no longer follows what is asked: a sensor that died or a phase that opened. Nothing else would stop
    // the voltage from rising, the overcurrent stop reads the same sensors
    away = max(0.f, away + (pushes || both(ask.d - c.d, ask.q - c.q) > .8f * amps ? ts : -ts));
    if (away > .001f) return gently(SENSE_WRONG);
    last = i;
    apply(uq, ud, _normalizeAngle(th + w * ts * 1.5f));
    if (with_sensor) {  // read after the new voltage: a slow sensor (I2C) must not make it late
      motor.sensor->update();
      reading = motor.electricalAngle();
      // against the back-EMF, est being the middle of the block in progress: error = zero - speed x lag + once per turn
      // (magnet or disc off centre)
      if (closed && since * T > .06f && emf > 1.5f * seen) {
        const float a = reading - (est - speed * T / 2 + speed * cnt * ts);
        if (!zn) zfrom = a;
        const Direction dir = direction(motor.sensor->getMechanicalAngle());
        const float x[5] = {1, speed / 256, dir.c, dir.s, wrap(a - zfrom)};
        zn++;
        for (int p = 0; p < 5; p++)
          for (int q = 0; q < 5; q++) zsum[p][q] += x[p] * x[q];
      }
    }
    return true;
  }
  // one block: its row, then the sums of the window of W blocks that ends H + 1 blocks ago
  void save(const DQCurrent_s& c, float size, float pos) {
    Row& r = row[rows % HIST];
    const float moved = rows ? speed * T + wrap(pos - turned - speed * T) : 0;
    turned = pos;
    me = fmodf(me + moved / motor.pole_pairs, _2PI);
    r = {c.d, c.q, size, moved, me};
    rows++;
    // Ld and Lq differ: while id changes, the back-EMF seen is turned by a small angle. Taken out of the block before,
    // once its two neighbours are known
    if (rows > 2) {
      Row& p = row[(rows - 2) % HIST];
      const float shift = (Ld - Lq) * (c.d - row[(rows - 3) % HIST].d) / (2 * T * p.e);
      p.turned += shift - shifted;
      p.me += (shift - shifted) / motor.pole_pairs;
      shifted = shift;
    }
    if (rows < W + 2 * H + 3) return;
    auto at_ = [&](long n) -> const Row& { return row[(rows - 1 - n) % HIST]; };  // n blocks ago
    auto slope = [&](long n) {
      float s = 0, up = 0, down = 0;
      for (int h = 1; h <= H; h++) {
        up += at_(n - h).turned;
        down += at_(n + h - 1).turned;
        s += h * (up + down);
      }
      return s / (28 * T);
    };  // sum of h^2, -3..3
    const float s1 = slope(H + 1), s0 = slope(H + 1 + W);
    float x[N] = {0, 0, W * T, 0, 0, 0, (s1 - s0) / motor.pole_pairs};
    // speed inside the window: from the angle itself
    float moved_all = 0;
    // same smoothing as the two slopes: their weights fall by steps at both ends of the window, else the inertia is 1.5
    // % too high
    static const uint8_t edge[5] = {3, 8, 14, 20, 25};
    for (int h = 0; h < W + 5; h++) {
      const Row& a = at_(H - 1 + h);
      const int e = min(h, W + 4 - h);
      const float share = e < 5 ? edge[e] * T / 28 : T;
      x[0] += a.q * share;
      x[1] += a.d * a.q * share;
      moved_all += (a.turned + at_(H - 2 + h).turned) / 2 * share / T;
      const Direction dir = direction(a.me);
      x[4] += dir.c * share;
      x[5] += dir.s * share;
    }
    x[3] = moved_all / motor.pole_pairs;
    if (bins == BINS) {
      for (int b = 0; b < BINS / 2; b++) {
        Sums& a = work.bin[b];
        const Sums &p = work.bin[2 * b], &q = work.bin[2 * b + 1];
        Sums s;
        for (unsigned n = 0; n < sizeof s.m / sizeof *s.m; n++) s.m[n] = p.m[n] + q.m[n];
        s.num = p.num + q.num;
        s.den = p.den + q.den;
        s.n = p.n + q.n;
        a = s;
      }
      memset(work.bin + BINS / 2, 0, sizeof work.bin / 2);
      bins = BINS / 2;
      per_bin *= 2;
    }
    Sums& s = work.bin[bins];
    int n = 0;
    for (int p = 0; p < N; p++)
      for (int q = p; q < N; q++) s.m[n++] += x[p] * x[q];
    const Row& m = at_(H + 1);
    s.num += m.e * s1 - (Ld - Lq) * m.d * s1 * s1;
    s.den += s1 * s1;
    if (++s.n >= per_bin) bins++;
  }
  bool fit(int from, int to, float out[4], int without = -1) const {
    float m[N][N] = {}, num = 0, den = 0;
    for (int b = from; b < to; b++) {
      if (b == without) continue;
      int n = 0;
      for (int p = 0; p < N; p++)
        for (int q = p; q < N; q++) {
          m[p][q] += work.bin[b].m[n++];
        }
      num += work.bin[b].num;
      den += work.bin[b].den;
    }
    if (den <= 0) return false;
    out[0] = num / den;
    for (int p = 0; p < N; p++)
      for (int q = 0; q < p; q++) m[p][q] = m[q][p];
    // torque = 3/2 pp (flux iq + (Ld - Lq) id iq): both columns become one, then 5 unknowns
    const float a = 1.5f * motor.pole_pairs * out[0], b = 1.5f * motor.pole_pairs * (Ld - Lq);
    float g[N - 1][N - 1], x[5];
    const auto col = [&](int q) { return a * m[0][q] + b * m[1][q]; };
    g[0][0] = a * a * m[0][0] + 2 * a * b * m[0][1] + b * b * m[1][1];
    for (int p = 1; p < N - 1; p++) {
      g[0][p] = g[p][0] = col(p + 1);
      for (int q = 1; q < N - 1; q++) g[p][q] = m[p + 1][q + 1];
    }
    if (!solve(g, 5, x) || x[0] <= 0) return false;
    out[1] = 1 / x[0];
    out[2] = -x[1] / x[0];
    out[3] = -x[2] / x[0];
    return true;
  }
  bool finish() {
    // the steps must really come at the time announced: a sensor slower than that (I2C) would make every speed wrong,
    // and nothing in the sums shows it
    if (fabsf((_micros() - from_us) * 1e-6f / (seconds - from_s) - 1) > .01f) return stop(TOO_SLOW);
    if (work.bin[bins < BINS ? bins : BINS - 1].n > 0 && bins < BINS) bins++;
    float a[4], b[4], c[4];
    if (!fit(0, bins, a) || !fit(0, bins / 2, b) || !fit(bins / 2, bins, c)) return stop(BAD_FIT);
    flux = a[0];
    inertia = a[1];
    dry = a[2];
    viscous = a[3];
    {
      float mean[4] = {}, square[4] = {}, d[4];
      for (int g = 0; g < bins; g++) {
        if (!fit(0, bins, d, g)) return stop(BAD_FIT);
        for (int v = 0; v < 4; v++) {
          mean[v] += (d[v] - a[v]) / bins;
          square[v] += (d[v] - a[v]) * (d[v] - a[v]) / bins;
        }
      }
      float* out[4] = {&flux_margin, &inertia_margin, &dry_margin, &viscous_margin};
      for (int v = 0; v < 4; v++) *out[v] = 2.4f * _sqrt(max(0.f, square[v] - mean[v] * mean[v]) * (bins - 1));
    }
    // what the spread cannot show, same error in all the parts: a rest of dead time in the voltage, against the
    // back-EMF, and the lag of the angle. Sizes set on the simulator
    {
      float den = 0;
      long n = 0;
      for (int b = 0; b < bins; b++) {
        den += work.bin[b].den;
        n += work.bin[b].n;
      }
      const float share = .004f + .05f * dead_volts / (flux * _sqrt(den / n));
      flux_margin = both(flux_margin, share * flux);
      inertia_margin = both(inertia_margin, (.012f + 1.5f * share) * inertia);
    }
    float z[4];
    if (zn > 0 && solve(zsum, 4, z)) {
      sensor_lag = -z[1] / 256;
      zero_shift = wrap(zfrom + z[0]);
    }
    if (fabsf(b[1] / c[1] - 1) > .08f || fabsf(b[0] / c[0] - 1) > .025f) return stop(HALVES_DIFFER);
    if (_isset(zero_shift) && fabsf(zero_shift) > .035f)
      motor.zero_electric_angle =
          _normalizeAngle(motor.zero_electric_angle + zero_shift);  // under 2 degrees: the one of initFOC stays
    motor.KV_rating = 60 / (_2PI * _SQRT3 * flux * motor.pole_pairs);
    finished();
    motor.deadtime_compensation = dead_volts;
    motor.deadtime_comp_threshold = knee;
    at = DONE;
    return false;
  }
};
